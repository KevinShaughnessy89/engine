#version 420 core

#include "pbr.glsl"

out vec4 FragColor;

in vec2 TexCoords;
flat in vec3 InstancePos;
flat in float Rotation;
in vec3 TintColor;
in vec3 Normal;

uniform sampler2D treeAtlasTexture;
uniform vec3 viewPos;
uniform vec3 sunPosition;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform int gridRes;

vec2 octEncode(vec3 n) {
    n = normalize(n);
    float l1norm = abs(n.x) + abs(n.y) + abs(n.z);
    return n.xy / l1norm;  // [-1, 1]
}

void main() {
    vec3 viewDir = normalize(viewPos - InstancePos);

    // The atlas was baked around the unturned tree, so look the view up in the tree's frame.
    float c = cos(Rotation);
    float s = sin(Rotation);
    vec3 treeView = vec3(c * viewDir.x + s * viewDir.z, viewDir.y, c * viewDir.z - s * viewDir.x);
    vec2 oct = octEncode(treeView);  // [-1, 1]
    vec2 gridUV = oct * 0.5 + 0.5;  // [0, 1]

    // Snap to the single nearest baked tile (no cross-tile blending).
    ivec2 tile = clamp(ivec2(floor(gridUV * float(gridRes))), ivec2(0), ivec2(gridRes - 1));

    vec2 tileOrigin = vec2(tile) / float(gridRes);
    vec2 finalUV = tileOrigin + TexCoords / float(gridRes);

    vec4 texColor = texture(treeAtlasTexture, finalUV);
    if (texColor.a < 0.5) discard;

    // Same ambient + direct-light combination as terrain.frag/instancedModel.frag,
    // minus the specular term -- the billboard's normal is only a camera-facing approximation, so
    // a GGX highlight on it would just look like a wandering hotspot rather than real geometry.
    vec3 norm = normalize(Normal);
    vec3 lightDir = normalize(sunPosition);
    vec3 H = normalize(viewDir + lightDir);
    vec3 irradiance = texture(irradianceMap, norm).rgb;
    float NdotL = max(dot(norm, lightDir), 0.0);

    vec3 albedo = wetAlbedo(texColor.rgb * TintColor);
    // About what the real trees hold, with more toward the crown.
    albedo = mix(albedo, SNOW_ALBEDO, snowCover * mix(0.15, 0.55, TexCoords.y));

    // Same Lambertian normalization (kD, /pi) as instancedModel.frag's diffuse term, so the
    // two match in brightness under identical sun/ambient conditions.
    vec3 F = F_Schlick(max(dot(H, viewDir), 0.0), vec3(0.04));
    vec3 kD = vec3(1.0) - F;
    vec3 diffuse = kD * albedo / PI;

    // Stands in for CrownLight in instancedModel.vert, and for its leaves' sky sheen.
    float crownLight = mix(0.55, 1.0, smoothstep(0.2, 0.8, TexCoords.y));
    vec3 ambient = irradiance * (albedo + 0.04) * ambientStrength * crownLight;
    vec3 direct = diffuse * lightColor * NdotL * mix(0.6, 1.0, crownLight);

    FragColor = vec4(ambient + direct, texColor.a);
}
