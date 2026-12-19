#version 420 core

#include "weather.glsl"

out vec4 FragColor;

uniform vec3 sunColor;

void main() {
    // Dissolves behind the clouds already drawn here; blending isn't an option, as alpha is a mask.
    float dither =
        fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    if (dither < smoothstep(0.1, 0.7, overcast)) discard;

    // Alpha marks these pixels as sun for the bloom pass; whatever draws in front covers the mark.
    // The disc keeps its true color here: scaling by intensity would tonemap it to plain white.
    FragColor = vec4(sunColor, 1.0);
}
