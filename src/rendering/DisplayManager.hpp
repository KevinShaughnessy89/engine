#pragma once
#include "core/PrecompiledHeader.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/ShaderType.hpp"

class ShaderProgram;
class Renderer;
class Model;
class ComputeShader;

class DisplayManager {
   public:
    DisplayManager();
    ~DisplayManager();
    Renderer renderer;
    ShaderProgram* getModelShader();
    ShaderProgram* getAnimatedModelShader() { return animatedModelShader; }
    ShaderProgram* getLightShader();
    ShaderProgram* getTerrainShader();
    ShaderProgram* getSkyShader();
    ShaderProgram* getParticleShader();
    Renderer& getRenderer() { return renderer; }
    void setRendererWindowHeight(int height) { renderer.setWindowHeight(height); }
    void setRendererWindowWidth(int width) { renderer.setWindowWidth(width); }
    void loadShaders();
    void useModelShader();
    void useLightShader();
    void useTerrainShader();
    void useSkyShader();
    void useParticleShader();
    void useBlurShader();
    void useCombineShader();
    void useExtractBrightShader();
    ShaderProgram* getBlurShader() { return blurShader; }
    ShaderProgram* getBloomExtractShader() { return bloomExtractShader; }
    ShaderProgram* getCombineShader() { return combineShader; }
    ShaderProgram* getVolumetricShader() { return volumetricShader; }
    ShaderProgram* getSunShader() { return sunShader; }
    ShaderProgram* getWaterShader() { return waterShader; }
    ShaderProgram* getBloodMistShader() { return bloodMistShader; }
    ShaderProgram* getMuzzleFlashShader() { return muzzleFlashShader; }
    ShaderProgram* getRainShader() { return rainShader; }
    ShaderProgram* getSnowShader() { return snowShader; }
    ShaderProgram* getRainSplashShader() { return rainSplashShader; }
    ShaderProgram* getShadowDepthShader() { return shadowDepthShader; }
    ShaderProgram* getInstancedShadowDepthShader() { return instancedShadowDepthShader; }
    ShaderProgram* getLeafDepthShader() { return leafDepthShader; }
    ShaderProgram* getImposterShadowDepthShader() { return imposterShadowDepthShader; }
    ShaderProgram* getInstancedModelShader() { return instancedModelShader; }
    ShaderProgram* getImposterModelShader() { return imposterModelShader; }
    ShaderProgram* getIrradianceShader() { return irradianceShader; }
    ShaderProgram* getPrefilterShader() { return prefilterShader; }
    ShaderProgram* getBrdfLUTShader() { return brdfLUTShader; }
    ComputeShader* getNormalMapShader() { return normalMapShader; }
    ComputeShader* getGrassBladesShader() { return grassBladesShader; }
    void init();
    void render(double deltaTime);
    void setAspectValues(float frameBufferWidth, float frameBufferHeight);
    void setOrthographicProjection();
    void setPerspectiveProjection();
    void setDummyInverseTranspose();
    void updateProjectionMatrices(int screenWidth, int screenHeight);
    void updatePerspectiveMatrix();
    glm::mat4 getShaderViewMatrix();
    GLuint getModelShaderID();
    GLuint getAnimatedModelShaderID();
    GLuint getLightShaderID();
    GLuint getTerrainShaderID();
    GLuint getSkyShaderID();
    GLuint getParticleShaderID();
    GLuint getSunShaderID();
    GLuint getInstancedModelShaderID();
    GLuint getImposterModelShaderID();
    ShaderProgram* getShaderProgramFromID(GLuint id);
    GLuint getShaderIdFromShaderType(ShaderType shaderType);
    ShaderProgram* getShaderProgramFromType(ShaderType shaderType);

    ShaderProgram* modelShader;
    ShaderProgram* animatedModelShader;
    ShaderProgram* lightShader;
    ShaderProgram* terrainShader;
    ShaderProgram* grassShader;
    ShaderProgram* skyShader;
    ShaderProgram* particleShader;
    ShaderProgram* blurShader;
    ShaderProgram* bloomExtractShader;
    ShaderProgram* combineShader;
    ShaderProgram* volumetricShader;
    ShaderProgram* sunShader;
    ShaderProgram* waterShader;
    ShaderProgram* bloodMistShader;
    ShaderProgram* muzzleFlashShader;
    ShaderProgram* rainShader;
    ShaderProgram* rainSplashShader;
    ShaderProgram* snowShader;
    ShaderProgram* shadowDepthShader;
    ShaderProgram* instancedShadowDepthShader;
    ShaderProgram* leafDepthShader;
    ShaderProgram* imposterShadowDepthShader;
    ShaderProgram* instancedModelShader;
    ShaderProgram* imposterModelShader;
    ShaderProgram* irradianceShader;
    ShaderProgram* prefilterShader;
    ShaderProgram* brdfLUTShader;
    ComputeShader* normalMapShader;
    ComputeShader* grassBladesShader;
    glm::mat4 orthographicMatrix;
};