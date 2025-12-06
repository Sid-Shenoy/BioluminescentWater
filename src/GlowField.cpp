#include "GlowField.h"
#include "Utils.h"
#include <cassert>

// Helper for a single channel R16F FBO
namespace {

static ofFbo::Settings r16f1(int w, int h) {
    ofFbo::Settings s;
    s.width = w;
    s.height = h;
    s.numColorbuffers = 1;
    s.useDepth = false;
    s.useStencil = false;
    s.textureTarget = GL_TEXTURE_2D;
    s.internalformat = GL_R16F;
    s.wrapModeHorizontal = GL_CLAMP_TO_EDGE;
    s.wrapModeVertical = GL_CLAMP_TO_EDGE;
    s.minFilter = GL_LINEAR;
    s.maxFilter = GL_LINEAR;
    return s;
}

} // end anonymous namespace

// Setup glow buffers and shader
void GlowField::setup(int w, int h, const GlowParams & params) {

    // Store parameters and internal size
    p_ = params;
    size_ = { w, h };

    // Allocate emission ping pong FBOs
    {
        ofFbo::Settings s = r16f1(w, h);
        glow_.allocate(s);
        glow_.clear(ofFloatColor(0, 0, 0, 0));
    }

    // Allocate previous height buffer and mark as not ready yet
    {
        ofFbo::Settings s = r16f1(w, h);
        hPrev_.allocate(s);
        hPrev_.begin();
        ofClear(0, 0, 0, 0);
        hPrev_.end();
        hPrevValid_ = false;
    }

    // Load glow update shader from disk
    reloadShaders();
}

// Resize internal FBOs when the resolution changes
void GlowField::resize(int w, int h) {
    if (size_.x == w && size_.y == h) return;
    if (w <= 0 || h <= 0) return;

    // Keep current emission in a temporary FBO
    ofFbo preserved;
    {
        preserved.allocate(r16f1(w, h));
        preserved.begin();
        ofClear(0, 0, 0, 0);
        // Copy previous glow data into the new size if available
        if (glow_.isAllocated()) {
            glow_.read.getTexture().draw(0, 0, w, h);
        }
        preserved.end();
    }

    // Reallocate ping pong buffers and copy preserved emission to both sides
    {
        ofFbo::Settings s = r16f1(w, h);
        glow_.allocate(s);
        gfx::blit(preserved.getTexture(), glow_.read);
        gfx::blit(preserved.getTexture(), glow_.write);
    }

    // Reallocate previous height buffer and clear its state
    {
        hPrev_.allocate(r16f1(w, h));
        hPrev_.begin();
        ofClear(0, 0, 0, 0);
        hPrev_.end();
        hPrevValid_ = false;
    }

    // Update stored size after resize
    size_ = { w, h };
}

// Release FBOs and shader resources
void GlowField::release() {
    glow_.read.clear();
    glow_.write.clear();
    hPrev_.clear();
    if (shGlow_.isLoaded()) shGlow_.unload();
    size_ = { 0, 0 };
    hPrevValid_ = false;
}

// Clear emission and drop previous height data
void GlowField::clear() {
    if (glow_.isAllocated()) {
        glow_.clear(ofFloatColor(0, 0, 0, 0));
    }
    if (hPrev_.isAllocated()) {
        hPrev_.begin();
        ofClear(0, 0, 0, 0);
        hPrev_.end();
    }
    hPrevValid_ = false;
}

// Load or reload the glow update shader
void GlowField::reloadShaders() {

    // Bind fragment output for glow value to location zero
    shGlow_ = gfx::loadShader(
        kGlowShaderPath,
        /*defines*/ {},
        /*fragOutBindings*/ { { "outGlow", 0 } });

    // Log which uniforms are present to help with debugging
    if (shGlow_.isLoaded()) {
        gfx::logUniformsExist(shGlow_, "GlowField::shGlow_", { "uHeight", "uVelocity", "uPrevGlow", "uPrevH", "uMetric", "uMetricWeights", "uMetricScale", "uThreshold", "uHalfLife", "uDt", "uSpreadStrength", "uSpreadRadiusTexels", "uClampMax", "uHasPrevH", "uHasVelocity" });
    }
}

