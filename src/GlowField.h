#pragma once
#include "GpuPingPong.h"
#include "Utils.h"
#include "ofMain.h"

// GlowField
// - Tracks a scalar glow field driven by water motion
// - Uses height, optional velocity, and a previous height buffer

// How we decide what activity drives the glow
enum class GlowActivationMetric {
    HeightTimeDerivative, // use |h - hPrev| over time
    HeightGradient, // use spatial gradient of height
    KineticEnergy, // use velocity based energy
    Combined // mix all three metrics with weights
};

// Parameters that control activation, decay, spread, and clamping
struct GlowParams {
    // Master enable for glow update
    bool enabled = true;

    // Which activity metric to use
    GlowActivationMetric metric = GlowActivationMetric::HeightTimeDerivative;

    // Weights for each metric when using Combined
    glm::vec3 metricWeights = { 1.0f, 0.0f, 0.0f };

    // Scale factors applied to each raw metric
    glm::vec3 metricScale = { 1.0f, 1.0f, 1.0f };

    // Threshold in metric units before glow kicks in
    float threshold = 0.02f;

    // Emission half life in seconds (controls decay speed)
    float halfLife = 0.8f;

    // Max dt used internally to avoid spikes after stalls
    float dtClamp = 0.050f;

    // How much to blend in local spread [0,1]
    float spreadStrength = 0.6f;

    // Spread radius in texels for the 3x3 gather
    float spreadRadiusTexels = 1.2f;

    // Per pixel clamp at the end of the update
    float clampMax = 1.5f;
};

// GlowField
// - Maintains a ping pong emissive buffer
// - Also keeps a previous height buffer for time derivative
class GlowField {
public:
    // Setup and allocation -------------------------------------------------

    // Allocate internal buffers and compile shader
    void setup(int w, int h, const GlowParams & params = GlowParams {});

    // Resize buffers to a new resolution
    void resize(int w, int h);

    // Release FBOs and shaders, keep params
    void release();

    // Clear emission to zero and drop previous height
    void clear();

    // Main update -----------------------------------------------------------

    // Update glow buffer for one frame using height and optional velocity
    void update(const ofTexture & height, const ofTexture * velocity, float dt);

    // Access current emission texture (read side)
    const ofTexture & emissionTex() const;

    // Access current emission FBO (read side)
    const ofFbo & emissionFbo() const;

    // Force previous height to match given texture and mark it valid
    void setPrevHeight(const ofTexture & height);

    // Parameters and shaders -----------------------------------------------

    // Set parameters for next updates
    void setParams(const GlowParams & p) { p_ = p; }

    // Read current parameters
    const GlowParams & params() const { return p_; }

    // True when selected metric needs a velocity texture
    inline bool needsVelocity() const {
        return p_.metric == GlowActivationMetric::KineticEnergy
            || (p_.metric == GlowActivationMetric::Combined && p_.metricWeights.z > 0.0f);
    }

    // Recompile the glow update shader from disk
    void reloadShaders();

    // Status and diagnostics -----------------------------------------------

    // Internal resolution in pixels
    glm::ivec2 size() const { return size_; }

    // True when buffers are allocated
    bool isAllocated() const { return size_.x > 0 && size_.y > 0; }

    // True when previous height has been seeded
    bool hasPrevHeight() const { return hPrevValid_; }

    // Access previous height texture (useful for debugging)
    const ofTexture & prevHeightTex() const;

private:
    // Parameters ------------------------------------------------------------

    // Current glow settings
    GlowParams p_;

    // Geometry / resolution -------------------------------------------------

    // Internal size, (0,0) means not allocated
    glm::ivec2 size_ { 0, 0 };

    // GPU storage -----------------------------------------------------------

    // Emission ping pong FBOs (R16F)
    PingPongFbo glow_;

    // Previous height buffer (R16F)
    ofFbo hPrev_;

    // True when hPrev_ has valid data
    bool hPrevValid_ = false;

    // Shader ---------------------------------------------------------------

    // Fragment shader that updates the glow field
    ofShader shGlow_;

    // Paths ---------------------------------------------------------------

    // Path to glow update fragment shader
    static constexpr const char * kGlowShaderPath = "shaders/glow_update.frag";
};
