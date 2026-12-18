#version 420 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D scene;
uniform sampler2D sunMask;  // a copy of the scene at bloom size, whose alpha is the sun mask
uniform float threshold;    // brightness where bloom starts
uniform float knee;         // how far below that it eases in

// The part of a color brighter than the threshold, easing in so highlights don't switch on.
vec3 brightPart(vec3 color) {
    float brightness = max(color.r, max(color.g, color.b));
    float soft = clamp(brightness - threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    float kept = max(soft, brightness - threshold) / max(brightness, 1e-4);
    return color * kept;
}

// Shrinks the scene to bloom size. Four taps, each already a 2x2 average, cover the 4x4 block this
// pixel stands for.
void main() {
    vec2 texel = 1.0 / vec2(textureSize(scene, 0));
    vec3 total = vec3(0.0);
    float weightTotal = 0.0;
    for (int x = -1; x <= 1; x += 2) {
        for (int y = -1; y <= 1; y += 2) {
            // A stray huge value would smear across the screen.
            vec3 color = min(texture(scene, TexCoords + vec2(x, y) * texel).rgb, vec3(100.0));
            // Dimmer taps count more, so one very bright texel can't sparkle after the shrink.
            float weight = 1.0 / (1.0 + dot(color, vec3(0.2126, 0.7152, 0.0722)));
            total += brightPart(color) * weight;
            weightTotal += weight;
        }
    }
    FragColor = vec4(total / weightTotal, texture(sunMask, TexCoords).a);
}
