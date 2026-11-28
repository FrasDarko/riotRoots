#version 450
layout(location = 0) in vec2 metres;
layout(location = 1) in vec4 surface;
layout(location = 2) in vec2 capTransition;
layout(location = 3) in vec2 positionM;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D pigment;
layout(set = 2, binding = 1) uniform sampler2D reliefMap;
#ifdef TERRAIN_MATERIAL
layout(set = 2, binding = 2) uniform sampler2D secondaryPigment;
layout(set = 2, binding = 3) uniform sampler2D secondaryRelief;
#else
layout(set = 2, binding = 2) uniform sampler2D responseMap;
#endif
layout(set = 3, binding = 0, std140) uniform Material {
    vec4 sizeReliefPlane;
    vec4 lightMode;
    vec4 slotScale;
#ifdef TERRAIN_MATERIAL
    vec4 geologicalStage;
#endif
};
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
// Fixed caps and the final incomplete centre tile share a narrow, registered transition.
vec4 sampleMap(sampler2D source, vec2 uv, vec2 dx, vec2 dy) {
    vec4 primary = textureGrad(source, uv, dx, dy);
#ifndef TERRAIN_MATERIAL
    if (capTransition.y > 0.) {
        vec2 other = uv + vec2(capTransition.x / sizeReliefPlane.x, 0);
        return mix(primary, textureGrad(source, other, dx, dy), smoothstep(0., 1., capTransition.y));
    }
#endif
    return primary;
}
vec3 inspectSurface(vec3 color, vec3 pigmentRgb, vec3 n, float height, float rough, float metal) {
    // Inspection channels bypass the display lighting and rear-plane attenuation.
    int mode = int(lightMode.w);
    if (mode == 1) {
        color = vec3(.65);
    }
    if (mode == 2) {
        color = mix(vec3(.24, .52, .65), vec3(.92, .55, .17), slotScale.x / 6.);
    }
    if (mode == 3) {
        color = displayColor(pigmentRgb);
    }
    if (mode == 4) {
        vec2 cells = metres / .1;
        color = mix(vec3(.20, .41, .44), vec3(.86, .70, .36), mod(floor(cells.x) + floor(cells.y), 2.));
    }
    if (mode == 5) {
        color = vec3(n.x, -n.y, n.z) * .5 + .5;
    }
    if (mode == 6) {
        color = vec3(height);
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
    return color;
}
#ifdef TERRAIN_MATERIAL
// A plate carries its brush frame and a metric relief section. Over the projecting lip both
// the forward slab and the recessed bed occupy the same XY interval. Select the visible Z
// analytically, so this overlap needs no transparent decal, depth target or second draw.
vec4 rockPlate() {
    vec2 uv = metres / sizeReliefPlane.xy;
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec4 fresh = textureGrad(pigment, uv, dx, dy), worn = textureGrad(secondaryPigment, uv, dx, dy);
    vec4 freshDetail = textureGrad(reliefMap, uv, dx, dy),
         wornDetail = textureGrad(secondaryRelief, uv, dx, dy);
    int stage = int(geologicalStage.y);
    float reach = max(0., surface.x);
    float drop = abs(surface.y);
    bool lip = surface.y < 0.;
    // Differential weathering follows the registered stone signal. Worn areas retreat
    // further along the joint and develop a broader facet at their upper edge.
    float resistance = .55 * freshDetail.a + .45 * wornDetail.a;
    // A joint can narrow to a healed seam and reopen along its length. The slow field
    // stays in formation coordinates on both sides, independent of plate-local brush offsets.
    float exposure = smoothstep(
        -.79, .80, sin(dot(positionM, vec2(.81, .47))) + .56 * sin(dot(positionM, vec2(-.39, 1.73))));
    float t = clamp(reach * (.72 + .64 * resistance) / (.52 + .62 * exposure), 0., 1.);
    drop *= .47 + .58 * exposure;
    float wear = stage >= 3 ? 1. - smoothstep(.23, 1., t) : 0.;
    float facies = stage >= 1 ? clamp(.05 + .48 * surface.w + .30 * wear, 0., .91) : 0.;
    vec4 paint = mix(fresh, worn, facies), detail = mix(freshDetail, wornDetail, facies);

    // An asymmetric rock step exposes a short broken nose on its high side and a long
    // inclined heel on the receiving side. Heights and the grain relief use world metres.
    float seat = surface.z - drop * (1. - t) * (.94 - .25 * t);
    float projecting = surface.z + drop * (.12 * (1. - t) - 1.31 * max(0., 1. - 2.45 * t));
    float height = stage >= 2 ? (lip ? max(seat, projecting) : seat) : 0.;
    float grain = (detail.a - .5) * sizeReliefPlane.z;
    float relief = height + grain;
    vec2 metricPixel = vec2(dFdx(positionM.x), dFdy(positionM.y));
    vec2 macroSlope = -vec2(dFdx(relief), dFdy(relief)) / metricPixel;
    // Bound a one-pixel discontinuity at the tip of a step. Finer paint normals stay
    // registered with the rotated mineral grain even on a nearly vertical stem.
    // Map the painted slope by the actual UV Jacobian. This also reflects the transverse
    // component where the stem chart exchanges its axes and shears at a curved shoulder.
    vec2 brushSlope = (detail.rg * 2. - 1.) * vec2(1., -1.);
    vec2 micro = vec2(dot(dx * sizeReliefPlane.xy, brushSlope), dot(dy * sizeReliefPlane.xy, brushSlope)) /
                 metricPixel;
    vec3 n = normalize(vec3(slotScale.y * (clamp(macroSlope, -3., 3.) + micro * .82), 1.));
    float occlusion = stage >= 2 ? clamp((surface.z - height) / max(drop, .01), 0., 1.) : 0.;
    float shelter = stage >= 5 ? smoothstep(.23, .93, capTransition.x + .43 * (.5 - surface.w)) : 0.;
    float lee = 1. - .30 * shelter;
    vec3 color = paint.rgb * mix(vec3(1.11, 1.035, .95), vec3(.62, .62, .70), occlusion);
    color *= mix(vec3(1.09, 1.03, .93), vec3(.48, .51, .61), shelter);
    float rough = clamp(paint.a + .13 * occlusion, .06, 1.);
    vec3 l = normalize(lightMode.xyz);
    float lighting = (.52 - .16 * occlusion) * lee + .94 * max(dot(n, l), 0.);
    float spec = .045 * pow(max(dot(n, normalize(l + vec3(0, 0, 1))), 0.), mix(95., 5., rough * rough)) *
                 (1. - .72 * rough);
    vec3 lit = displayColor((color * lighting + spec) * sizeReliefPlane.w);
    // The albedo inspector shows the registered pigment before shelter and self-occlusion.
    return vec4(inspectSurface(lit, paint.rgb, n, clamp(.5 + relief, 0., 1.), rough, 0.), 1.);
}
#endif
void main() {
#ifdef TERRAIN_MATERIAL
    if (capTransition.y >= 6.) {
        pixel = rockPlate();
        return;
    }
#endif
    vec2 uv = metres / sizeReliefPlane.xy;
#ifdef TERRAIN_MATERIAL
    // The origin is reduced by a whole 16-tile superperiod in binary64 on the CPU.
    // Integer harmonics meet exactly at that period, even across independent sections.
    vec2 phase = uv * .3926990817;
    float bedding = sin(phase.x * 3. + phase.y * 2.) + .48 * sin(phase.y * 5. - phase.x * 2.);
    uv += vec2(.089 * sin(phase.y * 4. + phase.x), .126 * bedding);
    bool wind = geologicalStage.x > .5;
    int stage = int(geologicalStage.y);
    // geologyMesh encodes body, stem, recess and rear crest as roles 1 through 4.
    // Soil has its own registered material slot and retains vertex opacity at its edge.
    int role = int(capTransition.y + .1);
    float crossBed = surface.w;
    // Sample a folded, dipping bed in a periodic metric frame. Incision exposes the
    // bedding at different heights around a chamber and along a narrow stem.
    float bed = 0., plate = 0., edge = 0., pocket = 0.;
    vec2 planeSlope = vec2(0.);
    if (wind) {
        vec2 world = metres / sizeReliefPlane.xy;
        float fold = sin(phase.x * 2. + phase.y) + .48 * sin(phase.x * 5. - phase.y * 3.);
        float outcrop = sin(phase.x * 3. + phase.y * 4.) + .51 * cos(phase.x * 7. - phase.y * 2.);
        float across = role == 2 ? crossBed - .5 : crossBed;
        float seam = sin((phase.y * 6. - phase.x * 2.) + 1.57 * fold + .85 * across);
        bed = smoothstep(-.34, .28, seam + .53 * outcrop);
        plate = smoothstep(-.15, .39, .76 * outcrop + .61 * seam - .68 * across);
        edge = smoothstep(.53, .94, crossBed) * smoothstep(-.40, .55, outcrop);
        pocket = smoothstep(.05, .77, crossBed) * (1. - .46 * bed);
        if (role == 2) {
            // A stem's transverse coordinate is defined by its curved flanks. Project
            // the long brush direction down the height, with little relief on its waist.
            uv = vec2(world.y + .08 * fold, world.x + .26 * across + .12 * fold);
            bed = smoothstep(-.2, .65, .76 * fold + across * .93);
            edge = smoothstep(.50, .95, abs(2. * across)) * (.6 + .4 * plate);
        } else if (role == 3) {
            uv += vec2(.37 + .13 * crossBed, -.23 + .12 * fold);
        } else {
            uv.y += .13 * fold;
        }
        if (slotScale.w > 2.5 && role <= 3) {
            // Broad discontinuous bedding rotates around a stem. Vary the paint scale and
            // shear within the registered superperiod so neighbouring exposures differ.
            uv = .625 * uv + vec2(.08 * fold, .10 * outcrop);
            float joint = .72 * sin(2. * phase.x + 5. * phase.y + 1.6 * fold)
                        + .43 * sin(6. * phase.x - 3. * phase.y);
            plate = smoothstep(-.14, .13, joint + .47 * across);
        }
        // Changing paint stages affects only material evaluation on the same mesh.
        if (stage >= 2 && role <= 3) {
            planeSlope = vec2(.32 * (plate - .45), .31 * (bed - .54) - .24 * crossBed);
            if (role == 2) {
                planeSlope = vec2(0., .70 * (crossBed - .47));
            }
        }
        if (stage >= 3) {
            planeSlope.y -= .19 * edge;
        }
        if (stage >= 5 && role == 3) {
            planeSlope += vec2(-.31, .44 * (crossBed - .66));
        }
    }
#endif
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec4 albedo = sampleMap(pigment, uv, dx, dy), detail = sampleMap(reliefMap, uv, dx, dy);
#ifndef TERRAIN_MATERIAL
    vec3 response = sampleMap(responseMap, uv, dx, dy).rgb;
#else
    // Warm, weathered and mineral treatments change facies coverage as well as pigment.
    // The front deposit uses its own registered earth maps. The second rock bounds exposed patches.
    float treatment = slotScale.w;
    bool soil = slotScale.x == 14.;
    float transition = soil ? .17 : treatment < .5 ? .20 : treatment < 1.5 ? .57 : .73;
    float factor = smoothstep(.04, .91, transition + .32 * bedding + .17 * (detail.a - .5));
    if (wind) {
        float junction = treatment < .5    ? .19 + .38 * bed + .41 * plate
                         : treatment < 1.5 ? .33 + .53 * bed - .26 * plate
                                           : .13 + .61 * plate + .28 * edge;
        factor = stage == 0 ? 0. : smoothstep(.13, .85, junction + .11 * (detail.a - .5));
        if (treatment > 2.5) {
            // A separate weathered painting occupies detached beds. The tread keeps
            // its earth pigment with only a small exposed-rock contribution.
            factor = soil ? .18 * bed : .12 + .61 * (1. - plate) * (.61 + .39 * bed);
        }
        if (role == 2) {
            factor *= .65;
        }
        if (role == 3 && stage >= 5) {
            factor = .45 + .50 * factor;
        }
    }
    vec2 other = uv + vec2(.3125, .6875);
    // The integrated GPU measured lower fence waits with coherent unconditional texture
    // reads. Keep the branch only as an offline comparison specialization.
#ifdef TERRAIN_CONDITIONAL_MAPS
    if (factor > 0.)
#endif
    {
        albedo = mix(albedo, textureGrad(secondaryPigment, other, dx, dy), factor);
        detail = mix(detail, textureGrad(secondaryRelief, other, dx, dy), factor);
    }
    // Opaque rock and soil carry roughness in linear alpha. The interpolated
    // vertex coverage still controls the exposed soil feather.
    vec3 response = vec3(albedo.a, 0., 0.);
    albedo.a = 1.;
#endif
    vec2 tangent = normalize(surface.xy), across = vec2(-tangent.y, tangent.x);
    vec3 local = detail.rgb * 2. - 1.;
    // Source normals encode +green up the image. Positive metric V points down/across the strip.
    // Height gradients use a footprint large enough to remain band-limited under minification.
    vec2 texels = max(1. / vec2(textureSize(reliefMap, 0)), max(abs(dFdx(uv)), abs(dFdy(uv))));
    // Registrations with no height map have identical height at all four neighbours.
    // Keep normal and pigment sampling, reflection and pass order unchanged.
    vec2 dh = vec2(0.);
#ifdef TERRAIN_MATERIAL
    // Solve the two screen-space height differential equations for the UV gradient.
    // This includes both registered heights, even where the geological blend changes.
    float determinant = dx.x * dy.y - dx.y * dy.x;
    vec2 gradient = vec2(0.);
    if (abs(determinant) > 1e-14) {
        vec2 h = vec2(dFdx(detail.a), dFdy(detail.a));
        gradient = vec2(h.x * dy.y - h.y * dx.y, dx.x * h.y - dy.x * h.x) / determinant * sizeReliefPlane.z /
                   sizeReliefPlane.xy;
    }
#else
    if (slotScale.z == 0.) {
        dh = vec2(sampleMap(reliefMap, uv + vec2(texels.x, 0), dx, dy).a -
                      sampleMap(reliefMap, uv - vec2(texels.x, 0), dx, dy).a,
                  sampleMap(reliefMap, uv + vec2(0, texels.y), dx, dy).a -
                      sampleMap(reliefMap, uv - vec2(0, texels.y), dx, dy).a);
    }
    vec2 gradient = dh * sizeReliefPlane.z / (2. * texels * sizeReliefPlane.xy);
#endif
    // A mirrored rib land increases V on the opposite side of its guide. The two Jacobians
    // distinguish it from a rotated land without reflecting the machined world-space slope.
    vec2 px = dFdx(positionM), py = dFdy(positionM);
    float orientation = (px.x * py.y - px.y * py.x) * (dx.x * dy.y - dx.y * dy.x) < 0. ? -1. : 1.;
    vec2 slope = (vec2(local.x, -local.y) - gradient * max(.12, local.z)) * slotScale.y;
    slope.y = slope.y * orientation - surface.z * max(.12, local.z);
#ifdef TERRAIN_MATERIAL
    if (wind) {
        slope += planeSlope;
    }
#endif
    vec3 n = normalize(vec3(tangent * slope.x + across * slope.y, max(.12, local.z)));
    // Diffuse pigment and roughness-dependent specular are evaluated in linear light.
    vec3 l = normalize(lightMode.xyz), halfway = normalize(l + vec3(0, 0, 1));
    float rough = clamp(response.x, .05, 1.), metal = response.y;
    float visibility = mix(1., .94 + .06 * detail.a, slotScale.y);
#ifdef TERRAIN_MATERIAL
    // Backed chambers and rear ledges receive less ambient light. Exposed soil has a
    // shallower local frame; surface.z tilts that frame independently of the pigment.
    if (wind) {
        visibility *= role == 4 ? .88 : 1.;
        if (stage >= 2 && role <= 3) {
            albedo.rgb *= mix(vec3(.76, .72, .67), vec3(1.10, 1.04, .96), plate);
        }
        if (stage >= 3 && role <= 3) {
            albedo.rgb *= 1. + .16 * edge * (1. - plate);
        }
        if (treatment > 2.5 && role == 3 && stage >= 5) {
            float rim = smoothstep(.0, .84, crossBed);
            albedo.rgb *= mix(vec3(.90, .79, .65), vec3(.27, .24, .31), rim);
            visibility *= 1. - .43 * rim;
        } else if (stage >= 5 && role == 3) {
            visibility *= .69 - .22 * pocket;
            albedo.rgb *= mix(vec3(.62, .67, .74), vec3(.85, .80, .72), bed);
        }
        // Dipping beds emerge near worn edges. Away from them, a broken undercut
        // turns into cool reflected light on the same rock face, without a backing quad.
        if (treatment > 2.5 && stage >= 5 && role <= 2) {
            float lee = smoothstep(.27, .85, pocket + .26 * (1. - plate)) * (.83 - .48 * edge);
            albedo.rgb *= mix(vec3(1.09, 1.03, .92), vec3(.46, .49, .63), lee);
            visibility *= 1. - .19 * lee;
            // Offset strata terminate against cross joints. A narrow lit bevel and its
            // recessed companion follow the dipping bed rather than the texture border.
            float dip = 18. * phase.x + 40. * phase.y + 1.65 * bedding + 1.9 * crossBed;
            float fault = sin(dip);
            float exposure = smoothstep(-.28,.69, sin(5.*phase.x-3.*phase.y)+.71*plate)
                           * smoothstep(.29,.76,cos(dip));
            float width = max(.065, fwidth(dip));
            float fissure = (1.-smoothstep(.02,.16+width,abs(fault))) * exposure;
            float bevel = (1.-smoothstep(.03,.18+width,abs(fault+.25))) * exposure;
            albedo.rgb *= mix(vec3(1.),vec3(.38,.32,.34),fissure);
            albedo.rgb *= 1. + .23 * bevel;

            if (role == 2) {
                float shadow=smoothstep(.16,.83,crossBed+.24*(1.-plate));
                albedo.rgb *= mix(vec3(1.04,.99,.90),vec3(.34,.29,.31),shadow);
            }
        }
        if (stage >= 6 && role <= 3) {
            albedo.rgb *= mix(vec3(1.), vec3(.84, .91, 1.07), .58 * bed * (1. - plate));
        }
    } else {
        visibility *= capTransition.y;
    }
    if (soil) {
        // Exposed sediment is a matte, granular lamina. Darker ferruginous pigment
        // separates the lip from its host where the CPU supplied an actual deposit.
        albedo.rgb *= vec3(.76, .67, .58);
    }
#endif
    vec3 diffuse = albedo.rgb * (.60 * visibility + .85 * max(dot(n, l), 0.));
    vec3 spec = mix(vec3(.045), mix(vec3(.58, .34, .13), albedo.rgb, .4), metal) *
                pow(max(dot(n, halfway), 0.), mix(95., 5., rough * rough)) * (1. - rough * .72);
    vec3 color = displayColor((diffuse + spec) * sizeReliefPlane.w);

    color = inspectSurface(color, albedo.rgb, n, detail.a, rough, metal);
    float weight = surface.w;
#ifdef TERRAIN_MATERIAL
    if (wind && !soil) {
        weight = 1.;
    }
    if (soil) {
        weight *= treatment < .5 ? .76 : treatment < 1.5 ? 1.32 : .92;
    }
#endif
    pixel = vec4(color, albedo.a * (1. - response.b) * clamp(weight, 0., 1.));
}
