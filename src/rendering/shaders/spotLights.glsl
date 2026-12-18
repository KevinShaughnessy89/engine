// The spot lights in the scene and the light each one delivers to a point. Include after #version.

const int MAX_SPOT_LIGHTS = 16;  // must match LightManager::maxSpotLights

struct SpotLight {
    vec4 positionRange;  // xyz position, w range
    vec4 direction;      // xyz unit direction the light points
    vec4 intensity;      // rgb color * intensity
    vec4 cone;           // x cos(inner), y cos(outer), z 1 / (cos(inner) - cos(outer)), w edge falloff
};

// Binding must match LightManager::bindingPoint.
layout(std140, binding = 1) uniform SpotLights {
    int spotLightCount;
    SpotLight spotLights[MAX_SPOT_LIGHTS];
};

const int MAX_SPOT_SHADOWS = 4;  // must match SpotShadowData::maxShadows

// Binding must match ShadowState::spotShadowBindingPoint.
layout(std140, binding = 2) uniform SpotShadows {
    mat4 spotShadowMatrices[MAX_SPOT_SHADOWS];  // world space to each light's clip space
    vec4 spotShadowParams[MAX_SPOT_SHADOWS];    // x near, y far, z world width of a texel at 1 m
};

// Binding must match ShadowState::spotShadowTextureUnit.
layout(binding = 26) uniform sampler2DArray spotShadowMaps;

// Depth along the light's axis for a depth stored in the map, undoing the perspective projection.
float spotShadowLinearDepth(float stored, float nearPlane, float farPlane) {
    return 2.0 * nearPlane * farPlane /
           (farPlane + nearPlane - (stored * 2.0 - 1.0) * (farPlane - nearPlane));
}

// How much of the light reaches fragPos: 1 in the open, 0 behind something, softened at the edge.
float spotShadowVisibility(SpotLight light, vec3 fragPos, vec3 normal) {
    if (light.direction.w < 0.0) return 1.0;  // this light has no shadow map
    int layer = int(light.direction.w + 0.5);
    vec4 params = spotShadowParams[layer];

    // A texel covers more world the farther it is, and a tilted surface spans more depth per texel,
    // so the point is pushed off its surface by about a texel before it's compared.
    vec4 clip = spotShadowMatrices[layer] * vec4(fragPos, 1.0);
    if (clip.w <= 0.0) return 1.0;
    float texelWorld = params.z * clip.w;
    clip = spotShadowMatrices[layer] * vec4(fragPos + normal * texelWorld * 1.5, 1.0);
    if (clip.w <= 0.0) return 1.0;

    // Past the map's far plane nothing was drawn, so the cleared depth would read as a blocker.
    if (clip.w >= params.y) return 1.0;

    vec3 ndc = clip.xyz / clip.w;
    vec2 uv = ndc.xy * 0.5 + 0.5;

    // A texel spans more depth the more the surface tilts away from the light, so ground seen at a
    // grazing angle needs far more slack than a wall facing the lamp.
    vec3 toLight = normalize(light.positionRange.xyz - fragPos);
    float cosTheta = clamp(dot(normal, toLight), 0.05, 1.0);
    float tanTheta = sqrt(1.0 - cosTheta * cosTheta) / cosTheta;
    float bias = texelWorld * (1.5 + min(tanTheta, 8.0));  // world units; clip.w is the depth

    vec2 texel = 1.0 / vec2(textureSize(spotShadowMaps, 0).xy);
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float stored =
                textureLod(spotShadowMaps, vec3(uv + vec2(x, y) * texel, float(layer)), 0.0).r;
            float blocker = spotShadowLinearDepth(stored, params.x, params.y);
            lit += clip.w - bias > blocker ? 0.0 : 1.0;
        }
    }
    return lit / 9.0;
}

const float SPOT_BLEED = 0.03;  // share of the beam's light that scatters into its surroundings

// How strongly a spot light reaches a point, before its color: inverse-square falloff that stops
// growing inside 1 m and fades in over that meter, so surfaces touching the lamp don't blow out.
float spotLightFalloff(SpotLight light, float rawDistanceSq) {
    float distanceSq = max(rawDistanceSq, 1.0);
    float nearFade = smoothstep(0.0, 1.0, sqrt(rawDistanceSq));
    float rangeSq = light.positionRange.w * light.positionRange.w;
    float rangeFade = clamp(1.0 - (distanceSq / rangeSq) * (distanceSq / rangeSq), 0.0, 1.0);
    return nearFade * rangeFade * rangeFade / distanceSq;
}

// Light that bounces around near the beam and fills in the dark around it. It has no cone and no
// surface direction, only a lean toward the way the lamp points.
vec3 spotLightBleed(SpotLight light, vec3 fragPos) {
    vec3 toLight = light.positionRange.xyz - fragPos;
    float distanceSq = dot(toLight, toLight);
    float facing = clamp(0.5 - 0.5 * dot(toLight * inversesqrt(max(distanceSq, 1e-4)), light.direction.xyz), 0.0, 1.0);
    return light.intensity.rgb * SPOT_BLEED * facing * facing * spotLightFalloff(light, distanceSq);
}

// The light arriving at fragPos from one spot light, and the direction toward it. Zero outside its
// cone and range; inside, it falls off with the square of the distance.
vec3 spotLightRadiance(SpotLight light, vec3 fragPos, out vec3 lightDir) {
    vec3 toLight = light.positionRange.xyz - fragPos;
    float rawDistanceSq = dot(toLight, toLight);
    lightDir = toLight * inversesqrt(max(rawDistanceSq, 1e-4));

    float coneT = clamp((dot(-lightDir, light.direction.xyz) - light.cone.y) * light.cone.z, 0.0, 1.0);
    float cone = pow(coneT, light.cone.w);
    return light.intensity.rgb * cone * spotLightFalloff(light, rawDistanceSq);
}

// Every spot light as plain diffuse, for shaders with their own simple lighting.
// The shadow lookup takes its own point and normal, so a surface that moves (swaying grass) can be
// shadowed where it's rooted instead of where it currently is.
vec3 spotLightsLambert(vec3 normal, vec3 fragPos, vec3 shadowPos, vec3 shadowNormal) {
    vec3 total = vec3(0.0);
    for (int i = 0; i < spotLightCount; i++) {
        vec3 lightDir;
        vec3 radiance = spotLightRadiance(spotLights[i], fragPos, lightDir);
        float diffuse = max(dot(normal, lightDir), 0.0);
        if (diffuse <= 0.0 || dot(radiance, radiance) <= 0.0) continue;
        total += radiance * diffuse * spotShadowVisibility(spotLights[i], shadowPos, shadowNormal) /
                 3.14159265;
    }
    return total;
}

vec3 spotLightsLambert(vec3 normal, vec3 fragPos) {
    return spotLightsLambert(normal, fragPos, fragPos, normal);
}

// As spotLightsLambert, with each light's shadow already looked up (0 skips the light entirely).
vec3 spotLightsLambertVisible(vec3 normal, vec3 fragPos, float visibility[MAX_SPOT_LIGHTS]) {
    vec3 total = vec3(0.0);
    for (int i = 0; i < spotLightCount; i++) {
        if (visibility[i] <= 0.0) continue;
        vec3 lightDir;
        vec3 radiance = spotLightRadiance(spotLights[i], fragPos, lightDir);
        total += radiance * max(dot(normal, lightDir), 0.0) * visibility[i] / 3.14159265;
    }
    return total;
}
