#include "ImageBasedLighting.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "SceneState.hpp"
#include "core/Core.hpp"
#include "environment/Weather.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/GLState.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/sky/SunHelper.hpp"

namespace {
const SunState& currentSun() {
    return Registry.get<SunState>(ModelRegistry.getEntity("sun"));
}

// Off-screen draws that must not be depth-tested, culled or blended; restores what was set before.
class CaptureState {
   public:
    CaptureState() : previous(GLState::current) {
        ZoneScoped;
        GLState::setDepthTest(false);
        GLState::setCullFace(false);
        GLState::setBlend(false);
    }
    ~CaptureState() {
        ZoneScoped;
        GLState::applyState(previous);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, DisplayState::screenWidth, DisplayState::screenHeight);
    }

   private:
    GLStateFlags previous;
};
}  // namespace

void ImageBasedLighting::init() {
    ZoneScoped;
    // Filters across cube edges; without it blurry reflections show the cube's seams.
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    int environmentMips = static_cast<int>(std::log2(environmentSize)) + 1;
    SceneState::environmentMap = createCubeMap(environmentSize, environmentMips);
    SceneState::irradianceMap = createCubeMap(irradianceSize, 1);
    SceneState::prefilterMap = createCubeMap(prefilterSize, prefilterMipCount);
    glGenFramebuffers(1, &captureFBO);

    float vertices[] = {-1.0f, 1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, -1.0f,
                        -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  -1.0f, -1.0f, 1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  -1.0f, -1.0f, 1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  -1.0f, 1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,

                        -1.0f, -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, -1.0f,
                        -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, 1.0f,  -1.0f, 1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, 1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  -1.0f, 1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  -1.0f, -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,

                        1.0f,  -1.0f, -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  -1.0f,
                        1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  1.0f,  -1.0f, -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,

                        -1.0f, -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, 1.0f,
                        1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  1.0f,  -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  -1.0f, -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,

                        -1.0f, 1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,
                        -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  -1.0f, 1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  -1.0f, 1.0f,  -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,

                        -1.0f, -1.0f, -1.0f, 1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  -1.0f, -1.0f,
                        1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  -1.0f, -1.0f, 1.0f,
                        0.0f,  0.0f,  1.0f,  0.0f,  0.0f,  1.0f,  -1.0f, -1.0f, 1.0f,  0.0f,  0.0f,
                        1.0f,  0.0f,  0.0f,  -1.0f, -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,
                        0.0f,  1.0f,  -1.0f, 1.0f,  1.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f};

    GLsizei stride = sizeof(float) * 9;

    glGenVertexArrays(1, &cubeVAO);
    glBindVertexArray(cubeVAO);
    glGenBuffers(1, &cubeVBO);
    glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (void*)0);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(4 * sizeof(float)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (void*)(7 * sizeof(float)));

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    // This runs during Game::init(), before the first updateWorldState() tick, so SunState is
    // still all zeros -- black sky colors, and a (0,0,0) sun position that sky.frag
    // normalize()s into NaN. Compute the sun before capturing from it.
    if (!DebugState::sunManualOverride) {
        SunHelper::updateSunState(Registry.get<SunState>(ModelRegistry.getEntity("sun")));
    }

    CaptureState captureState;
    generateBrdfLUT();
    for (int step = 0; step < refreshStepCount; step++) runRefreshStep(step);
}

void ImageBasedLighting::update() {
    ZoneScoped;
    if (nextStep == refreshStepCount) {
        if (!isSkyOutdated()) return;
        nextStep = 0;
    }
    CaptureState captureState;
    runRefreshStep(nextStep++);
}

void ImageBasedLighting::runRefreshStep(int step) {
    ZoneScoped;
    if (step == 0) {
        generateEnvironmentMap();
    } else if (step == 1) {
        generateIrradianceMap();
    } else {
        generatePrefilterMip(step - 2);
    }
}

