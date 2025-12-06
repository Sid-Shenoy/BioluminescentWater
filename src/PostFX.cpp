// PostFX implementation
#include "PostFX.h"
#include "Utils.h"
#include "ofMain.h"
#include <algorithm>

// Create FBO settings for an RGBA16F render target
static ofFbo::Settings rgba16fFboSettings(int w, int h) {
    ofFbo::Settings s;
    s.width = std::max(1, w);
    s.height = std::max(1, h);
    s.internalformat = GL_RGBA16F; // HDR color
    s.textureTarget = GL_TEXTURE_2D;
    s.useDepth = false;
    s.useStencil = false;
    s.depthStencilAsTexture = false;
    s.numSamples = 0;
    s.minFilter = GL_LINEAR;
    s.maxFilter = GL_LINEAR;
    s.wrapModeHorizontal = GL_CLAMP_TO_EDGE;
    s.wrapModeVertical = GL_CLAMP_TO_EDGE;
    return s;
}

// Get bloom buffer size based on view size and downscale factor
static inline glm::ivec2 bloomSizeFrom(const glm::ivec2 & viewSize, int downscale) {
    const int ds = std::max(1, downscale);
    return { std::max(1, viewSize.x / ds), std::max(1, viewSize.y / ds) };
}

// Setup post processing with given view size and parameters
void PostFX::setup(glm::ivec2 viewSize, const PostParams & params) {

    // Store parameters and normalize light direction
    p_ = params;
    if (glm::length(p_.lightDirection) > 0.0f) {
        p_.lightDirection = glm::normalize(p_.lightDirection);
    } else {
        p_.lightDirection = glm::vec3(0, 0, 1);
    }

    // Remember current view size
    viewSize_ = viewSize;

    // Allocate HDR FBO used to hold the scene
    {
        auto s = rgba16fFboSettings(viewSize_.x, viewSize_.y);
        hdr_.allocate(s);
        hdr_.begin();
        ofClear(0, 0, 0, 0);
        hdr_.end();
    }

    // Allocate bloom ping pong buffers at reduced resolution
    {
        const glm::ivec2 bsz = bloomSizeFrom(viewSize_, p_.bloomDownscale);
        auto sb = rgba16fFboSettings(bsz.x, bsz.y);
        bloomA_.allocate(sb);
        bloomB_.allocate(sb);
        bloomA_.begin();
        ofClear(0, 0, 0, 0);
        bloomA_.end();
        bloomB_.begin();
        ofClear(0, 0, 0, 0);
        bloomB_.end();
    }

    // Load composite and blur shaders
    reloadShaders();
    // Clear internal flags and textures
    reset();
}

// Resize internal FBOs when the view size changes
void PostFX::resize(glm::ivec2 newViewSize) {
    viewSize_ = newViewSize;

    // Resize HDR buffer to match new view size
    {
        auto s = rgba16fFboSettings(viewSize_.x, viewSize_.y);
        hdr_.allocate(s);
        hdr_.begin();
        ofClear(0, 0, 0, 0);
        hdr_.end();
    }

    // Resize bloom buffers using updated view size
    {
        const glm::ivec2 bsz = bloomSizeFrom(viewSize_, p_.bloomDownscale);
        auto sb = rgba16fFboSettings(bsz.x, bsz.y);
        bloomA_.allocate(sb);
        bloomB_.allocate(sb);
        bloomA_.begin();
        ofClear(0, 0, 0, 0);
        bloomA_.end();
        bloomB_.begin();
        ofClear(0, 0, 0, 0);
        bloomB_.end();
    }

    // Reset state since contents were cleared
    reset();
}

// Release GPU resources and reset state
void PostFX::release() {
    hasHDR_ = false;
    hasBloom_ = false;
    bloomFinal_ = nullptr;
    envMap_ = nullptr;

    if (shComposite_.isLoaded()) shComposite_.unload();
    if (shBlur_.isLoaded()) shBlur_.unload();

    hdr_.clear();
    bloomA_.clear();
    bloomB_.clear();

    viewSize_ = { 0, 0 };
}

