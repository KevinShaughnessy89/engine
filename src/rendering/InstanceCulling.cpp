#include "rendering/InstanceCulling.hpp"

#include <array>
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "CameraConstants.hpp"
#include "components/rendering/CloseUpTree.hpp"
#include "components/rendering/TerrainTreeImposter.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/ShaderProgram.hpp"

InstanceBounds::InstanceBounds(InstancedModel& model) {
    glm::vec3 localMin = model.getMinCoordinates();
    glm::vec3 localMax = model.getMaxCoordinates();
    for (int i = 0; i < 3; i++) {
        if (!std::isfinite(localMin[i]) || !std::isfinite(localMax[i])) return;  // never culled
    }
    // Yaw turns the model about its placement, so the horizontal reach is the widest corner's.
    float horizontal = glm::length(glm::max(glm::abs(glm::vec2(localMin.x, localMin.z)),
                                            glm::abs(glm::vec2(localMax.x, localMax.z))));
    float halfHeight = 0.5f * (localMax.y - localMin.y);
    centerHeight = 0.5f * (localMin.y + localMax.y);
    radius = std::sqrt(horizontal * horizontal + halfHeight * halfHeight);
}

entt::entity instanceGridKey(entt::entity entity) {
    ZoneScoped;
    if (const auto* imposter = Registry.try_get<TerrainTreeImposter>(entity)) return imposter->tree;
    if (const auto* closeUp = Registry.try_get<CloseUpTree>(entity)) return closeUp->tree;
    return entity;
}

namespace {
// The camera a depth image was drawn from.
struct DepthCamera {
    glm::mat4 view{1.0f};
    glm::vec3 eye{0.0f};
    glm::vec2 center{0.0f};  // in texels, where the view axis lands
    glm::vec2 focal{0.0f};   // texels per unit of slope
    glm::ivec2 size{0};
};

// Depth on its way back from the GPU; the fence says when it can be read without waiting.
struct DepthReadback {
    GLuint buffer = 0;
    GLsync fence = nullptr;
    DepthCamera camera;
};
std::array<DepthReadback, 3> depthReadbacks;
size_t nextReadback = 0;

GLuint blockFramebuffer = 0;
GLuint blockTexture = 0;
glm::ivec2 blockTextureSize{0};
ShaderProgram* downsampleShader = nullptr;

// The newest depth to have arrived, a frame or more old.
std::vector<float> arrivedDepth;
DepthCamera arrivedCamera;
float eyeShift = 0.0f;  // how far the camera has moved since
bool usable = false;
}  // namespace

void SceneDepth::init() {
    ZoneScoped;
    glGenFramebuffers(1, &blockFramebuffer);
    glGenTextures(1, &blockTexture);
    for (DepthReadback& readback : depthReadbacks) glGenBuffers(1, &readback.buffer);
    downsampleShader =
        new ShaderProgram(Config::ssaoVertexPath, Config::depthDownsampleFragmentPath);
}

void SceneDepth::readBack() {
    ZoneScoped;
    for (size_t i = 0; i < depthReadbacks.size(); i++) {
        DepthReadback& readback = depthReadbacks[(nextReadback + i) % depthReadbacks.size()];
        if (!readback.fence) continue;
        const GLenum status = glClientWaitSync(readback.fence, 0, 0);
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) break;
        glDeleteSync(readback.fence);
        readback.fence = nullptr;

        const size_t texels = readback.camera.size.x * readback.camera.size.y;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, readback.buffer);
        const void* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, texels * sizeof(float),
                                            GL_MAP_READ_BIT);
        if (data) {
            arrivedDepth.resize(texels);
            std::memcpy(arrivedDepth.data(), data, texels * sizeof(float));
            arrivedCamera = readback.camera;
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    if (!DebugState::occlusionCulling) arrivedDepth.clear();

    // Old depth says little about what's hidden once the camera has jumped elsewhere.
    constexpr float maxEyeShift = 5.0f;
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    eyeShift = glm::distance(view.position, arrivedCamera.eye);
    usable = !arrivedDepth.empty() && eyeShift < maxEyeShift;
}

