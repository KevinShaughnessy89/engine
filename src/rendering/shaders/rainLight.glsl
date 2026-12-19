// The light a raindrop sends toward the camera. Include after #version.

#include "spotLights.glsl"

uniform samplerCube skyMap;
uniform vec3 sunDirection;
uniform vec3 lightColor;

// A drop is a tiny lens: it shows the sky behind it, and flares when a light is behind it.
vec3 rainLight(vec3 worldPosition, vec3 viewRay) {
    vec3 refracted = normalize(vec3(viewRay.x, 0.5 * abs(viewRay.y) + 0.35, viewRay.z));
    vec3 light = textureLod(skyMap, refracted, 3.0).rgb;
    light += lightColor * (0.05 + 0.4 * pow(max(dot(viewRay, sunDirection), 0.0), 8.0));
    for (int i = 0; i < spotLightCount; i++) {
        vec3 toLight;
        vec3 radiance = spotLightRadiance(spotLights[i], worldPosition, toLight);
        light += radiance * (0.15 + 0.5 * pow(max(dot(viewRay, toLight), 0.0), 8.0));
    }
    return light;
}