// Clear HDR and bloom buffers and reset flags
void PostFX::reset() {
    hasHDR_ = false;
    hasBloom_ = false;
    bloomFinal_ = nullptr;

    // Clear HDR buffer if it exists
    if (hdr_.isAllocated()) {
        hdr_.begin();
        ofClear(0, 0, 0, 0);
        hdr_.end();
    }
    // Clear bloom buffers if they exist
    if (bloomA_.isAllocated()) {
        bloomA_.begin();
        ofClear(0, 0, 0, 0);
        bloomA_.end();
    }
    if (bloomB_.isAllocated()) {
        bloomB_.begin();
        ofClear(0, 0, 0, 0);
        bloomB_.end();
    }
}

// Update parameters used by post processing
void PostFX::setParams(const PostParams & p) {
    p_ = p;
    // Normalize light direction again in case it changed
    if (glm::length(p_.lightDirection) > 0.0f) {
        p_.lightDirection = glm::normalize(p_.lightDirection);
    } else {
        p_.lightDirection = glm::vec3(0, 0, 1);
    }
}

// Build HDR color buffer using height, normals and glow textures
void PostFX::buildHDR(const ofTexture & height, const ofTexture & normals, const ofTexture & glow) {

    // Make sure HDR FBO is ready
    if (!hdr_.isAllocated()) return;

    // Abort if composite shader failed to load
    if (!shComposite_.isLoaded()) return;

    // Render shading pass into HDR buffer
    gfx::drawFullscreen(hdr_, [&]() {
        const GLenum b0 = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &b0);
        ofClear(0, 0, 0, 0);

        // Begin composite shader for HDR build
        shComposite_.begin();
        shComposite_.setUniformTexture("uHeight", height, 0);
        shComposite_.setUniformTexture("uNormal", normals, 1);
        shComposite_.setUniformTexture("uGlow", glow, 2);

        // Bind environment map if it is active
        if (envMap_ && p_.reflectionStrength > 0.0f) {
            shComposite_.setUniformTexture("uEnv", *envMap_, 3);
            shComposite_.setUniform1i("uHasEnv", 1);
        } else {
            shComposite_.setUniform1i("uHasEnv", 0);
        }

        // Pass lighting and color parameters to shader
        shComposite_.setUniform3f("baseWaterColor", p_.baseWaterColor);
        shComposite_.setUniform3f("lightDirection", p_.lightDirection);
        shComposite_.setUniform1f("specular", p_.specular);
        shComposite_.setUniform1f("shininess", p_.shininess);
        shComposite_.setUniform1f("reflectionStrength", p_.reflectionStrength);
        shComposite_.setUniform3f("glowColor", p_.glowColor);

        // Tell shader we are in HDR build mode
        shComposite_.setUniform1i("uTonemap", 0);
        shComposite_.setUniform1i("uBrightPass", 0);
        shComposite_.setUniform2f("uInvOutputSize",
            1.0f / std::max(1.f, (float)hdr_.getWidth()),
            1.0f / std::max(1.f, (float)hdr_.getHeight()));

        // Draw full screen quad into HDR FBO
        ofDrawRectangle(0, 0, hdr_.getWidth(), hdr_.getHeight());
        shComposite_.end();
    });

    // Mark HDR buffer as valid
    hasHDR_ = true;
}

