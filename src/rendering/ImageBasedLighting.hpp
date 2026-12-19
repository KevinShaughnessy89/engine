#pragma once

#include "components/rendering/SunState.hpp"

class ShaderProgram;

// Turns the sky into light: a blurred copy for diffuse (irradiance), and a set of increasingly
// blurred reflections for specular (prefilter), refreshed as the sun moves.
class ImageBasedLighting {
   public:
    void init();
    // Does one small step of a refresh per call, and nothing once the maps match the sky.
    void update();

    static constexpr int environmentSize = 128;
    static constexpr int irradianceSize = 32;
    static constexpr int prefilterSize = 64;
    static constexpr int prefilterMipCount = 5;  // must match PREFILTER_LAST_MIP in pbr.glsl
    static constexpr int brdfLUTSize = 128;

   private:
    static constexpr int refreshStepCount = 2 + prefilterMipCount;

    void runRefreshStep(int step);
    void generateEnvironmentMap();
    void generateIrradianceMap();
    void generatePrefilterMip(int mip);
    void generateBrdfLUT();
    void renderToCube(ShaderProgram* shader, GLuint cubeMap, int mip, int size);
    GLuint createCubeMap(int size, int mipCount);
    bool isSkyOutdated() const;

    GLuint captureFBO = 0, cubeVAO = 0, cubeVBO = 0;
    SunState capturedSun;
    float capturedOvercast = 0.0f;
    int nextStep = refreshStepCount;  // refreshStepCount means no refresh is under way
};
