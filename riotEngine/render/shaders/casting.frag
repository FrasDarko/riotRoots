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
layout(set = 2, binding = 4) uniform sampler2D boundaryField;
layout(set = 2, binding = 5) uniform sampler2D plateField;
layout(set = 2, binding = 6) uniform sampler2D facetField;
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
#ifdef ROOM_MATERIAL
    vec4 finishTintWear;
    vec4 finishUv; // Scale in local material axes, followed by cosine and sine of the rotation.
    vec4 finishOptics;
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
const float sharedPlateLevel = .36;

// Superimpose the painted height on the plate field. Keep the texture's native contrast
// for the bevel threshold. Mid-grey paint contributes no displacement to the plate.
float registeredRockHeight(float plateLevel, float grain) {
    return plateLevel + (grain - .5);
}

float neighborRockHeight(vec2 fieldUv, vec2 paintUv, vec2 dx, vec2 dy) {
    vec4 plate = texture(plateField, fieldUv);
    float grain = textureGrad(reliefMap, paintUv, dx, dy).a;
    return registeredRockHeight(mix(plate.r, sharedPlateLevel, plate.a), grain);
}

float treadHash(vec2 cell) {
    vec2 p = fract(cell * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float treadNoise(vec2 worldM) {
    // Each owner receives world metres reduced by whole 16-tile periods. Fit an integer
    // number of noise cells to each period and wrap all four corners across its seam.
    vec2 periodM = 16. * sizeReliefPlane.xy;
    vec2 cells = max(vec2(1.), round(3.5 * periodM));
    vec2 p = worldM * (cells / periodM);
    vec2 lo = mod(floor(p), cells);
    vec2 hi = mod(lo + 1., cells);
    vec2 f = fract(p);
    f = f * f * (3. - 2. * f);
    return mix(mix(treadHash(lo), treadHash(vec2(hi.x, lo.y)), f.x),
               mix(treadHash(vec2(lo.x, hi.y)), treadHash(hi), f.x), f.y);
}

// UV and mesh Y increase downwards. Reconstruct and light the relief in a Y-up frame.
vec3 stylizedRock(vec2 uv, vec2 dx, vec2 dy, float hCenter, vec3 baseLinear, float sdfM,
                  vec2 inward, float bearing, out vec3 texNormal) {
    // The brush spans half a registered material tile. Step by the same physical distance
    // in both the painted height map and the formation's cached plate field.
    const float uvStep = .004;
    vec2 stepM = .5 * sizeReliefPlane.xy * uvStep;
    vec2 fieldStep = stepM * vec2(capTransition.x, surface.w);
    float hRight = neighborRockHeight(surface.xy + vec2(fieldStep.x, 0.), uv + vec2(uvStep, 0.), dx, dy);
    float hUp = neighborRockHeight(surface.xy - vec2(0., fieldStep.y), uv - vec2(0., uvStep), dx, dy);
    vec2 slope = vec2(hRight - hCenter, hUp - hCenter) * (2.2 * slotScale.y);
    texNormal = normalize(vec3(-slope, 1.));

    // Use the preview light's XY direction. The positive Z fill also defines the front-light preset.
    vec3 lightDir = normalize(vec3(lightMode.x, -lightMode.y, .65));
    float lightFactor = smoothstep(-.35, .85, dot(texNormal, lightDir));
    vec3 baseAlbedo = displayColor(baseLinear);
    vec3 litColor = mix(baseAlbedo * vec3(.36, .24, .20), baseAlbedo * 1.15, lightFactor);
    float bevel = clamp((hCenter - hUp) * 4., 0., 1.);
    float rimHighlight = smoothstep(.45, .85, bevel) * lightFactor;
    litColor += vec3(1., .88, .68) * (.14 * rimHighlight);

    // The farthest effect is the arch shadow. Bearings entirely inside a shared mass
    // expose no silhouette, so both cases can skip all boundary work.
    if (sdfM <= -.65 || bearing >= 1.) {
        return litColor;
    }
    vec2 surfaceNormal = vec2(-inward.x, inward.y) / max(length(inward), .0001);
    float top = smoothstep(.35, .75, surfaceNormal.y);
    vec3 edgeColor = litColor;
    // Noise moves only the two paint transitions, by at most six centimetres.
    if (top > 0. && sdfM > -.54) {
        float noisyDist = sdfM + (treadNoise(metres) - .5) * .12;
        float tread = smoothstep(-.32, -.18, noisyDist) * top;
        vec3 treadColor = mix(baseAlbedo, vec3(.94, .78, .54), .65) * (.85 + .25 * lightFactor);
        float contact = smoothstep(-.48, -.34, noisyDist) * (1. - smoothstep(-.34, -.25, noisyDist)) * top;
        edgeColor = mix(edgeColor * mix(1., .72, contact), treadColor, tread);
    }

    // Write the descending arch mask with ordered smoothstep endpoints as required by GLSL.
    float bottom = 1. - smoothstep(-.75, -.15, surfaceNormal.y);
    float archDepth = smoothstep(-.65, 0., sdfM) * bottom;
    edgeColor = mix(edgeColor, edgeColor * vec3(.28, .22, .28), .75 * archDepth);
    float outline = 1. - smoothstep(0., .035, abs(sdfM));
    edgeColor *= mix(1., .55, .6 * outline);
    return mix(edgeColor, litColor, bearing);
}

// The polygon bake resolves overlaps once. All projections, including fracture sidewalls,
// are sampled through the authoritative triangles so a real opening stays empty.
vec4 rockPlate() {
    vec4 boundary = texture(boundaryField, surface.xy);
    vec4 plate = texture(plateField, surface.xy);
    vec4 facet = texture(facetField, surface.xy);
    int stage = int(geologicalStage.y);
    bool complete = stage >= 7;
    vec3 distanceM = 4. * boundary.gba;
    float solidM = (2. * boundary.r - 1.) * 4.;
    // Within a surveyed bearing both owners expose the same registered stone. Blending the
    // physical inputs first keeps directional light, material inspectors and pigment continuous.
    float bearing = plate.a;
    plate.rgb = mix(plate.rgb, vec3(sharedPlateLevel, .51, .0), bearing);
    facet = mix(facet, vec4(.46, .51, 0., .46), bearing);
    distanceM = mix(distanceM, vec3(4.), bearing);
    float wall = smoothstep(.26, .84, facet.b);
    float bevel = smoothstep(.07, .38, facet.b) * (1. - wall);
    float height = 2. * plate.r;
    float depthM = max(0., facet.a - .25) * (16. / .75);
    // Integer harmonics on the CPU-reduced 16-tile world period meet exactly at section
    // boundaries. The two dominant wavelengths are 12.7 and 14.1 m with the 6.4 m registration.
    vec2 phase = metres * (6.2831853 / (16. * sizeReliefPlane.xy));
    float macro = .57 * sin(dot(phase, vec2(8., 1.))) + .43 * cos(dot(phase, vec2(2., -7.)));
    float opening = 1. - smoothstep(.08, 1.55, distanceM.z);
    float deep = complete ? smoothstep(1.45, 5.8, depthM) * smoothstep(.35, 1.7, distanceM.z) : 0.;
    float mineral = mix(plate.g, .51 + .23 * macro, .78 * deep);
    // Keep equal physical scale on both axes, also on a narrow shaft. Plate geometry supplies
    // its orientation; the painted grain continues through the actual receiver underneath.
    vec2 brush = 2. * metres;
    vec2 shift = vec2(.29, -.18) * mineral;
    if (complete) {
        shift += vec2(.62, -.42) * macro;
    }
    vec2 uv = (brush + shift) / sizeReliefPlane.xy;
    vec2 dx = dFdx(brush) / sizeReliefPlane.xy, dy = dFdy(brush) / sizeReliefPlane.xy;
    vec4 fresh = textureGrad(pigment, uv, dx, dy);
    // Rotate and scale the worn exposure isotropically. Its independent recurrence breaks the
    // primary tile's diagonal repeats. Integer sixteenths meet at the wrapped world coordinates.
    const mat2 wornFrame = mat2(12., 4., -4., 12.) / 16.;
    vec2 wornUv = wornFrame * uv + vec2(.31, .67);
    vec2 wornDx = wornFrame * dx, wornDy = wornFrame * dy;
    vec4 worn = textureGrad(secondaryPigment, wornUv, wornDx, wornDy);
    float mixPaint =
        stage >= 1 ? clamp(.16 + .52 * mineral + .14 * wall + (complete ? .23 * macro : 0.), 0., 1.) : 0.;
    vec4 paint = mix(fresh, worn, mixPaint);
    vec4 freshRelief = textureGrad(reliefMap, uv, dx, dy);

    // Signed metric gradients distinguish the inner soffit from an exposed walking crest.
    vec2 pixelM = vec2(dFdx(positionM.x), dFdy(positionM.y));
    vec2 invPixel =
        vec2(abs(pixelM.x) > 1e-7 ? 1. / pixelM.x : 0., abs(pixelM.y) > 1e-7 ? 1. / pixelM.y : 0.);
    vec2 inward = vec2(dFdx(solidM), dFdy(solidM)) * invPixel;
    // A low fracture side exposes a small notch into sky. Protect crests and grounded feet.
    float coverage = 1.;
    // A chip can extend at most 0.105 m. Skip the boundary work over the body of the rock.
    if (stage >= 6 && solidM < .105 && wall > 0.) {
        vec2 invExtent = vec2(capTransition.x, surface.w);
        vec2 pitchM = 1. / (vec2(textureSize(boundaryField, 0)) * invExtent);
        float exposed =
            smoothstep(.66, .92, length(inward)) * max(opening, smoothstep(.38, .85, abs(inward.x))) *
            smoothstep(.55, .96, distanceM.x) * smoothstep(.45, .85, geologicalStage.z - positionM.y) *
            (1. - smoothstep(.36, .55, max(pitchM.x, pitchM.y)));
        if (surface.z > .5) {
            exposed *= smoothstep(.55, 1.15, min(surface.y, 1. - surface.y) / invExtent.y);
        }
        float cutM = exposed * wall * clamp(.135 - .08 * plate.r, .035, .105);
        coverage = cutM > .015 && solidM < cutM ? 0. : 1.;
    }

    vec3 albedo = paint.rgb * mix(vec3(.70, .75, .80), vec3(1.28, 1.14, .94), mineral);
    float rough = clamp(paint.a + .06 * wall, .06, 1.);
    // The unlit pigment and height inspectors show the source inputs even with relief disabled.
    int view = int(lightMode.w);
    bool inspectRockInput = view == 3 || view == 6;
    if (complete && (slotScale.y > 0. || inspectRockInput)) {
        vec3 pigmentRgb = mix(albedo * (1. + macro * .094), vec3(.39, .255, .16), .51 * deep);
        vec3 baseLinear = pigmentRgb * (1. - .27 * plate.b);
        float hCenter = registeredRockHeight(plate.r, freshRelief.a);
        vec3 texNormal;
        vec3 color = stylizedRock(uv, dx, dy, hCenter, baseLinear, -solidM, inward, bearing, texNormal);
        vec3 worldNormal = vec3(texNormal.x, -texNormal.y, texNormal.z);
        return vec4(inspectSurface(color * sizeReliefPlane.w, pigmentRgb, worldNormal, hCenter, rough, 0.),
                    coverage);
    }

    // Earlier composition studies retain their continuous relief and crest treatment.
    vec2 awayFromWalk = vec2(dFdx(distanceM.x), dFdy(distanceM.x)) * invPixel;
    float stock = smoothstep(.17, .67, .59 * mineral + .46 * plate.r - .44 * wall);
    float thicknessM = min(.30 + .20 * stock, 2. * facet.a);
    float below = distanceM.x - thicknessM;
    float cap = complete ? stock * (1. - smoothstep(-.055, .04, below)) : 0.;
    float contact =
        complete ? stock * smoothstep(-.035, .04, below) * (1. - smoothstep(.05, .19, below)) : 0.;
    float cavity = complete ? opening * smoothstep(.16, .65, distanceM.x) : 0.;
    // Decode the normal of the winning triangle including its exposed side. On the
    // inner arch rotate it into the cavity. Direct response always follows the light.
    vec2 nxy = facet.rg * 2. - 1.;
    vec3 n = normalize(vec3(nxy, sqrt(max(.002, 1. - dot(nxy, nxy)))));
    if (cavity > 0.) {
        float liningM = .26 + .38 * stock + .12 * wall;
        float lining = cavity * (1. - smoothstep(liningM - .06, liningM + .11, distanceM.z));
        vec3 soffit = normalize(vec3(-1.85 * inward, .57));
        n = mix(n, soffit, .74 * lining);
    }
    n = normalize(mix(vec3(0., 0., 1.), n, stage >= 2 ? slotScale.y * (1. - .77 * deep) : 0.) +
                  vec3(-.60 * cavity * inward + awayFromWalk * (.62 * contact - .69 * cap), 0.));
    vec4 wornRelief = textureGrad(secondaryRelief, wornUv, wornDx, wornDy);
    vec4 detail = mix(freshRelief, wornRelief, mixPaint);
    vec2 freshSlope = (freshRelief.rg * 2. - 1.) * vec2(1., -1.);
    vec2 wornSlope = (wornRelief.rg * 2. - 1.) * vec2(1., -1.);
    vec2 micro = mix(freshSlope, transpose(wornFrame) * wornSlope, mixPaint);
    n = normalize(n + vec3(micro * slotScale.y * (.36 - .22 * deep), 0.));
    vec3 light = normalize(lightMode.xyz);
    float key = max(dot(n, light), 0.);
    float shelter =
        clamp((stage >= 3 ? .63 * plate.b * (1. - .63 * deep) : 0.) + .68 * cavity + .45 * contact, 0., .9);
    albedo *= mix(vec3(1.), vec3(1.33, 1.20, 1.01), cap);
    if (complete) {
        albedo *= 1. + macro * .094;
        albedo = mix(albedo, vec3(.39, .255, .16), .51 * deep);
    }
    vec3 fill = mix(vec3(.46, .44, .41), vec3(.24, .275, .34), shelter);
    vec3 sun = vec3(1.10, 1.025, .92) * key * (1. - .66 * shelter);
    float sheen = (.018 + .027 * bevel) *
                  pow(max(0., dot(n, normalize(light + vec3(0., 0., 1.)))), mix(80., 6., rough * rough));
    // Diffuse sky bounce in the turning soffit carries less of the ochre key colour.
    // The painterly grain survives in luminance and remains intrinsic in the albedo view.
    vec3 bounce =
        mix(albedo * fill, dot(albedo, vec3(.2126, .7152, .0722)) * vec3(.26, .275, .35), .69 * cavity);
    vec3 lit = displayColor((bounce + albedo * sun + sheen) * sizeReliefPlane.w);
    // The height inspector retains the registered fine grain on the two-metre plate range.
    float grainM = (detail.a - .5) * sizeReliefPlane.z;
    float relief = clamp(.5 * (height + grainM) + .07 * cap - .10 * cavity, 0., 1.);
    return vec4(inspectSurface(lit, albedo, n, relief, rough, 0.), coverage);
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
#ifdef ROOM_MATERIAL
    mat2 textureRotation=mat2(finishUv.z,finishUv.w,-finishUv.w,finishUv.z);
    uv=textureRotation*(uv/finishUv.xy);
#endif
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
        // Compact grain across the exposed tread and soil pockets. The integer tile frequency
        // is continuous across the world-origin reduction used for every owner.
        if (role == 4 || role == 5) {
            uv = (role == 5 ? 4. : 3.) * world + vec2(.12 * fold, -.08 * outcrop);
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
#ifdef ROOM_MATERIAL
    // Weathering follows the registered pigment and height instead of a second patterned overlay.
    float wear=finishTintWear.a*(.35+.65*max(detail.a,dot(albedo.rgb,vec3(.213,.715,.072))));
    albedo.rgb*=finishTintWear.rgb;
    albedo.rgb=mix(albedo.rgb,albedo.rgb*.84+vec3(.035,.029,.021),wear);
    response.r=mix(response.r,.82,wear);
#endif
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
#ifdef ROOM_MATERIAL
    slope=transpose(textureRotation)*slope;
#endif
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
        if (role == 4 && treatment > 2.5 && stage >= 3) {
            // The measured rear tread reaches the authored contact at zero offset.
            // Expose warm sandstone between soil deposits using its registered grain.
            float exposure = smoothstep(.16, .77, .64 * detail.a + .36 * bed);
            float nearContact = 1. - smoothstep(.03, .42, abs(capTransition.x));
            albedo.rgb *= mix(vec3(1.08, 1.04, .99), vec3(1.47, 1.30, 1.05),
                              exposure * (.72 + .28 * nearContact));
            visibility = mix(visibility, 1., exposure);
        }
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
        albedo.rgb *= wind && treatment > 2.5 ? vec3(.61, .52, .46) : vec3(.76, .67, .58);
    }
#endif
    vec3 diffuse = albedo.rgb * (.60 * visibility + .85 * max(dot(n, l), 0.));
    vec3 spec = mix(vec3(.045), mix(vec3(.58, .34, .13), albedo.rgb, .4), metal) *
                pow(max(dot(n, halfway), 0.), mix(95., 5., rough * rough)) * (1. - rough * .72);
    vec3 color = displayColor((diffuse + spec) * sizeReliefPlane.w);

#ifdef ROOM_MATERIAL
    // An exposed rear window transmits exterior light into the room. The original glass map
    // controls its distribution; the crown receives more sky than the sheltered sill.
    if (slotScale.x == 8. && capTransition.y < 0.) {
        vec2 pane = clamp(vec2(capTransition.x, -1. - capTransition.y), 0., 1.);
        float jamb = smoothstep(.0, .19, min(pane.x, 1. - pane.x));
        // Rolled glass brightens toward the open upper sky, with a cooler reflected sill.
        // The registered transmission and painterly luminance preserve variation within each light.
        float crown=smoothstep(.04,finishOptics.w,1.-pane.y);
        float sky=response.b*(.29+.71*jamb)*(.37+.63*crown)*
                  (.83+.17*dot(albedo.rgb,vec3(.21,.72,.07)));
        // Height and roughness soften the rolled glass without painting over its master pigment.
        float haze=mix(.84,1.08,response.r);
        vec3 transmitted = mix(vec3(.33,.44,.47),vec3(.98,.61,.30),crown) * sky * haze *
                           finishOptics.y * (.68 + .32 * max(l.z, 0.));
        color = displayColor((diffuse + spec) * sizeReliefPlane.w + transmitted);
        albedo.a = max(albedo.a, .90);
        response.b *= .18;
    } else if (capTransition.y < -2.5) {
        // The rear sheet receives less indirect light beside its returns and under the ceiling.
        vec2 room = clamp(vec2(capTransition.x, -3. - capTransition.y), 0., 1.);
        float exposed = smoothstep(.0, finishOptics.z, min(room.x, 1. - room.x)) *
                        smoothstep(.0, .875 * finishOptics.z, min(room.y, 1. - room.y));
        color = displayColor((diffuse * mix(vec3(.48,.53,.55), vec3(1.05,1.10,1.08), exposed) + spec) *
                             sizeReliefPlane.w);
    }
#endif
#ifdef ROOM_MATERIAL
    albedo.a*=finishOptics.x;
#endif
    color = inspectSurface(color, albedo.rgb, n, detail.a, rough, metal);
    float weight = surface.w;
#ifdef TERRAIN_MATERIAL
    if (wind && !soil && role != 4) {
        weight = 1.;
    }
    if (wind && role == 4) {
        weight = smoothstep(0., .56, weight);
    }
    if (soil) {
        weight *= treatment < .5 ? .76 : treatment < 1.5 ? 1.32 : .92;
    }
#endif
    pixel = vec4(color, albedo.a * (1. - response.b) * clamp(weight, 0., 1.));
}
