#version 450
layout(location = 0) in vec2 metres;
layout(location = 1) in vec4 surface;
layout(location = 2) in vec2 capTransition;
layout(location = 3) in vec2 positionM;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D pigment;
layout(set = 2, binding = 1) uniform sampler2D reliefMap;
layout(set = 2, binding = 2) uniform sampler2D responseMap;
layout(set = 3, binding = 0, std140) uniform Material {
    vec4 sizeReliefPlane;
    vec4 lightMode;
    vec4 slotScale;
};
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
// Fixed caps and the final incomplete centre tile share a narrow, registered transition.
vec4 sampleMap(sampler2D source, vec2 uv, vec2 dx, vec2 dy) {
    vec4 primary = textureGrad(source, uv, dx, dy);
    if (capTransition.y > 0.) {
        vec2 other = uv + vec2(capTransition.x / sizeReliefPlane.x, 0);
        return mix(primary, textureGrad(source, other, dx, dy), smoothstep(0., 1., capTransition.y));
    }
    return primary;
}
void main() {
    vec2 uv = metres / sizeReliefPlane.xy;
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec4 albedo = sampleMap(pigment, uv, dx, dy), detail = sampleMap(reliefMap, uv, dx, dy);
    vec3 response = sampleMap(responseMap, uv, dx, dy).rgb;
    vec2 tangent = normalize(surface.xy), across = vec2(-tangent.y, tangent.x);
    vec3 local = detail.rgb * 2. - 1.;
    // Source normals encode +green up the image. Positive metric V points down/across the strip.
    // Height gradients use a footprint large enough to remain band-limited under minification.
    vec2 texels = max(1. / vec2(textureSize(reliefMap, 0)), max(abs(dFdx(uv)), abs(dFdy(uv))));
    // Registrations with no height map have identical height at all four neighbours.
    // Keep normal and pigment sampling, reflection and pass order unchanged.
    vec2 dh = vec2(0.);
    if (slotScale.z == 0.) {
        dh = vec2(sampleMap(reliefMap, uv + vec2(texels.x, 0), dx, dy).a -
                       sampleMap(reliefMap, uv - vec2(texels.x, 0), dx, dy).a,
                   sampleMap(reliefMap, uv + vec2(0, texels.y), dx, dy).a -
                       sampleMap(reliefMap, uv - vec2(0, texels.y), dx, dy).a);
    }
    vec2 gradient = dh * sizeReliefPlane.z / (2. * texels * sizeReliefPlane.xy);
    // A mirrored rib land increases V on the opposite side of its guide. The two Jacobians
    // distinguish it from a rotated land without reflecting the machined world-space slope.
    vec2 px = dFdx(positionM), py = dFdy(positionM);
    float orientation = (px.x * py.y - px.y * py.x) * (dx.x * dy.y - dx.y * dy.x) < 0. ? -1. : 1.;
    vec2 slope = (vec2(local.x, -local.y) - gradient * max(.12, local.z)) * slotScale.y;
    slope.y = slope.y * orientation - surface.z * max(.12, local.z);
    vec3 n = normalize(vec3(tangent * slope.x + across * slope.y, max(.12, local.z)));
    // Diffuse pigment and roughness-dependent specular are evaluated in linear light.
    vec3 l = normalize(lightMode.xyz), halfway = normalize(l + vec3(0, 0, 1));
    float rough = clamp(response.x, .05, 1.), metal = response.y;
    float visibility = mix(1., .94 + .06 * detail.a, slotScale.y);
    vec3 diffuse = albedo.rgb * (.60 * visibility + .85 * max(dot(n, l), 0.));
    vec3 spec = mix(vec3(.045), mix(vec3(.58, .34, .13), albedo.rgb, .4), metal) *
                pow(max(dot(n, halfway), 0.), mix(95., 5., rough * rough)) * (1. - rough * .72);
    vec3 color = displayColor((diffuse + spec) * sizeReliefPlane.w);

    // Inspection channels bypass the display lighting and rear-plane attenuation.
    int mode = int(lightMode.w);
    if (mode == 1) {
        color = vec3(.65);
    }
    if (mode == 2) {
        color = mix(vec3(.24, .52, .65), vec3(.92, .55, .17), slotScale.x / 6.);
    }
    if (mode == 3) {
        color = displayColor(albedo.rgb);
    }
    if (mode == 4) {
        vec2 cells = metres / .1;
        color = mix(vec3(.20, .41, .44), vec3(.86, .70, .36), mod(floor(cells.x) + floor(cells.y), 2.));
    }
    if (mode == 5) {
        color = vec3(n.x, -n.y, n.z) * .5 + .5;
    }
    if (mode == 6) {
        color = vec3(detail.a);
    }
    if (mode == 7) {
        color = vec3(rough);
    }
    if (mode == 8) {
        color = vec3(metal);
    }
    if (mode == 9) {
        color = vec3(dot(color, vec3(.2126, .7152, .0722)));
    }
    pixel = vec4(color, albedo.a * (1. - response.b) * clamp(surface.w, 0., 1.));
}
