#version 150

// Previous velocity field from last frame
uniform sampler2D uPrevVelocity;

// Previous height field from last frame
uniform sampler2D uPrevHeight;

// Center of the brush in normalized coordinates
uniform vec2  uPos01;

// Radius of the brush in normalized coordinates
uniform float uRadius01;

// Strength of the height impulse
uniform float uStrength;

// Flag to also affect velocity when set to 1
uniform int   uAffectVelocity;

// Inverse of texture size for uv conversion
uniform vec2  uInvTexSize;

// World size for one simulation cell
uniform float uCellSize;

// New velocity after applying impulse
out vec2  outVelocity;

// New height after applying impulse
out float outHeight;

void main() {
    // Get texture size in pixels from inverse size
    vec2 texSize = 1.0 / uInvTexSize;

    // Compute uv from pixel coordinate
    vec2 uv = gl_FragCoord.xy * uInvTexSize;

    // Sample previous velocity and height at this pixel
    vec2  vPrev = texture(uPrevVelocity, uv).rg;
    float hPrev = texture(uPrevHeight,   uv).r;

    // Convert brush center from [0,1] to pixel space
    vec2  centerPx = uPos01 * texSize;

    // Vector from brush center to current pixel in pixels
    vec2  dPx      = gl_FragCoord.xy - centerPx;

    // Distance from center in pixels
    float distPx   = length(dPx);

    // Brush radius in pixels based on shorter side
    float radiusPx = uRadius01 * min(texSize.x, texSize.y);

    // Smooth radial falloff from center out to radius
    float w        = 1.0 - smoothstep(0.0, max(1e-6, radiusPx), distPx);

    // New height after adding impulse
    float hNew = hPrev + uStrength * w;

    // Start with previous velocity
    vec2 vNew = vPrev;

    // Optionally apply a velocity kick away from the center
    if (uAffectVelocity == 1) {
        vec2 dir = (distPx > 1e-6) ? (dPx / distPx) : vec2(0.0);
        float texelScale = 1.0 / max(1e-6, uCellSize);
        vNew += dir * (uStrength * w) * texelScale;
    }

    // Write updated velocity and height to outputs
    outVelocity = vNew;
    outHeight   = hNew;
}