bool ImageBasedLighting::isSkyOutdated() const {
    const SunState& sun = currentSun();
    return sun.position != capturedSun.position || sun.topColor != capturedSun.topColor ||
           sun.horizonColor != capturedSun.horizonColor ||
           sun.bottomColor != capturedSun.bottomColor ||
           Weather::overcast != capturedOvercast;
}

GLuint ImageBasedLighting::createCubeMap(int size, int mipCount) {
    ZoneScoped;
    GLuint cubeMap;
    glGenTextures(1, &cubeMap);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubeMap);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, mipCount, GL_RGBA16F, size, size);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER,
                    mipCount > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return cubeMap;
}

void ImageBasedLighting::renderToCube(ShaderProgram* shader, GLuint cubeMap, int mip, int size) {
    ZoneScoped;
    static const glm::vec3 origin(0.0f);
    static const glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);
    static const glm::mat4 faceViews[] = {
        glm::lookAt(origin, glm::vec3(1, 0, 0), glm::vec3(0, -1, 0)),
        glm::lookAt(origin, glm::vec3(-1, 0, 0), glm::vec3(0, -1, 0)),
        glm::lookAt(origin, glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)),
        glm::lookAt(origin, glm::vec3(0, -1, 0), glm::vec3(0, 0, -1)),
        glm::lookAt(origin, glm::vec3(0, 0, 1), glm::vec3(0, -1, 0)),
        glm::lookAt(origin, glm::vec3(0, 0, -1), glm::vec3(0, -1, 0))};

    shader->setMat4("projection", projection);
    glViewport(0, 0, size, size);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
    glBindVertexArray(cubeVAO);
    for (int face = 0; face < 6; face++) {
        shader->setMat4("view", faceViews[face]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, cubeMap, mip);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
    glBindVertexArray(0);
}

void ImageBasedLighting::generateEnvironmentMap() {
    ZoneScoped;
    TracyGpuZone("ibl: environment");
    capturedSun = currentSun();
    capturedOvercast = Weather::overcast;

    ShaderProgram* shader = Display.getSkyShader();
    shader->use();
    shader->setVec3("sunPosition", capturedSun.position);
    // The sky shader normally reads this same map, which mustn't be bound while it's drawn into.
    glActiveTexture(GL_TEXTURE0 + SceneState::skyMapTextureUnit);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    shader->setInt("skyMap", SceneState::skyMapTextureUnit);
    shader->setInt("skyOnly", 1);  // stars and clouds would flicker and shift the lighting
    renderToCube(shader, SceneState::environmentMap, 0, environmentSize);
    shader->setInt("skyOnly", 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, SceneState::environmentMap);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
}

void ImageBasedLighting::generateIrradianceMap() {
    ZoneScoped;
    TracyGpuZone("ibl: irradiance");
    ShaderProgram* shader = Display.getIrradianceShader();
    shader->use();
    shader->setInt("environmentMap", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, SceneState::environmentMap);
    renderToCube(shader, SceneState::irradianceMap, 0, irradianceSize);
}

void ImageBasedLighting::generatePrefilterMip(int mip) {
    ZoneScoped;
    TracyGpuZone("ibl: prefilter");
    ShaderProgram* shader = Display.getPrefilterShader();
    shader->use();
    shader->setInt("environmentMap", 0);
    shader->setFloat("roughness", static_cast<float>(mip) / (prefilterMipCount - 1));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, SceneState::environmentMap);
    renderToCube(shader, SceneState::prefilterMap, mip, prefilterSize >> mip);
}

// Depends only on the lighting formula, never on the sky, so it's made once.
void ImageBasedLighting::generateBrdfLUT() {
    ZoneScoped;
    glGenTextures(1, &SceneState::brdfLUT);
    glBindTexture(GL_TEXTURE_2D, SceneState::brdfLUT);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RG16F, brdfLUTSize, brdfLUTSize);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    Display.getBrdfLUTShader()->use();
    glViewport(0, 0, brdfLUTSize, brdfLUTSize);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           SceneState::brdfLUT, 0);
    Display.getRenderer().drawQuad();
}
