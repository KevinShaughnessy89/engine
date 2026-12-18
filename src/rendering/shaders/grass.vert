#version 430 core

#include "spotLights.glsl"
#include "grassBlade.glsl"

// Builds one vertex of a blade from the record grassBlades.comp left for it; only shading is here.

out vec3 color;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;

uniform int bladeSegments;
uniform bool fromEnd;  // simple blades are stored from the back of the buffer
uniform int bladeCapacity;

uniform samplerCube irradianceMap;
uniform vec3 sunPosition;
uniform vec3 lightColor;
uniform float ambientStrength;

const float ROOT_DEPTH = 0.06;  // hides gaps where the tessellated bumps dip below the root

void main() {
    GrassBlade blade = blades[fromEnd ? bladeCapacity - 1 - gl_InstanceID : gl_InstanceID];
    vec3 root = blade.rootHeight.xyz;
    float height = blade.rootHeight.w;
    vec2 lean = blade.leanFacing.xy;
    float angle = blade.leanFacing.z;
    float baseWidth = blade.leanFacing.w;
    vec4 colorShadow = unpackUnorm4x8(blade.bits.x);
    vec4 normalSky = unpackUnorm4x8(blade.bits.y);
    vec4 spotVisibility = unpackUnorm4x8(blade.bits.z);
    float detail = uintBitsToFloat(blade.bits.w);

    vec2 normalXZ = normalSky.xy * 2.0 - 1.0;
    vec3 normal = vec3(normalXZ.x, sqrt(max(0.0, 1.0 - dot(normalXZ, normalXZ))), normalXZ.y);
    vec3 side = vec3(-sin(angle), 0.0, cos(angle));

    // A quadratic Bezier curve from root to tip; the control point keeps the base upright.
    vec3 tipOffset = normalize(vec3(lean.x, 1.0, lean.y)) * height;
    vec3 control = vec3(0.0, 0.6 * height, 0.0);
    float t = float(gl_VertexID / 2) / float(bladeSegments);
    vec3 curve = 2.0 * t * (1.0 - t) * control + t * t * tipOffset;
    vec3 tangent = normalize(2.0 * (1.0 - t) * control + 2.0 * t * (tipOffset - control));

    // Fewer blades get wider to cover the same ground, and never thinner than a pixel.
    float width = baseWidth * (1.0 - t * t);
    float across = gl_VertexID == 2 * bladeSegments ? 0.0 : float(gl_VertexID % 2) - 0.5;
    vec3 position = root - vec3(0.0, ROOT_DEPTH, 0.0) * (1.0 - t) + curve + side * across * width;

    vec3 viewDir = normalize(viewPos - position);
    vec3 lightDir = normalize(sunPosition);
    vec3 bladeNormal = cross(side, tangent);
    bladeNormal *= sign(dot(bladeNormal, viewDir) + 1e-5);

    // Far grass is shaded as plain ground, so the edge of the field blends into the terrain.
    vec3 shadingNormal = normalize(normal + 0.5 * detail * bladeNormal);
    vec3 tipTint = mix(vec3(0.95, 1.35, 0.9), vec3(1.5, 1.45, 0.8), normalSky.w);
    vec3 albedo = colorShadow.rgb * mix(vec3(1.0), mix(vec3(0.32, 0.45, 0.35), tipTint, t), detail);

    // Thin blades glow when the sun is behind them.
    float backlight = 0.5 * detail * t * pow(max(dot(viewDir, -lightDir), 0.0), 4.0);
    float direct = (max(dot(shadingNormal, lightDir), 0.0) + backlight) / 3.14159265;
    vec3 ambient = textureLod(irradianceMap, shadingNormal, 0.0).rgb * ambientStrength * normalSky.z;

    float visibility[MAX_SPOT_LIGHTS];
    for (int i = 0; i < MAX_SPOT_LIGHTS; i++) visibility[i] = 0.0;
    visibility[0] = spotVisibility.x;
    visibility[1] = spotVisibility.y;
    visibility[2] = spotVisibility.z;
    visibility[3] = spotVisibility.w;
    color = albedo * (lightColor * direct * colorShadow.a + ambient +
                      spotLightsLambertVisible(shadingNormal, position, visibility));

    gl_Position = projection * view * vec4(position, 1.0);
}
