#version 450
#extension GL_GOOGLE_include_directive : require
// A model's surface (prkos::paint::ModelInstance, model.vert): its glTF material (base colour, normal map,
// occlusion, roughness and metal, emission) lit by the level's light
// (surfaceLight.glsl): the sun and the ambient light, the daylight, the lamps, and the shadows the rock, the
// buildings and the other models cast on it, which model.vert finds for each vertex.
layout(location = 0) in vec3 normalM;
layout(location = 1) in vec4 tangentM;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec2 positionM;
layout(location = 4) in float z; // In the terrain's units (model.vert).
layout(location = 5) in float depthMetres;
layout(location = 6) in float sunShadow;   // The shadows on it, 0 to 1: the sun's,
layout(location = 7) in vec4 lampShadows; // and each lamp's.
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D baseColourMap; // sRGB colour, alpha.
layout(set = 2, binding = 1) uniform sampler2D normalMap;     // Tangent space, +green along the bitangent.
layout(set = 2, binding = 2) uniform sampler2D roughMetalMap; // Roughness in green, metal in blue.
layout(set = 2, binding = 3) uniform sampler2D occlusionMap;  // Ambient occlusion in red.
layout(set = 2, binding = 4) uniform sampler2D emissiveMap;   // sRGB.
// How much of the sky and of the sun reaches each point of the level (prkos/geometry/daylight.hpp).
layout(set = 2, binding = 5) uniform sampler2D daylightMap;
layout(set = 3, binding = 0, std140) uniform Material {
    vec4 baseColour; // Linear, times the instance's tint; alpha.
    vec4 lightMode;  // Towards the sun (x right, y down, z towards the viewer); the view or signed plant contact.
    vec4 emission;   // Linear colour and optional intensity for directional glass.
    vec4 response;   // The roughness and metal factors, the normal map's scale, the occlusion's strength.
    // z controls thin-surface transmission, w is zero for glTF, 1 + detail for packed properties.
    vec4 coverage;   // 1 when the base colour's alpha counts (masked or blended), the mask's cutoff (0: none).
};
#include "daylight.glsl"
#include "surfaceLight.glsl"
#define LAMP_BINDING 7
#include "lamp.glsl"
// The shadow lattice's depth, far where it is empty: where the sky shows through a rear window.
layout(set = 2, binding = 6) uniform sampler2D latticeDepth;
#include "rearWindows.glsl"
#ifdef OPAQUE_SURFACE
// The draw has no alpha test. Reject covered fragments before sampling the surface maps.
layout(early_fragment_tests) in;
#endif
void main() {
    vec4 base = baseColour * texture(baseColourMap, uv);
#ifdef OPAQUE_SURFACE
    base.a = baseColour.a;
#else
    base.a = coverage.x > 0. ? base.a : baseColour.a;
    if (base.a < coverage.y) {
        discard;
    }
#endif

    // The normal map in the frame of the interpolated normal and tangent (both in the level's axes, which are
    // right-handed as the model's are, so the bitangent is the glTF one), then turned towards the viewer as
    // the light is given: x right, y down, z towards the viewer. A two-sided surface seen from behind turns.
    vec3 n0 = normalize(normalM) * (gl_FrontFacing ? 1. : -1.);
    vec3 t = tangentM.xyz - n0 * dot(n0, tangentM.xyz);
    t = dot(t, t) > 1e-12 ? normalize(t) : vec3(0);
    vec3 b = cross(n0, t) * (tangentM.w < 0. ? -1. : 1.);
    vec3 local = texture(normalMap, uv).xyz * 2. - 1.;
    local.xy *= response.z;
    vec3 level = normalize(t * local.x + b * local.y + n0 * max(local.z, 1e-3));
    vec3 n = vec3(level.xy, -level.z);

    // The light that reaches it: the daylight where it lies in the plane of the level (as much lower as it
    // is drawn higher for lying further back), and what the shadows of rock, buildings and models leave.
    vec3 day = daylightAt(daylightMap, daylight, daylightFrame.xy,
                          positionM + vec2(0., lampFrame.x * depthMetres));
    float sunLit = receiveCast(positionM, z, day.y * day.z, sunShadow, lampShadows);
    vec4 roughMetal = texture(roughMetalMap, uv);
    float rough = clamp(response.x * roughMetal.g, .05, 1.), metal = clamp(response.y * roughMetal.b, 0., 1.);
    float detail = max(0., coverage.w - 1.);
    if (coverage.w >= 1.) {
        rough = clamp(mix(response.x, roughMetal.g, detail), .05, 1.);
    }
    float visibility = mix(1., texture(occlusionMap, uv).r, response.w) * day.x;
    if (detail > 0.) {
        // The shared property texture carries visibility in alpha. Contact fades from the
        // attachment towards the free edge and follows the current neighbouring tip.
        visibility *= mix(1., roughMetal.a, detail);
        float contact = lightMode.w;
        float side = contact < 0. ? 1. - uv.x : uv.x;
        float shadeContact = abs(contact) * detail * (1. - smoothstep(.08, .84, uv.y))
                           * (.32 + .68 * smoothstep(.16, .95, side));
        sunLit *= 1. - shadeContact;
    }
    vec3 extraSpec;
    vec3 extra = tiledLight(n, z, mix(95., 5., rough * rough), 0., extraSpec);
    if (latticeSize.w > 0. && lattice.w > 0.) {
        // The beam she stands in, as strong on her as on the floor beside her, and its glow round the edges
        // she turns away from the viewer.
        vec2 beam = rearWindowLight(latticeDepth, lattice, latticeSize.xy, positionM, z,
                                    daylightFrame.w + depthMetres, latticeSize.w, normalize(lightMode.xyz),
                                    lampFrame.y, lampFrame.x, true);
        sunLit = max(sunLit, beam.x * 1.65 / max(light.y, 1e-3));
        float edge = 1. - max(n.z, 0.);
        extra += sunLight.rgb * sunLight.w * max(beam.x, .5 * beam.y) * (.3 + 1.7 * edge * edge);
    }
    vec3 lighting = levelLight(n, visibility, day.z, sunLit, extra);
    float shade = dot(pow(lighting, vec3(1. / 2.2)), vec3(.2126, .7152, .0722));
    // Metal reflects its own colour, everything else a little white.
    vec3 reflectance = mix(vec3(.045), base.rgb, metal);
    vec3 spec = specularLight(n, reflectance, rough, sunLit) + reflectance * (1. - rough * .72) * extraSpec;
    vec3 glow = emission.rgb * texture(emissiveMap, uv).rgb;
    vec3 reflected = base.rgb * lighting + spec;
    if (coverage.z > 0.) {
        // Red stores thickness. Only direct sunlight through the back or grazing the rim contributes.
        float thin = mix(.48, 1. - roughMetal.r, detail);
        float back = max(0., .38 - dot(n, normalize(lightMode.xyz)));
        reflected += base.rgb * sunLight.rgb * (light.y * sunLight.w * sunLit * coverage.z * thin * back);
    }
    if (emission.w > 0. && any(greaterThan(glow, vec3(0.)))) {
        // The middle of a convex lens shines through. At grazing angles retain its coloured rim.
        float facing = max(dot(n, normalize(vec3(0., -lampFrame.x, 1.))), 0.);
        float centre = facing * facing;
        float peak = centre * centre * centre;
        float power = emission.w * emission.w;
        reflected *= .09;
        glow = power * (glow * (.19 + 1.55 * centre) + vec3(.64 * peak * peak));
    }
    pixel = vec4(painted(displayColor(reflected + glow), shade), base.a);
}
