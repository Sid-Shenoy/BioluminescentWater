#pragma once
#include "GpuPingPong.h"
#include "ofMain.h"

// GPU shallow water sim for height, velocity and normals
// Uses ping pong FBOs and GLSL fragment passes

// Tunable parameters for the water solver
struct WaterParams {

    // Wave speed factor for propagation
    float waveSpeed = 1.8f;

    // Viscosity used to smooth out the field
    float viscosity = 0.002f;

    // Global damping per substep (energy loss)
    float globalDamping = 0.998f;

    // Extra damping near the borders to reduce reflections
    float edgeDamping = 0.98f;

    // Width of the edge damping strip in texels
    int edgeWidth = 2;

    // Scales height gradients when building normals
    float normalScale = 2.0f;

    // CFL safety factor used to pick substep size
    float cflSafety = 0.9f;

    // If true, CFL reads from a mip chain of the velocity field
    bool useVelocityMipsForCFL = true;

    // Maximum duration of a single substep in seconds
    float maxSubstepDt = 1.0f / 60.0f;

    // Maximum number of substeps per frame
    int maxSubsteps = 3;

    // World units per texel in the sim grid
    float cellSize = 1.0f;
};

// Color attachment indices for the sim state FBO
// Shader layout in sim_update.frag must match this enum
enum class WaterAttachment : int {
    Velocity = 0, // RG16F at color attachment 0
    Height = 1 // R16F at color attachment 1
};

static_assert(
    static_cast<int>(WaterAttachment::Velocity) == 0
        && static_cast<int>(WaterAttachment::Height) == 1,
    "WaterSim MRT layout changed - update FBO setup and sim_update.frag.");

// GPU shallow water solver: manages state and normals
class WaterSim {
public:
    // Default ctor and dtor, nothing special here
    WaterSim() = default;
    ~WaterSim() = default;

    // Allocate FBOs and compile shaders for a given sim size
    void setup(glm::ivec2 simSize);

    // Resize sim buffers to a new resolution and clear them
    void resize(glm::ivec2 newSimSize);

    // Clear height, velocity and normal textures to zero
    void reset();

    // Step the sim forward in time using CFL based substeps
    void step(float dt);

    // Add a radial height impulse and optional velocity kick
    void addImpulse(glm::vec2 pos01, float radius01, float strength,
        bool affectVelocity = true);

    // Read-only access to height texture (R16F)
    const ofTexture & height() const {
        return state_.read.getTexture(static_cast<int>(WaterAttachment::Height));
    }

    // Read-only access to velocity texture (RG16F)
    const ofTexture & velocity() const {
        return state_.read.getTexture(static_cast<int>(WaterAttachment::Velocity));
    }

    // Read-only access to view space normals (RGB16F)
    const ofTexture & normals() const { return n_.getTexture(); }

    // Get a const view of the current parameters
    const WaterParams & params() const { return p_; }

    // Copy in a new parameter set (no realloc or recompile)
    void setParams(const WaterParams & p) { p_ = p; }

    // Current sim resolution in pixels
    glm::ivec2 size() const { return size_; }

    // Total dt actually consumed in the last step call
    float lastDtUsed() const { return lastDt_; }

    // True if velocity texture stored with mipmaps for CFL
    bool velocityHasMipmaps() const { return velocityHasMips_; }

    // True if internal buffers are allocated
    bool isAllocated() const { return size_.x > 0 && size_.y > 0; }

    // Convenience helper to expose CFL mip usage
    bool usesVelocityMipsForCFL() const { return p_.useVelocityMipsForCFL; }

    // Recompile all sim shaders from disk
    void reloadShaders();

    // Disable copy to avoid shallow GPU resource copies
    WaterSim(const WaterSim &) = delete;
    WaterSim & operator=(const WaterSim &) = delete;

private:
    // Build view space normals from the current height field
    void computeNormals_();

    // Current parameter set used by the solver
    WaterParams p_;

    // Simulation resolution in pixels, (0,0) means not allocated
    glm::ivec2 size_ { 0, 0 };

    // Last dt used after CFL and substep splitting
    float lastDt_ = 0.0f;

    // True if velocity attachment has mipmaps for CFL reduction
    bool velocityHasMips_ = false;

    // Ping pong MRT FBO for sim state (velocity and height)
    PingPongFbo state_;

    // View space normal buffer
    ofFbo n_;

    // Simulation update shader (writes velocity and height)
    ofShader shUpdate_;

    // Impulse shader for height and velocity kicks
    ofShader shImpulse_;

    // Shader that derives normals from height
    ofShader shNormals_;

    // Fragment shader paths used for reload and setup
    static constexpr const char * kUpdateShaderPath = "shaders/sim_update.frag";
    static constexpr const char * kImpulseShaderPath = "shaders/impulse.frag";
    static constexpr const char * kNormalsShaderPath = "shaders/normals.frag";
};
