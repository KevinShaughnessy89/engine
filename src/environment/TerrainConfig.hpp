#pragma once

#include <cstdint>

struct TerrainConfig {
    // Mutable at runtime via the debug panel's Terrain tab (ChunkManager::regenerateTerrain()
    // rebuilds every GL/collision structure sized off this value when it changes).
    inline static int triangleCount = 32;
    // LOD n keeps every lodNStride-th grid vertex. Chunk borders are snapped to the LOD2 lattice so
    // neighbours at any LOD meet; triangleCount must be a multiple of lod2Stride for that to work.
    inline static constexpr int lod1Stride = 2;
    inline static constexpr int lod2Stride = 4;
    inline static constexpr bool useTriangleStrips = true;
    inline static constexpr int gridSize = 512;
    inline static constexpr int gridResolution = 2;
    inline static int lookUpRadius = 2;
    inline static constexpr uint32_t seed = 1337u;
    // Chunks within this radius stream in render-only (heightmap + LOD2 mesh, no collision);
    // collision triangles and full LOD meshes exist only inside lookUpRadius (see ChunkManager).
    // additive/multiplicative factors are hysterisis terms to avoid thrashing
    // Set from the debug panel's Terrain tab, followed by ChunkManager::regenerateTerrain().
    inline static int renderRadius = 20;
    // The load screen waits for this much; the rest streams in during play.
    inline static constexpr int initialLoadRadius = 8;
    // Trees stop here however far the terrain goes: their number grows with the area.
    inline static constexpr int treeRadius = initialLoadRadius;
    // Metres between spots that can hold a tree; avoid 10 and 20, where the tree noise is often 0.
    inline static constexpr float treeSpacing = 3.8f;
    // Roughly the distance in metres from one wood to the next.
    inline static constexpr float forestSize = 420.0f;
    // Higher leaves less forest: 0.05 covers about 37% of the land, 0.18 23%, 0.25 17%.
    inline static constexpr float forestStart = 0.18f;
    // Tree density out in the clearings, as a share of the density in the woods.
    inline static constexpr float loneTreeShare = 0.01f;
    inline static constexpr int groundCoverPerTree = 1;
    // Chance of one plant, boulder or log on each spot without a tree.
    inline static constexpr float openGroundCoverChance = 0.0072f;
    static int collisionCapacity() { return (4 * lookUpRadius) * (4 * lookUpRadius); }
    static int renderCapacity() { return (2 * (renderRadius + 2)) * (2 * (renderRadius + 2)); }
    // World-space distances at which ChunkModel::render switches LOD tiers (see
    // desiredLodForDistance in ChunkModel.cpp). Defaults match the original
    // 0.25/0.5 * (2 * lookUpRadius * gridSize) fractions; editable live from the debug panel's
    // Terrain tab, no regeneration needed since only the render-time tier pick reads these.
    inline static float lod1Distance = 512.0f;
    inline static float lod2Distance = 1024.0f;

    // World-space distance beyond which a tree switches from real geometry to its billboard
    // imposter.
    inline static float treeImposterDistanceLOD = 140.0f;
    // Nearer than this, a tree keeps all its leaves; beyond, it keeps (start / distance)^falloff.
    inline static float leafThinningStart = 15.0f;
    inline static float leafThinningFalloff = 1.0f;
    // Nearer than this, a tree is drawn with all its branches.
    inline static float treeCloseUpDistance = 36.0f;
    // World-space distance beyond which a tree's shadow is cast by a flat quad instead of its full
    // geometry; editable live from the debug panel's Shadow tab.
    inline static float treeShadowLODDistance = 100.0f;
};