// Run bloom pipeline using the current HDR buffer
void PostFX::computeBloom() {
    hasBloom_ = false;
    bloomFinal_ = nullptr;

    // Early out if bloom is disabled
    if (!p_.enableBloom) {
        return;
    }

    // Cannot run bloom if HDR was not built
    if (!hasHDR_) {
        return;
    }

    // Check that bloom buffers exist
    if (!bloomA_.isAllocated() || !bloomB_.isAllocated()) {
        return;
    }

    // Downsample HDR and apply bright pass into bloomA
    gfx::drawFullscreen(bloomA_, [&]() {
        const GLenum b0 = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &b0);
        ofClear(0, 0, 0, 0);
        shComposite_.begin();
        shComposite_.setUniformTexture("uHDR", hdr_.getTexture(), 0);
        shComposite_.setUniform1i("uTonemap", 0);
        shComposite_.setUniform1i("uBrightPass", 1);
        shComposite_.setUniform1f("bloomThreshold", p_.bloomThreshold);
        shComposite_.setUniform2f("uInvOutputSize",
            1.0f / std::max(1.f, (float)bloomA_.getWidth()),
            1.0f / std::max(1.f, (float)bloomA_.getHeight()));
        ofDrawRectangle(0, 0, bloomA_.getWidth(), bloomA_.getHeight());
        shComposite_.end();
    });

    // Apply separable Gaussian blur passes
    for (int i = 0; i < std::max(0, p_.bloomIters); ++i) {
        // Horizontal blur into bloomB
        gfx::drawFullscreen(bloomB_, [&]() {
            const GLenum b0 = GL_COLOR_ATTACHMENT0;
            glDrawBuffers(1, &b0);
            ofClear(0, 0, 0, 0);
            shBlur_.begin();
            shBlur_.setUniformTexture("uSrc", bloomA_.getTexture(), 0);
            shBlur_.setUniform1f("uSigma", p_.bloomSigma);
            shBlur_.setUniform2f("uDirection", 1.0f, 0.0f);
            ofDrawRectangle(0, 0, bloomB_.getWidth(), bloomB_.getHeight());
            shBlur_.end();
        });

        // Vertical blur back into bloomA
        gfx::drawFullscreen(bloomA_, [&]() {
            const GLenum b0 = GL_COLOR_ATTACHMENT0;
            glDrawBuffers(1, &b0);
            ofClear(0, 0, 0, 0);
            shBlur_.begin();
            shBlur_.setUniformTexture("uSrc", bloomB_.getTexture(), 0);
            shBlur_.setUniform1f("uSigma", p_.bloomSigma);
            shBlur_.setUniform2f("uDirection", 0.0f, 1.0f);
            ofDrawRectangle(0, 0, bloomA_.getWidth(), bloomA_.getHeight());
            shBlur_.end();
        });
    }

    // Store which FBO holds the blurred bloom result
    bloomFinal_ = &bloomA_;
    hasBloom_ = true;
}

// Tonemap HDR buffer and draw final image to the main window
void PostFX::drawToScreen() {

    // Make sure HDR was built first
    if (!hasHDR_) return;

    // Abort if composite shader is missing
    if (!shComposite_.isLoaded()) return;

    // Use composite shader in tonemap mode
    shComposite_.begin();

    // Bind HDR texture and optional bloom texture
    shComposite_.setUniformTexture("uHDR", hdr_.getTexture(), 0);
    if (p_.enableBloom && hasBloom_ && bloomFinal_) {
        shComposite_.setUniformTexture("uBloom", bloomFinal_->getTexture(), 1);
        shComposite_.setUniform1i("enableBloom", 1);
    } else {
        shComposite_.setUniform1i("enableBloom", 0);
    }

    // Pass exposure and white point for filmic curve
    shComposite_.setUniform1f("exposure", p_.exposure);
    shComposite_.setUniform1f("whitePoint", p_.whitePoint);

    // Select tonemap mode in shader
    shComposite_.setUniform1i("uTonemap", 1);
    shComposite_.setUniform1i("uBrightPass", 0);

    // Draw a fullscreen quad at view size
    ofDrawRectangle(0, 0, static_cast<float>(viewSize_.x), static_cast<float>(viewSize_.y));

    shComposite_.end();
}

// Reload shaders used for post processing
void PostFX::reloadShaders() {

    // Load composite shader and bind fragment output
    shComposite_ = gfx::loadShader(kCompositeShaderPath, {}, { { "outColor", 0 } });
    if (shComposite_.isLoaded()) {
        gfx::logUniformsExist(shComposite_, "PostFX::shComposite_", { "uTonemap", "uBrightPass", "uNormal", "uGlow", "uEnv", "uHasEnv", "baseWaterColor", "lightDirection", "specular", "shininess", "reflectionStrength", "glowColor", "uHDR", "bloomThreshold", "uBloom", "enableBloom", "exposure", "whitePoint" });
    }

    // Load blur shader for bloom
    shBlur_ = gfx::loadShader(kBlurShaderPath, {}, { { "outBlur", 0 } });
    if (shBlur_.isLoaded()) {
        gfx::logUniformsExist(shBlur_, "PostFX::shBlur_", { "uSrc", "uSigma", "uDirection" });
    }
}
