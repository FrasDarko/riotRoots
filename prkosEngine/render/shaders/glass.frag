#version 450
// A pane of the roof windows (building.vert, prkos::buildings::Mesh::glass), blended over what lies behind it:
// clear where it faces the eye, and the more of the sky in it the flatter it is seen, in broad slanting sheens
// that stay where they are in the level. Lit by the sky's light; it takes no shadow and casts none.
layout(location = 0) in vec3 materialAt;
layout(location = 2) in vec4 facing;
layout(location = 3) in vec4 settledThere; // z: 1 on the edge of a pane.
layout(location = 0) out vec4 pixel;
layout(set = 3, binding = 0, std140) uniform Glass {
    vec4 skyLight, sunLight; // As building.frag takes them: the colour at a luma of one and the strength.
    vec4 skyTowards;         // Towards the sun or the moon; w: the view's rise.
    vec4 light;              // The ambient light and the sun's on a surface facing it, of full light.
};
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
void main() {
    vec3 n = normalize(facing.xyz), eye = normalize(vec3(0., -skyTowards.w, 1.));
    float away = 1. - abs(dot(n, eye));
    vec3 ambient = light.x * skyLight.w * skyLight.rgb, sun = light.y * sunLight.w * sunLight.rgb;
    // two sheens of unlike width, soft at their edges
    float along = materialAt.x + .45 * materialAt.z + .5 * materialAt.y;
    float sheen = .65 * smoothstep(.55, .95, sin(along * 1.7)) + .35 * smoothstep(.7, 1., sin(along * 4.3 + 1.));
    float glint = pow(max(dot(reflect(-eye, n), normalize(vec3(skyTowards.xy, abs(skyTowards.z)))), 0.), 24.);
    vec3 colour = vec3(.62, .78, .80) * (1.25 * ambient + .3 * sun) + sun * glint;
    float alpha = mix(.07, .34, away * away) * (.7 + .6 * sheen) + .25 * min(glint * dot(sun, vec3(1.)), 1.);
    if (settledThere.z > .5) { // the cut edge gathers the light
        colour = vec3(.60, .86, .80) * (1.7 * ambient + .6 * sun);
        alpha = .6;
    }
    pixel = vec4(displayColor(min(colour, vec3(1.))), clamp(alpha, 0., .85));
}
