#pragma once

#include <unordered_map>

#include "environment/TerrainConfig.hpp"
#include "rendering/GLState.hpp"
#include "rendering/RenderLayer.hpp"

// Per-layer GL-state overrides driven by the ImGui debug panel (DebugPanel.cpp, "Rendering" tab).
// Each layer's entry starts equal to GLStateFlags::forLayer(that layer) -- the same baseline every
// Renderable/ChunkRenderable/InstancedRenderable in that layer already computes at construction --
// so nothing changes until a checkbox is actually flipped in the panel.
// GLState::applyState() substitutes these fields onto the entity's own required state,
// scoped to the entity's own layer, before diffing against GLState::current.
namespace DebugState {

struct LayerDebugState {
    bool wireframe = false;
    bool depthTest = true;
    bool depthMask = true;
    bool cullFace = true;
    bool blend = true;
    bool depthClamp = false;
};

// Backing state for the panel's "All" section -- editing a checkbox there stamps that field
// across every entry in layerStates (see DebugPanel::renderDebugPanel()). Not read by
// applyState() itself; it's only a write-through convenience on top of layerStates.
inline LayerDebugState allState;

// Stats tab: toggled by the "Overlay" checkbox, drawn by DebugPanel::renderOverlay() every frame
// (independent of the debug panel's own visibility). currentFPS is updated once per frame in
// Game::run().
inline bool showFpsOverlay = false;
inline float currentFPS = 0.0f;

// Rendering tab: toggles Renderer::drawAxisLines()'s world-origin XYZ gizmo.
inline bool showAxisGizmo = false;

// Prints extra loading details to the console (textures saved, untextured materials, trunk sizes).
inline bool debugToggle = false;

// Foliage tab: draw leaves' depth first, so that only the front leaf at each pixel is lit.
inline bool leafDepthPass = false;

// Rendering tab: depth samples per pixel for ambient occlusion, 1 to 16.
inline int ssaoSamples = 8;
inline float ssaoMaxDistance = 100.0f;  // metres at which ambient occlusion has faded out
// Rendering tab: skip trees and other instances that nearer things hide (SceneDepth::hides).
inline bool occlusionCulling = true;
inline int hiddenInstances = 0;  // how many that skipped this frame
// Models and instances the camera's frustum holds, and how many the occlusion pass drew of them.
inline int ssaoCandidates = 0;
inline int ssaoDrawn = 0;

// Shadow tab: light shafts marched through the shadow maps (Renderer::renderVolumetrics()).
inline bool volumetricsEnabled = true;
inline float volumetricDensity = 0.0001f;  // share of light scattered per metre
inline float volumetricAnisotropy = 0.6f;
inline float volumetricMaxDistance = 300.0f;
inline int volumetricSteps = 16;
inline float volumetricSpotScattering = 1.0f;

// Sky tab: distant surfaces fade into the sky (combine.frag).
inline bool fogEnabled = true;
inline float fogVisibility = 40000.0f;  // metres; about where the terrain ends

// Sky tab: mist lying over the lowlands, thinning with height above the sea (mist.glsl).
inline bool mistEnabled = false;
inline float mistVisibility = 700.0f;  // metres at which 2% shows through, down at sea level
inline float mistHeight = 45.0f;       // metres up to thin by a factor of e
inline float mistScattering = 0.1f;    // how brightly the sun and lamps light it up

// Sky tab: while true, Game::updateWorldState() skips SunHelper::updateSunState() so the
// per-frame sun simulation doesn't stomp the debug panel's manual SunState edits (and so
// DebugPanel's cached "original" values have something stable to Revert to). Set the first time
// the Sky tab caches its baseline.
inline bool sunManualOverride = false;

// Sky tab: while true, time of day advances and the sun moves through a full day/night cycle.
inline bool sunMoving = true;

// Terrain > Noise tab: domain-warp params for getHeightAt() (strength is a world-space offset).
inline float warpFrequency = 0.00001f;
inline float warpStrength = 3000.0f;

// Terrain > Noise tab: global noise frequencies. Spatially uniform on purpose -- a biome-blended
// frequency samples at x*f(x), and the x*grad(f) term shears ripples/needles at transitions.
inline float lowlandFrequency = 0.0002f;
inline float mountainFrequency = 0.0000001f;

// Terrain > Noise tab: moisture/temperature pseudoNoise frequencies and the Gaussian falloff
// (sigma) used to weight each biome's distance from getHeightAt()'s moisture/temperature sample --
// smaller sigma makes biome transitions sharper, larger blends them more gradually.
inline float moistureFrequency = 0.00005f;
inline float temperatureFrequency = 0.00025f;
inline float biomeSigma = 0.35f;
// Mountain range layer: climate positions where it starts and completes, and its ground lift in m.
// Height of the sea surface in metres.
inline float seaLevel = 0.0f;
// Placed lakes: one roll per cell of lakeSpacing metres; size, depth and shore width in metres.
inline float lakeSpacing = 8000.0f;
inline float lakeChance = 0.35f;
inline float lakeSize = 3000.0f;
inline float lakeDepth = 30.0f;
inline float lakeShoreWidth = 1200.0f;
inline int lakeSeed = 1;
inline bool showWater = true;
inline float waveHeight = 1.2f;     // metres, shared between six swells
inline float waveChop = 0.8f;       // how sharply the swell crests pinch
inline float waterClarity = 14.0f;  // metres of water you can see through
inline float foamAmount = 0.8f;
inline bool waterReflections = true;

inline float foothillStart = -0.05f;
inline float fullMountains = 0.5f;
inline float groundRise = 800.0f;

// Ridged mountain tops: main crest spacing and height in metres, warp as a fraction of spacing.
inline float summitRidgeSpacing = 2500.0f;
inline float summitRidgeHeight = 800.0f;
inline float summitRidgeWarp = 0.25f;
inline float summitStart = 0.15f;  // mountain noise value where the ridges begin to fade in

// Terrain > Noise tab: amplitude (in world units) below which blended macro amplitude goes to the
// lowland layer, with the remainder going to the mountain layer.
inline float biomeAmplitudeSplit = 80.0f;

// Terrain > Noise tab: exponent sharpening the raw mountain fBm (sign-preserving pow) -- higher
// values carve flatter valleys and sharper peaks.
inline float mountainSharpness = 4.0f;

// Terrain > Noise tab: smoothstep thresholds (on blended macro amplitude) controlling where the
// mountain-micro erosion detail fades in.
inline float mountainMaskThresholdLow = 80.5f;
inline float mountainMaskThresholdHigh = 1200.0f;

// Terrain > Noise tab: Worley/cellular massif detail layered on top of the mountain shape for fine
// peak roughness. Called directly with raw world coordinates (see HeightMapGenerator::getHeightAt)
// rather than through an fBm octave loop, since cellSize IS the frequency for cellular noise.
inline float mountainMicroCellSize = 400.0f;
inline float mountainMicroSmoothing = 1.0f;  // 0 = sharp Voronoi creases, 1 = fully smooth
inline float mountainMicroSharpness = 1.0f;  // 1 = linear falloff, >1 = sharper peak, <1 = flatter
inline float mountainDetailStrength = 0.0f;

// Terrain > Noise tab: second Worley/cellular detail signal, tracing the cell-boundary ridge
// network (F2-F1) instead of massifEnvelope's per-cell dome -- also called directly with raw world
// coordinates (see HeightMapGenerator::getHeightAt).
inline float mountainMicroRidgeCellSize = 400.0f;
inline float mountainMicroRidgeSharpness = 1.0f;
inline float mountainMicroRidgeStrength = 0.0f;

// Terrain > Noise tab: ridged Perlin detail between the mountain shapes and the surface bumps.
inline float detailWavelength = 400.0f;  // size of the largest octave, in metres
inline float detailHeight = 60.0f;       // height of the largest octave, in metres
inline float detailRoughness = 0.5f;     // each finer octave's height relative to the one before
inline float detailWarp = 80.0f;         // how far ridges and Worley edges meander, in metres

// Terrain > Noise tab: multiplies the mountain layer's contribution to the final height (h =
// lowland*lowlandAmplitude + mountain*mountainAmplitude*debugAmplitudeScale), independent of
// biome-blended amplitude.
inline float debugAmplitudeScale = 2.0f;

// Per-layer submitted/rendered entity counts, refilled from scratch each frame by
// Renderer::renderBatches() -- "submitted" is however many entities/slots/instances existed
// in that layer this frame, "rendered" is however many survived frustum/occlusion culling and
// actually issued a draw call. Read by DebugPanel's Render Stats tab; not meant for anything else
// to depend on since it's cleared and repopulated every frame.
struct LayerRenderStats {
    int submitted = 0;
    int rendered = 0;
};
inline std::unordered_map<RenderLayer, LayerRenderStats> layerRenderStats;

inline std::unordered_map<RenderLayer, LayerDebugState> layerStates = [] {
    std::unordered_map<RenderLayer, LayerDebugState> states;
    for (RenderLayer layer : allRenderLayers) {
        GLStateFlags defaults = GLStateFlags::forLayer(layer);
        LayerDebugState state;
        state.depthTest = defaults.depthTest;
        state.depthMask = defaults.depthMask;
        state.cullFace = defaults.cullFace;
        state.blend = defaults.blend;
        state.depthClamp = defaults.depthClamp;
        // wireframe has no entity-driven counterpart -- always starts off.
        states[layer] = state;
    }
    return states;
}();

}  // namespace DebugState
