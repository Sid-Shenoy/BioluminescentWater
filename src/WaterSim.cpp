#include "WaterSim.h"
#include "Utils.h"
#include <algorithm>
#include <cfloat>
#include <limits>

// Short alias for attachment enum
using Attach = WaterAttachment;

// Local helpers for FBO and textures
namespace {

inline void setSampler(ofShader & sh, const std::string & name, const ofTexture & tex, int unit) {
    // Bind texture to a named sampler uniform
    sh.setUniformTexture(name, tex, unit);
}

inline void setVelocityMipmapFilter(ofTexture & tex, bool enableMips) {
    if (!tex.isAllocated()) return;
    // Choose mipmap mode based on flag
    if (enableMips) {
        tex.generateMipmap();
        tex.setTextureMinMagFilter(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    } else {
        tex.setTextureMinMagFilter(GL_LINEAR, GL_LINEAR);
    }
    // Clamp at borders for stability
    tex.setTextureWrap(GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
}

inline void configureVelocityFiltersForFbo(ofFbo & fbo, bool enableMips) {
    // Access velocity texture from MRT FBO
    ofTexture & v = const_cast<ofTexture &>(fbo.getTexture(static_cast<int>(Attach::Velocity)));
    setVelocityMipmapFilter(v, enableMips);
}

inline void configureHeightFiltersForFbo(ofFbo & fbo) {
    // Access height texture from MRT FBO
    ofTexture & h = const_cast<ofTexture &>(fbo.getTexture(static_cast<int>(Attach::Height)));
    if (!h.isAllocated()) return;
    // Simple linear sampling and clamp
    h.setTextureMinMagFilter(GL_LINEAR, GL_LINEAR);
    h.setTextureWrap(GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
}

inline void updateVelocityMipsIfEnabled(const PingPongFbo & state, bool enableMips) {
    // Regenerate mipmap chain when enabled
    if (!enableMips) return;
    ofTexture & v = const_cast<ofTexture &>(state.read.getTexture(static_cast<int>(Attach::Velocity)));
    v.generateMipmap();
}

inline ofFbo::Settings makeStateSettings(glm::ivec2 size) {
    // Settings for velocity and height MRT FBO
    ofFbo::Settings s;
    s.width = size.x;
    s.height = size.y;
    s.textureTarget = GL_TEXTURE_2D;
    s.useDepth = false;
    s.useStencil = false;
    s.numSamples = 0;
    s.numColorbuffers = 2;
    s.colorFormats = { GL_RG16F, GL_R16F }; // Velocity then height
    return s;
}

inline ofFbo::Settings makeNormalsSettings(glm::ivec2 size) {
    // Settings for normal map FBO
    ofFbo::Settings s;
    s.width = size.x;
    s.height = size.y;
    s.textureTarget = GL_TEXTURE_2D;
    s.useDepth = false;
    s.useStencil = false;
    s.numSamples = 0;
    s.numColorbuffers = 1;
    s.internalformat = GL_RGB16F;
    return s;
}

} // end anonymous namespace

// Setup water simulation at given resolution
void WaterSim::setup(glm::ivec2 simSize) {
    // Store resolution and initial mip usage flag
    size_ = simSize;
    velocityHasMips_ = p_.useVelocityMipsForCFL;

    // Allocate ping pong state FBOs
    state_.allocate(makeStateSettings(size_));
    configureVelocityFiltersForFbo(state_.read, velocityHasMips_);
    configureVelocityFiltersForFbo(state_.write, velocityHasMips_);
    configureHeightFiltersForFbo(state_.read);
    configureHeightFiltersForFbo(state_.write);
    state_.clear(ofFloatColor(0, 0, 0, 0));

    // Allocate normal buffer
    n_.allocate(makeNormalsSettings(size_));
    n_.begin();
    ofClear(0, 0, 0, 0);
    n_.end();

    // Load shaders for update, impulse and normals
    reloadShaders();
    lastDt_ = 0.0f;
}

// Resize simulation buffers and clear state
void WaterSim::resize(glm::ivec2 newSimSize) {
    if (newSimSize.x <= 0 || newSimSize.y <= 0) {
        // Handle invalid or zero size by freeing buffers
        size_ = { 0, 0 };
        state_.read.clear();
        state_.write.clear();
        n_.clear();
        lastDt_ = 0.0f;
        return;
    }

    // Update resolution and velocity mip flag
    size_ = newSimSize;
    velocityHasMips_ = p_.useVelocityMipsForCFL;

    // Reallocate state FBOs and apply filters
    state_.allocate(makeStateSettings(size_));
    configureVelocityFiltersForFbo(state_.read, velocityHasMips_);
    configureVelocityFiltersForFbo(state_.write, velocityHasMips_);
    configureHeightFiltersForFbo(state_.read);
    configureHeightFiltersForFbo(state_.write);
    state_.clear(ofFloatColor(0, 0, 0, 0));

    // Reallocate normals FBO
    n_.allocate(makeNormalsSettings(size_));
    n_.begin();
    ofClear(0, 0, 0, 0);
    n_.end();

    lastDt_ = 0.0f;
}

// Clear height, velocity and normals to zero
void WaterSim::reset() {
    if (!isAllocated()) return;
    // Clear simulation state
    state_.clear(ofFloatColor(0, 0, 0, 0));
    // Clear normals
    n_.begin();
    ofClear(0, 0, 0, 0);
    n_.end();
    lastDt_ = 0.0f;
}

// Step the water simulation forward by dt seconds
void WaterSim::step(float dt) {

    // Require allocated buffers to run
    if (!isAllocated()) {
        lastDt_ = 0.0f;
        return;
    }

    // Require update shader to be loaded
    if (!shUpdate_.isLoaded()) {
        lastDt_ = 0.0f;
        return;
    }

    // Clamp and sanitize parameters for the solver
    const float waveSpeed = std::max(0.0f, p_.waveSpeed);
    const float viscosity = std::max(0.0f, p_.viscosity);
    const float globalDamping = ofClamp(p_.globalDamping, FLT_EPSILON, 1.0f);
    const float edgeDamping = ofClamp(p_.edgeDamping, FLT_EPSILON, 1.0f);
    const int edgeWidth = std::max(0, p_.edgeWidth);
    const float cflSafety = ofClamp(p_.cflSafety, FLT_EPSILON, 1.0f);
    const float maxSubstepDt = std::max(0.0f, p_.maxSubstepDt);
    const int maxSubsteps = std::max(1, p_.maxSubsteps);
    const float cellSize = std::max(std::numeric_limits<float>::epsilon(), p_.cellSize);

    // Track remaining time and total time used
    float dtRemain = std::max(0.0f, dt);
    float dtAccum = 0.0f;
    int substeps = 0;

    // Precompute a CFL step based on wave speed and grid spacing
    float dtCflLimit = maxSubstepDt;
    if (waveSpeed > std::numeric_limits<float>::epsilon()) {
        dtCflLimit = cflSafety * cellSize / waveSpeed;
        dtCflLimit = ofClamp(dtCflLimit, 0.0f, maxSubstepDt);
    }

    // Split dt into smaller substeps if needed
    while (dtRemain > 0.0f && substeps < maxSubsteps) {
        const float dtTry = std::min(dtRemain, maxSubstepDt);

        // Apply CFL restriction on this substep
        const float dtUsed = std::min(dtTry, dtCflLimit);

        // Skip if remaining time is too small
        if (dtUsed <= 0.0f) break;

        // Run update shader into write FBO
        gfx::drawFullscreen(state_.write, [&]() {
            static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
            glDrawBuffers(2, bufs);
            ofClear(0, 0, 0, 0);

            shUpdate_.begin();
            shUpdate_.setUniformTexture("uPrevVelocity", state_.read.getTexture(static_cast<int>(Attach::Velocity)), 0);
            shUpdate_.setUniformTexture("uPrevHeight", state_.read.getTexture(static_cast<int>(Attach::Height)), 1);

            // Time and physics parameters
            shUpdate_.setUniform1f("uDt", dtUsed);
            shUpdate_.setUniform1f("uWaveSpeed", waveSpeed);
            shUpdate_.setUniform1f("uViscosity", viscosity);
            shUpdate_.setUniform1f("uGlobalDamping", globalDamping);
            shUpdate_.setUniform1f("uEdgeDamping", edgeDamping);
            shUpdate_.setUniform1i("uEdgeWidth", edgeWidth);
            shUpdate_.setUniform1f("uCflSafety", cflSafety);
            shUpdate_.setUniform1f("uCellSize", cellSize);
            shUpdate_.setUniform2f("uInvTexSize",
                1.0f / std::max(1.f, static_cast<float>(size_.x)),
                1.0f / std::max(1.f, static_cast<float>(size_.y)));

            // Draw quad to update all pixels
            ofDrawRectangle(0, 0, state_.write.getWidth(), state_.write.getHeight());
            shUpdate_.end();
        });

        // Swap state so new data becomes the read side
        state_.swap();
        updateVelocityMipsIfEnabled(state_, velocityHasMips_);

        // Reduce remaining time and count substep
        dtRemain -= dtUsed;
        dtAccum += dtUsed;
        ++substeps;

        // Exit loop if no remaining time
        if (dtRemain <= 0.0f) break;
    }

    // Store total dt used and update normals
    lastDt_ = dtAccum;
    computeNormals_();
}

// Add a radial height impulse and optional velocity kick
void WaterSim::addImpulse(glm::vec2 pos01, float radius01, float strength, bool affectVelocity) {

    // Require buffers and impulse shader to be ready
    if (!isAllocated() || !shImpulse_.isLoaded()) return;

    // Clamp position and radius to valid ranges
    glm::vec2 p01 = glm::clamp(pos01, glm::vec2(0.0f), glm::vec2(1.0f));
    float r01 = std::max(0.0f, radius01);

    // Draw impulse pass into write FBO
    gfx::drawFullscreen(state_.write, [&]() {
        static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        glDrawBuffers(2, bufs);
        ofClear(0, 0, 0, 0);

        shImpulse_.begin();
        shImpulse_.setUniformTexture("uPrevVelocity", state_.read.getTexture(static_cast<int>(Attach::Velocity)), 0);
        shImpulse_.setUniformTexture("uPrevHeight", state_.read.getTexture(static_cast<int>(Attach::Height)), 1);
        shImpulse_.setUniform2f("uPos01", p01.x, p01.y);
        shImpulse_.setUniform1f("uRadius01", r01);
        shImpulse_.setUniform1f("uStrength", strength);
        shImpulse_.setUniform1i("uAffectVelocity", affectVelocity ? 1 : 0);
        shImpulse_.setUniform2f("uInvTexSize",
            1.0f / std::max(1.f, static_cast<float>(size_.x)),
            1.0f / std::max(1.f, static_cast<float>(size_.y)));
        shImpulse_.setUniform1f("uCellSize", std::max(std::numeric_limits<float>::epsilon(), p_.cellSize));

        // Draw quad to apply impulse across grid
        ofDrawRectangle(0, 0, state_.write.getWidth(), state_.write.getHeight());
        shImpulse_.end();
    });

    // Swap state and update mipmaps for velocity
    state_.swap();
    updateVelocityMipsIfEnabled(state_, velocityHasMips_);
}

// Reload all shaders used by the water simulation
void WaterSim::reloadShaders() {

    // Load update shader for main simulation step
    shUpdate_ = gfx::loadShader(
        kUpdateShaderPath,
        /*defines*/ {},
        /*fragOutBindings*/ { { "outVelocity", 0 }, { "outHeight", 1 } });
    if (shUpdate_.isLoaded()) {
        gfx::logUniformsExist(shUpdate_, "WaterSim::shUpdate_", { "uPrevVelocity", "uPrevHeight", "uDt", "uWaveSpeed", "uViscosity", "uGlobalDamping", "uCellSize", "uEdgeDamping", "uEdgeWidth", "uInvTexSize" });
    }

    // Load impulse shader for mouse interaction
    shImpulse_ = gfx::loadShader(
        kImpulseShaderPath,
        /*defines*/ {},
        /*fragOutBindings*/ { { "outVelocity", 0 }, { "outHeight", 1 } });
    if (shImpulse_.isLoaded()) {
        gfx::logUniformsExist(shImpulse_, "WaterSim::shImpulse_", { "uPrevVelocity", "uPrevHeight", "uPos01", "uRadius01", "uStrength", "uAffectVelocity", "uInvTexSize", "uCellSize" });
    }

    // Load normals shader that derives normals from height
    shNormals_ = gfx::loadShader(
        kNormalsShaderPath,
        /*defines*/ {},
        /*fragOutBindings*/ { { "outNormal", 0 } });
    if (shNormals_.isLoaded()) {
        gfx::logUniformsExist(shNormals_, "WaterSim::shNormals_", { "uHeight", "uInvTexSize", "uCellSize", "uNormalScale" });
    }
}

// Compute normals from the current height field
void WaterSim::computeNormals_() {
    // Skip if buffers or shader are not ready
    if (!isAllocated() || !shNormals_.isLoaded()) return;

    // Render normals into normal FBO
    gfx::drawFullscreen(n_, [&]() {
        ofClear(0, 0, 0, 0);

        shNormals_.begin();
        setSampler(shNormals_, "uHeight", state_.read.getTexture(static_cast<int>(Attach::Height)), 0);

        shNormals_.setUniform2f("uInvTexSize",
            1.0f / std::max(1.f, static_cast<float>(size_.x)),
            1.0f / std::max(1.f, static_cast<float>(size_.y)));

        shNormals_.setUniform1f("uCellSize", std::max(std::numeric_limits<float>::epsilon(), p_.cellSize));
        shNormals_.setUniform1f("uNormalScale", p_.normalScale);

        // Fullscreen quad to write normals for all pixels
        ofDrawRectangle(0, 0, n_.getWidth(), n_.getHeight());
        shNormals_.end();
    });
}