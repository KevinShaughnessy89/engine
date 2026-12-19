// Mist that lies over low ground and thins with height. Shared by the light shafts and the fog.

uniform float mistDensity;  // share of light it blocks per metre at mistBase, 0 for none
uniform float mistBase;     // world height below which it gets no thicker
uniform float mistHeight;   // metres up to thin by a factor of e

float mistAt(float height) {
    return mistDensity * exp(-max(height - mistBase, 0.0) / mistHeight);
}

// How much mist a ray crosses, as optical depth: exp(-result) of the light behind gets through.
float mistAlongRay(vec3 origin, vec3 direction, float rayLength) {
    // Solved exactly, so it needs no steps; the cap stops the overflow of a steep downward ray.
    float start = max(origin.y - mistBase, 0.0);
    float end = max(origin.y + direction.y * rayLength - mistBase, 0.0);
    float climb = (end - start) / mistHeight;
    float average = abs(climb) < 0.001 ? exp(-start / mistHeight)
                                       : (exp(-start / mistHeight) - exp(-end / mistHeight)) / climb;
    return mistDensity * average * rayLength;
}
