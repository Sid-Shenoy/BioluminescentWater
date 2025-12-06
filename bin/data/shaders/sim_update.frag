#version 150

// Velocity texture from previous frame
uniform sampler2D uPrevVelocity;

// Height texture from previous frame
uniform sampler2D uPrevHeight;

// Time step for this substep in seconds
uniform float uDt;

//     d in world units per second
uniform float uWaveSpeed;

// Viscosity controls how much velocity diffuses
uniform float uViscosity;

// Global damping reduces energy every substep
uniform float uGlobalDamping;

// World size of one grid cell in the simulation
uniform float uCellSize;

// Extra damping applied near the borders
uniform float uEdgeDamping;

// Width of the edge damping strip in texels
uniform int   uEdgeWidth;

// Inverse of texture size, used for texel offsets
uniform vec2  uInvTexSize;

// Output velocity for this pixel
out vec2  outVelocity;

// Output height for this pixel
out float outHeight;

// Sample velocity from the previous state
vec2 sampleVelocity(vec2 uv) {
    return texture(uPrevVelocity, uv).rg;
}

// Sample height from the previous state
float sampleHeight(vec2 uv) {
    return texture(uPrevHeight, uv).r;
}

void main() {
    // Get uv at pixel center in normalized coordinates
    vec2 uv = gl_FragCoord.xy * uInvTexSize;

    // Offsets of one texel in x and y directions
    vec2 dx = vec2(uInvTexSize.x, 0.0);
    vec2 dy = vec2(0.0, uInvTexSize.y);

    // Sample height at center and neighbors
    float hC = sampleHeight(uv);
    float hL = sampleHeight(uv - dx);
    float hR = sampleHeight(uv + dx);
    float hD = sampleHeight(uv - dy);
    float hU = sampleHeight(uv + dy);

    // Sample velocity at center and neighbors
    vec2 vC = sampleVelocity(uv);
    vec2 vL = sampleVelocity(uv - dx);
    vec2 vR = sampleVelocity(uv + dx);
    vec2 vD = sampleVelocity(uv - dy);
    vec2 vU = sampleVelocity(uv + dy);

    // Convert wave speed to texels per second
    float cTex = uWaveSpeed / max(1e-8, uCellSize);
    float c2   = cTex * cTex;

    // Estimate height gradient using central differences
    vec2 gradH = 0.5 * vec2(hR - hL, hU - hD);

    // Approximate Laplacian of velocity for diffusion
    vec2 lapV = (vL + vR + vU + vD) - 4.0 * vC;

    // Update velocity using wave and viscosity terms
    vec2 vNew = vC + uDt * (-c2 * gradH + uViscosity * lapV);

    // Compute divergence of velocity field
    float divV = 0.5 * ((vR.x - vL.x) + (vU.y - vD.y));

    // Update height based on velocity divergence
    float hNew = hC - uDt * divV;

    // Apply global damping to velocity
    vNew *= clamp(uGlobalDamping, 0.0, 1.0);

    // Apply stronger damping near the edges of the grid
    if (uEdgeWidth > 0) {
        vec2 edgeT = vec2(uEdgeWidth) * uInvTexSize;
        bool nearEdge = (uv.x < edgeT.x) || (uv.x > 1.0 - edgeT.x)
                     || (uv.y < edgeT.y) || (uv.y > 1.0 - edgeT.y);
        if (nearEdge) {
            float d = clamp(uEdgeDamping, 0.0, 1.0);
            vNew *= d;
            hNew *= d;
        }
    }

    // Store updated velocity and height for this pixel
    outVelocity = vNew;
    outHeight   = hNew;
}
