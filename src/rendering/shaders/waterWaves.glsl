// Gerstner swell shared by both water stages, so the lit normal matches the displaced surface.
uniform float time;
uniform float waveHeight;
uniform float waveChop;

const int WAVE_COUNT = 6;
// direction XZ, wavelength in metres, share of waveHeight
const vec4 WAVES[WAVE_COUNT] = vec4[](
    vec4(0.958, 0.287, 97.0, 0.34), vec4(0.707, 0.707, 61.0, 0.24),
    vec4(0.981, -0.196, 43.0, 0.17), vec4(0.287, 0.958, 29.0, 0.11),
    vec4(-0.447, 0.894, 21.0, 0.08), vec4(0.832, -0.555, 15.0, 0.06));

// Displaces the point at p and returns the surface normal and the height as -1..1.
vec3 gerstner(vec2 p, float scale, out vec3 normal, out float crest) {
    vec3 offset = vec3(0.0);
    vec3 n = vec3(0.0, 1.0, 0.0);
    for (int i = 0; i < WAVE_COUNT; i++) {
        vec2 d = WAVES[i].xy;
        float k = 6.2831853 / WAVES[i].z;
        float a = waveHeight * WAVES[i].w * scale;
        float phase = k * dot(d, p) - sqrt(9.81 * k) * time;
        float s = sin(phase);
        float c = cos(phase);
        offset += vec3(waveChop * a * d.x * c, a * s, waveChop * a * d.y * c);
        n -= vec3(d.x * k * a * c, waveChop * k * a * s, d.y * k * a * c);
    }
    normal = normalize(n);
    crest = offset.y / max(waveHeight * scale, 0.001);
    return offset;
}
