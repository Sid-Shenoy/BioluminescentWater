#pragma once
#include "ofMain.h"

// Post processing for HDR water, bloom and tonemapping
// Uses simple params to control shading and glow

// Parameters for water shading, bloom and tonemap
struct PostParams {

    // Base water color in linear RGB
    glm::vec3 baseWaterColor = { 0.02f, 0.06f, 0.09f };

    // View space light direction (normalized internally, camera looks down negative Z)
    glm::vec3 lightDirection = glm::vec3(0.3f, 0.7f, 0.6f);

    // Specular intensity scale
    float specular = 0.25f;

    // Blinn Phong shininess exponent
    float shininess = 48.0f;

    // Strength of environment reflections
    float reflectionStrength = 0.0f;

    // Tint color for emissive glow
    glm::vec3 glowColor = glm::vec3(0.0f, 0.80f, 1.0f);

    // Bloom settings ---------------------------------------------------------

    // Toggle bloom pipeline on or off
    bool enableBloom = true;

    // Bloom threshold in HDR units
    float bloomThreshold = 0.9f;

    // Gaussian blur sigma in texels for blur pass
    float bloomSigma = 3.0f;

    // Number of blur iterations
    int bloomIters = 5;

    // Downscale factor for bloom buffers
    int bloomDownscale = 2;

    // Tonemap settings -------------------------------------------------------

    // Exposure applied before tonemap curve
    float exposure = 1.3f;

    // White point for filmic tonemap
    float whitePoint = 2.5f;
};

// PostFX builds HDR, runs bloom and draws to screen
class PostFX {
public:
    // Default ctor and dtor, no special work
    PostFX() = default;
    ~PostFX() = default;

    // Allocate FBOs and compile shaders for a given view size
    void setup(glm::ivec2 viewSize, const PostParams & params = PostParams {});

    // Resize internal FBOs when the view size changes
    void resize(glm::ivec2 newViewSize);

    // Free GPU resources and clear state
    void release();

    // Clear HDR and bloom buffers and reset flags
    void reset();

    // Replace parameter set and normalize light direction
    void setParams(const PostParams & p);

    // Get current parameters
    const PostParams & params() const { return p_; }

    // Bind an optional environment map for reflections
    void setEnvMap(const ofTexture * env) { envMap_ = env; }

    // Get current environment map pointer
    const ofTexture * envMap() const { return envMap_; }

    // Build HDR color from height, normals and glow textures
    void buildHDR(const ofTexture & height,
        const ofTexture & normals,
        const ofTexture & glow);

    // Run bloom pass using the current HDR buffer
    void computeBloom();

    // Tonemap HDR to screen and mix in bloom if enabled
    void drawToScreen();

    // Check if HDR buffer was built
    bool hasHDR() const { return hasHDR_; }

    // Check if bloom buffer is available
    bool hasBloom() const { return hasBloom_; }

    // Access HDR color texture
    const ofTexture & hdrTexture() const { return hdr_.getTexture(); }

    // Access final bloom texture, or nullptr if missing
    const ofTexture * bloomTexture() const {
        return hasBloom_ && bloomFinal_ ? &bloomFinal_->getTexture() : nullptr;
    }

    // Recompile composite and blur shaders from disk
    void reloadShaders();

    // Disable copy to avoid shallow GPU copies
    PostFX(const PostFX &) = delete;
    PostFX & operator=(const PostFX &) = delete;

private:
    // Current post processing parameters
    PostParams p_ {};

    // View size in pixels, (0,0) means not allocated
    glm::ivec2 viewSize_ { 0, 0 };

    // HDR scene color buffer (RGBA16F)
    ofFbo hdr_;

    // Bloom ping buffer (downsized relative to view)
    ofFbo bloomA_;

    // Bloom pong buffer for separable blur
    ofFbo bloomB_;

    // Composite shader for HDR build and tonemap
    ofShader shComposite_;

    // Separable Gaussian blur shader
    ofShader shBlur_;

    // True after buildHDR until reset or resize
    bool hasHDR_ = false;

    // True after computeBloom when bloom is enabled
    bool hasBloom_ = false;

    // Points to the FBO with the latest bloom result
    ofFbo * bloomFinal_ = nullptr;

    // Fragment shader path for composite pass
    static constexpr const char * kCompositeShaderPath = "shaders/post_composite.frag";

    // Fragment shader path for blur pass
    static constexpr const char * kBlurShaderPath = "shaders/blur.frag";

    // Optional environment map used by reflections
    const ofTexture * envMap_ = nullptr;
};
