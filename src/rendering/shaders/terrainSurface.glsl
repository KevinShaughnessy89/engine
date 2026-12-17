// The terrain's baked normal and sky visibility, one texel per grid vertex.

uniform sampler2D normalMapBuffer;
uniform float worldTexelSize;       // world units per clipmap texel: gridSize / triangleCount
uniform float normalMapBufferSize;  // normalMapBuffer's actual texel dimension (its bufferSize)

// Normal XZ, then sky visibility.
vec3 bakedSurface(vec2 worldXZ) {
    // Texel centers sit on the grid vertices, hence the half-texel shift.
    return texture(normalMapBuffer, (worldXZ / worldTexelSize + 0.5) / normalMapBufferSize).rgb;
}

vec3 normalFromBaked(vec3 baked) {
    vec2 xz = baked.xy;
    return vec3(xz.x, sqrt(max(0.0, 1.0 - xz.x * xz.x - xz.y * xz.y)), xz.y);
}
