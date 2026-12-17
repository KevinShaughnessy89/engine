#version 420 core

out vec4 FragColor;

uniform vec3 sunColor;

void main() {
    // Alpha marks these pixels as sun for the bloom pass; whatever draws in front covers the mark.
    // The disc keeps its true color here: scaling by intensity would tonemap it to plain white.
    FragColor = vec4(sunColor, 1.0);
}
