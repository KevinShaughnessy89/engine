// Where the lodge stands, so bumps, snow and grass don't come up through it, nor rain down.

// Min and max world XZ of its roof and its stairs; must match Lodge::parts.
const vec4 LODGE_PARTS[2] =
    vec4[2](vec4(52.58, -45.43, 59.31, -36.14), vec4(55.4, -36.54, 56.93, -35.29));

bool underLodge(vec2 worldXZ) {
    for (int i = 0; i < 2; i++) {
        if (all(greaterThan(worldXZ, LODGE_PARTS[i].xy)) &&
            all(lessThan(worldXZ, LODGE_PARTS[i].zw)))
            return true;
    }
    return false;
}
