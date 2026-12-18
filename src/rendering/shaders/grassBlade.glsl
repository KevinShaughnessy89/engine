// One blade's per-blade values: written once a frame by grassBlades.comp, read by grass.vert.

struct GrassBlade {
    vec4 rootHeight;  // xyz root on the ground, w height
    vec4 leanFacing;  // xy the tip's lean (sway included), z facing angle, w base width
    uvec4 bits;       // x color + sun shadow, y normal xz + sky + tint, z spots 0-3, w detail bits
};

// Detailed blades fill from the front and simple ones from the back, so each is one draw.
layout(std430, binding = 5) buffer GrassBlades {
    GrassBlade blades[];
};

// Matches GrassRenderer::GrassDraws: two DrawArraysIndirectCommands, detailed then simple.
layout(std430, binding = 7) buffer GrassDraws {
    uint detailedVertexCount;
    uint detailedBladeCount;
    uint detailedFirst;
    uint detailedBaseInstance;
    uint simpleVertexCount;
    uint simpleBladeCount;
    uint simpleFirst;
    uint simpleBaseInstance;
};

const int GRASS_SPOT_LIGHTS = 4;  // spot lights past these don't light grass