void SceneDepth::capture(GLuint sceneDepthTexture, GLuint sceneFramebuffer) {
    ZoneScoped;
    DepthReadback& readback = depthReadbacks[nextReadback];
    if (!DebugState::occlusionCulling || readback.fence) return;
    TracyGpuZone("cull depth");

    const glm::ivec2 sceneSize(DisplayState::sceneWidth(), DisplayState::sceneHeight());
    const glm::ivec2 size = (sceneSize + blockSize - 1) / blockSize;
    const glm::vec2 halfScene = 0.5f * glm::vec2(sceneSize) / static_cast<float>(blockSize);
    const glm::mat4& projection = DisplayState::perspectiveMatrix;
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    readback.camera = {glm::lookAtRH(view.position, view.position + view.forward,
                                     CameraConstants::WORLD_UP_AXIS),
                       view.position, halfScene,
                       halfScene * glm::vec2(projection[0][0], projection[1][1]), size};

    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, blockFramebuffer);
    if (size != blockTextureSize) {
        blockTextureSize = size;
        glBindTexture(GL_TEXTURE_2D, blockTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, size.x, size.y, 0, GL_RED, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blockTexture,
                               0);
    }
    glViewport(0, 0, size.x, size.y);

    const GLStateFlags before = GLState::current;
    GLState::setDepthTest(false);
    GLState::setBlend(false);
    GLState::setWireframe(false);
    downsampleShader->use();
    glBindTexture(GL_TEXTURE_2D, sceneDepthTexture);
    downsampleShader->setInt("sceneDepth", 0);
    downsampleShader->setFloat("nearPlane", DisplayState::nearPlane);
    downsampleShader->setFloat("farPlane", DisplayState::farPlane);
    Display.getRenderer().drawQuad();

    glBindBuffer(GL_PIXEL_PACK_BUFFER, readback.buffer);
    glBufferData(GL_PIXEL_PACK_BUFFER, size.x * size.y * sizeof(float), nullptr, GL_STREAM_READ);
    glReadPixels(0, 0, size.x, size.y, GL_RED, GL_FLOAT, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    readback.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    nextReadback = (nextReadback + 1) % depthReadbacks.size();

    GLState::setDepthTest(before.depthTest);
    GLState::setBlend(before.blend);
    GLState::setWireframe(before.wireframe);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer);
    glViewport(0, 0, sceneSize.x, sceneSize.y);
}

bool SceneDepth::hides(const InstanceSphere& sphere, float visibleShare) {
    if (!usable) return false;
    const glm::vec3 center(arrivedCamera.view * glm::vec4(sphere.center, 1.0f));
    const float nearestDepth = 0.998f * (-center.z - sphere.radius);  // spare for depth rounding
    if (!(nearestDepth > DisplayState::nearPlane)) return false;

    const glm::vec2 middle =
        arrivedCamera.center + arrivedCamera.focal * glm::vec2(center) / -center.z;
    const glm::vec2 reach = arrivedCamera.focal * sphere.radius /
                            std::sqrt(center.z * center.z - sphere.radius * sphere.radius);

    // Moving slides near things across far ones, so the second look adds the nearest one's slide.
    float nearestOccluder = std::numeric_limits<float>::max();
    for (int look = 0; look < 2; look++) {
        const glm::vec2 slide =
            look == 0 ? glm::vec2(0.0f) : arrivedCamera.focal * eyeShift / nearestOccluder;
        const glm::vec2 low = glm::floor(middle - reach - slide);
        const glm::vec2 high = glm::ceil(middle + reach + slide);
        // Nothing is known about what was off that camera's screen.
        if (low.x < 0.0f || low.y < 0.0f || high.x > arrivedCamera.size.x ||
            high.y > arrivedCamera.size.y)
            return false;

        int texels = 0;
        int open = 0;
        // Top row first, since treetops are what usually shows.
        for (int y = static_cast<int>(high.y) - 1; y >= static_cast<int>(low.y); y--) {
            for (int x = static_cast<int>(low.x); x < static_cast<int>(high.x); x++) {
                const glm::vec2 offset =
                    (glm::vec2(x, y) + 0.5f - middle) / (reach + slide + 1.0f);
                if (glm::dot(offset, offset) > 1.0f) continue;
                const float depth = arrivedDepth[y * arrivedCamera.size.x + x];
                texels++;
                if (depth >= nearestDepth) {
                    if (visibleShare <= 0.0f) return false;
                    open++;
                }
                nearestOccluder = std::min(nearestOccluder, depth);
            }
        }
        if (texels == 0 || open > visibleShare * texels) return false;
        if (eyeShift < 0.01f) break;
    }
    return true;
}
