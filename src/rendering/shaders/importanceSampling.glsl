// Evenly spread sample directions, aimed where a GGX surface reflects most.

const float PI = 3.14159265359;

vec2 hammersley(uint i, uint count) {
    return vec2(float(i) / float(count), float(bitfieldReverse(i)) * 2.3283064365386963e-10);
}

mat3 basisAround(vec3 N) {
    vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 right = normalize(cross(up, N));
    return mat3(right, cross(N, right), N);
}

vec3 directionFrom(float cosTheta, float phi) {
    float sinTheta = sqrt(max(0.0, 1.0 - cosTheta * cosTheta));
    return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

// A half vector in the space where the normal is +Z.
vec3 sampleGGX(vec2 u, float roughness) {
    float a = roughness * roughness;
    return directionFrom(sqrt((1.0 - u.y) / (1.0 + (a * a - 1.0) * u.y)), 2.0 * PI * u.x);
}
