#version 150

// Source texture to blur
uniform sampler2D uSrc;

// Blur strength in texel units
uniform float     uSigma;

// Direction of blur: horizontal or vertical
uniform vec2      uDirection;

// Output blurred color
out vec4 outBlur;

// Compute inverse texture size for a sampler
vec2 invTexSize(sampler2D s) {
    vec2 sz = vec2(textureSize(s, 0));
    return 1.0 / max(sz, vec2(1.0));
}

void main() {
    // Size of one texel in uv space
    vec2 texel = invTexSize(uSrc);

    // Convert pixel position to uv
    vec2 uv = gl_FragCoord.xy * texel;

    // If sigma is zero or less, just copy the source
    if (uSigma <= 0.0) {
        outBlur = texture(uSrc, uv);
        return;
    }

    // Step direction for blur samples
    vec2 stepUV = uDirection * texel;

    // Kernel radius based on sigma
    int   radius       = int(ceil(3.0 * uSigma));
    float invTwoSigma2 = 1.0 / (2.0 * uSigma * uSigma);

    // Accumulated color and weight
    vec4 accum = vec4(0.0);
    float wsum = 0.0;

    // Center sample has weight 1
    float w0 = 1.0;
    accum += w0 * texture(uSrc, uv);
    wsum  += w0;

    // Sample pairs of offsets on both sides
    for (int i = 1; i <= radius; ++i) {
        float w = exp(-float(i * i) * invTwoSigma2);
        vec2  offs = stepUV * float(i);
        vec4 sPos = texture(uSrc, uv + offs);
        vec4 sNeg = texture(uSrc, uv - offs);
        accum += w * (sPos + sNeg);
        wsum  += 2.0 * w;
    }

    // Normalize the blur result by total weight
    outBlur = accum / max(wsum, 1e-6);
}