// Update glow texture using current height and optional velocity
void GlowField::update(const ofTexture & height, const ofTexture * velocity, float dt) {

    // Make sure buffers exist before running the shader
    if (!isAllocated()) return;

    // Height texture must match internal resolution
    if ((int)height.getWidth() != size_.x || (int)height.getHeight() != size_.y) return;

    // Abort if the glow shader failed to load
    if (!shGlow_.isLoaded()) return;

    // When glow is disabled we keep emission empty and update previous height
    if (!p_.enabled) {
        glow_.clear(ofFloatColor(0, 0, 0, 0));
        setPrevHeight(height);
        return;
    }

    // Clamp frame time to avoid huge jumps after stalls
    const float dtUsed = ofClamp(dt, 0.0f, p_.dtClamp);

    // Decide which textures the shader needs based on metric
    const bool usesVel = needsVelocity();
    const bool usesPrev = (p_.metric == GlowActivationMetric::HeightTimeDerivative)
        || (p_.metric == GlowActivationMetric::Combined && p_.metricWeights.x > 0.0f);

    // Run fullscreen pass to write new glow values
    gfx::drawFullscreen(glow_.write, [&]() {
        const GLenum b0 = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &b0);
        ofClear(0, 0, 0, 0);

        // Bind shader and main textures
        shGlow_.begin();
        shGlow_.setUniformTexture("uHeight", height, 0);
        if (usesVel && velocity) shGlow_.setUniformTexture("uVelocity", *velocity, 1);
        shGlow_.setUniformTexture("uPrevGlow", glow_.read.getTexture(), 2);
        if (usesPrev && hPrevValid_) shGlow_.setUniformTexture("uPrevH", hPrev_.getTexture(), 3);

        // Push all glow parameters and frame dt
        shGlow_.setUniform1i("uMetric", static_cast<int>(p_.metric));
        shGlow_.setUniform3f("uMetricWeights", p_.metricWeights);
        shGlow_.setUniform3f("uMetricScale", p_.metricScale);
        shGlow_.setUniform1f("uThreshold", p_.threshold);
        shGlow_.setUniform1f("uHalfLife", p_.halfLife);
        shGlow_.setUniform1f("uDt", dtUsed);
        shGlow_.setUniform1f("uSpreadStrength", p_.spreadStrength);
        shGlow_.setUniform1f("uSpreadRadiusTexels", p_.spreadRadiusTexels);
        shGlow_.setUniform1f("uClampMax", p_.clampMax);
        shGlow_.setUniform1i("uHasPrevH", (usesPrev && hPrevValid_) ? 1 : 0);
        shGlow_.setUniform1i("uHasVelocity", (usesVel && velocity) ? 1 : 0);

        // Draw quad over the whole FBO
        ofDrawRectangle(0, 0, glow_.write.getWidth(), glow_.write.getHeight());
        shGlow_.end();
    });

    // Swap ping pong buffers so new data becomes the current glow
    glow_.swap();

    // Keep previous height in sync when the metric needs it
    if (usesPrev) {
        gfx::blit(height, hPrev_);
        hPrevValid_ = true;
    }
}

// Get the current glow emission texture
const ofTexture & GlowField::emissionTex() const {
    return glow_.read.getTexture();
}

// Get the current glow emission FBO
const ofFbo & GlowField::emissionFbo() const {
    return glow_.read;
}

// Seed previous height texture from an external height field
void GlowField::setPrevHeight(const ofTexture & height) {

    // Height texture must match internal size
    assert((int)height.getWidth() == size_.x && (int)height.getHeight() == size_.y);
    gfx::blit(height, hPrev_);
    hPrevValid_ = true;
}

// Access previous height FBO texture (useful for debugging)
const ofTexture & GlowField::prevHeightTex() const {
    return hPrev_.getTexture();
}
