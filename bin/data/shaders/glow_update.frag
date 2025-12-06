#version 150

// Interpolated texture coordinate from fullscreen vertex shader
in vec2 vTex;

// Height texture for current water frame
uniform sampler2D uHeight;

// Velocity texture for kinetic energy metric
uniform sampler2D uVelocity;

// Glow texture from previous frame
uniform sampler2D uPrevGlow;

// Height texture from previous frame
uniform sampler2D uPrevH;

// Select which metric drives activation
uniform int   uMetric;

// Weights for each metric when combining
uniform vec3  uMetricWeights;

// Scale factors applied to raw metric values
uniform vec3  uMetricScale;

// Threshold before glow starts
uniform float uThreshold;

// Half life in seconds for glow decay
uniform float uHalfLife;

// Time step used for this update
uniform float uDt;

// How much to blend in the blurred glow
uniform float uSpreadStrength;

// Blur radius in texels for the spread
uniform float uSpreadRadiusTexels;

// Maximum glow value allowed per pixel
uniform float uClampMax;

// Flag telling us if previous height is valid
uniform int   uHasPrevH;

// Flag telling us if velocity texture is valid
uniform int   uHasVelocity;

// Output glow value for this pixel
out float outGlow;

// Small epsilon to avoid division by zero
const float EPS = 1e-6;

// Compute decay factor from half life and time step
float decayFactor(float halfLife, float dt) {
    return (halfLife <= 0.0)
        ? 0.0
        : pow(0.5, max(0.0, dt) / max(EPS, halfLife));
}

// Compute gradient magnitude of height at a uv
float gradMagAt(vec2 uv, vec2 invTex) {
    // Sample height one texel to the left and right
    float hL = texture(uHeight, uv - vec2(invTex.x, 0.0)).r;
    float hR = texture(uHeight, uv + vec2(invTex.x, 0.0)).r;

    // Sample height one texel down and up
    float hD = texture(uHeight, uv - vec2(0.0, invTex.y)).r;
    float hU = texture(uHeight, uv + vec2(0.0, invTex.y)).r;

    // Central differences in x and y directions
    float gx = 0.5 * (hR - hL);
    float gy = 0.5 * (hU - hD);

    // Gradient length as a scalar measure
    return sqrt(gx * gx + gy * gy);
}

// Compute activation value for a given uv
float activationAt(vec2 uv, vec2 invTex) {
    // Sample current height
    float h = texture(uHeight, uv).r;

    // Time derivative metric from height change
    float m_dt_raw = 0.0;
    if (uHasPrevH == 1) {
        float hPrev = texture(uPrevH, uv).r;
        m_dt_raw = abs(h - hPrev) / max(EPS, uDt);
    }

    // Gradient metric based on height slope
    float m_grad_raw = gradMagAt(uv, invTex);

    // Kinetic metric from velocity magnitude
    float m_vel_raw = 0.0;
    if (uHasVelocity == 1) {
        vec2 uvTex = texture(uVelocity, uv).rg;
        m_vel_raw = 0.5 * dot(uvTex, uvTex);
    }

    // Apply scale factors to raw metrics
    float m_dt   = uMetricScale.x * m_dt_raw;
    float m_grad = uMetricScale.y * m_grad_raw;
    float m_vel  = uMetricScale.z * m_vel_raw;

    // Choose a single metric or combine them
    float m;
    if (uMetric == 0) {
        // Use only time derivative
        m = m_dt;
    } else if (uMetric == 1) {
        // Use only height gradient
        m = m_grad;
    } else if (uMetric == 2) {
        // Use only kinetic energy
        m = m_vel;
    } else {
        // Use weighted sum of all three
        m = uMetricWeights.x * m_dt
          + uMetricWeights.y * m_grad
          + uMetricWeights.z * m_vel;
    }

    // Remove values below threshold
    return max(0.0, m - uThreshold);
}

// Compute local emission using previous glow and activation
float localEmissionAt(vec2 uv, vec2 invTex, float decay) {
    // Glow from last frame at this pixel
    float ePrev = texture(uPrevGlow, uv).r;

    // New activation based on motion and height
    float a     = activationAt(uv, invTex);

    // Combine decayed glow with new activation
    return decay * ePrev + a;
}

void main() {
    // Get texture size and its inverse
    vec2 texSize = vec2(textureSize(uHeight, 0));
    vec2 invTex  = 1.0 / max(texSize, vec2(1.0));

    // Compute uv from pixel coordinate
    vec2 uv      = gl_FragCoord.xy * invTex;

    // Decay factor for this frame
    float decay  = decayFactor(uHalfLife, uDt);

    // Local emission at the center pixel
    float E_center = localEmissionAt(uv, invTex, decay);

    // Start output with local emission
    float E_outVal = E_center;

    // Optional blur to spread glow to neighbors
    if (uSpreadStrength > 0.0 && uSpreadRadiusTexels > 0.0) {
        vec2 r = uSpreadRadiusTexels * invTex;

        // Gaussian kernel weights for 3 by 3 tap
        float w1 = 1.0 / 16.0;
        float w2 = 2.0 / 16.0;
        float w4 = 4.0 / 16.0;

        // Weighted sum of neighbors and center
        float sum =
              w1 * localEmissionAt(uv + vec2(-r.x, -r.y), invTex, decay)
            + w2 * localEmissionAt(uv + vec2( 0.0, -r.y), invTex, decay)
            + w1 * localEmissionAt(uv + vec2( r.x, -r.y), invTex, decay)
            + w2 * localEmissionAt(uv + vec2(-r.x,  0.0), invTex, decay)
            + w4 * E_center
            + w2 * localEmissionAt(uv + vec2( r.x,  0.0), invTex, decay)
            + w1 * localEmissionAt(uv + vec2(-r.x,  r.y), invTex, decay)
            + w2 * localEmissionAt(uv + vec2( 0.0,  r.y), invTex, decay)
            + w1 * localEmissionAt(uv + vec2( r.x,  r.y), invTex, decay);

        // Blurred emission value
        float E_blur = sum;

        // Blend between local and blurred emission
        E_outVal = mix(E_center,
                       E_blur,
                       clamp(uSpreadStrength, 0.0, 1.0));
    }

    // Clamp glow to avoid overly bright pixels
    outGlow = min(E_outVal, uClampMax);
}
