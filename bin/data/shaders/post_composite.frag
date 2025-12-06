#version 150

// Final fragment color written to the screen or FBO
out vec4 outColor;

// Compute uv from a given integer size
vec2 uvFromSize(ivec2 sz) {
    return gl_FragCoord.xy / max(vec2(sz), vec2(1.0));
}

// Constant weights for luminance computation
const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);

// Return luminance of an RGB color
float luma(vec3 c) {
    return dot(c, LUMA);
}

// Filmic tonemap curve based on Hable operator
vec3 filmicTonemap(vec3 x) {
    const float A = 0.15;
    const float B = 0.50;
    const float C = 0.10;
    const float D = 0.20;
    const float E = 0.02;
    const float F = 0.30;
    return ((x * (A * x + C * B) + D * E) /
            (x * (A * x + B) + D * F)) - E / F;
}

// Select which pass to run in this shader
uniform int uTonemap;

// Flag for bright pass mode
uniform int uBrightPass;

// Height field (not used in current shading)
uniform sampler2D uHeight;

// Normals in view space for lighting
uniform sampler2D uNormal;

// Glow texture storing scalar emission
uniform sampler2D uGlow;

// Environment map for reflections
uniform sampler2D uEnv;

// Whether an environment map is bound
uniform int   uHasEnv;

// Base water color for diffuse shading
uniform vec3  baseWaterColor;

// Direction of the main light
uniform vec3  lightDirection;

// Strength of specular highlight
uniform float specular;

// Shininess exponent for specular term
uniform float shininess;

// Strength of reflections from env map
uniform float reflectionStrength;

// Tint color for glow contribution
uniform vec3  glowColor;

// Inverse of output resolution
uniform vec2  uInvOutputSize;

// HDR color buffer used by bloom and tonemap
uniform sampler2D uHDR;

// Threshold for bloom bright pass
uniform float     bloomThreshold;

// Bloom texture with blurred bright regions
uniform sampler2D uBloom;

// Flag to enable or disable bloom
uniform int       enableBloom;

// Exposure applied before tonemap
uniform float     exposure;

// White point used for tonemap normalization
uniform float     whitePoint;

// Convert direction vector to lat-long uv coordinates
vec2 latlongUV(vec3 dir) {
    float u = atan(dir.x, -dir.z) / (2.0 * 3.1415926535) + 0.5;
    float v = dir.y * 0.5 + 0.5;
    return vec2(u, v);
}

void main() {
    // Tonemap HDR to LDR and write to screen
    if (uTonemap == 1) {
        vec2 uv = uvFromSize(textureSize(uHDR, 0));
        vec3 hdr   = texture(uHDR, uv).rgb;
        vec3 bloom = (enableBloom == 1) ? texture(uBloom, uv).rgb : vec3(0.0);
        vec3 color = exposure * (hdr + bloom);
        vec3 mapped = filmicTonemap(color) /
                      filmicTonemap(vec3(whitePoint));
        mapped = pow(max(mapped, 0.0), vec3(1.0 / 2.2));
        outColor = vec4(mapped, 1.0);
        return;
    }

    // Bright pass used to extract bloom sources
    if (uBrightPass == 1) {
        // uInvOutputSize is the inverse of the bloom buffer size
        vec2 d  = uInvOutputSize;
        vec2 uv = gl_FragCoord.xy * d;

        // Sample four neighboring HDR pixels
        vec3 c00 = texture(uHDR, uv + d * vec2(-0.5, -0.5)).rgb;
        vec3 c10 = texture(uHDR, uv + d * vec2( 0.5, -0.5)).rgb;
        vec3 c01 = texture(uHDR, uv + d * vec2(-0.5,  0.5)).rgb;
        vec3 c11 = texture(uHDR, uv + d * vec2( 0.5,  0.5)).rgb;

        // Average samples to downsample
        vec3 c = 0.25 * (c00 + c10 + c01 + c11);

        // Compute luminance and apply threshold
        float lum = luma(c);
        float w   = max(0.0, lum - bloomThreshold);

        // Scale color based on how far above threshold we are
        vec3 bright = (lum > 1e-6) ? (w / lum) * c : vec3(0.0);
        outColor = vec4(bright, 0.0);
        return;
    }

    // Build HDR lighting from water shading and glow
    vec2 uv = gl_FragCoord.xy * uInvOutputSize;

    // Fetch normal and set lighting vectors
    vec3 N = normalize(texture(uNormal, uv).xyz);
    vec3 L = normalize(lightDirection);
    vec3 V = vec3(0.0, 0.0, 1.0);
    vec3 H = normalize(L + V);

    // Diffuse and specular terms
    float ndl = max(dot(N, L), 0.0);
    float ndh = max(dot(N, H), 0.0);
    vec3  diff = baseWaterColor * ndl;
    vec3  spec = specular *
                 pow(ndh, max(1.0, shininess)) *
                 vec3(1.0);

    // Glow contribution from emissive field
    float glow = texture(uGlow, uv).r;
    vec3 emissive = glowColor * glow;

    // Reflection from environment map if available
    vec3 refl = vec3(0.0);
    if (uHasEnv == 1 && reflectionStrength > 0.0) {
        vec3 R = reflect(-V, N);
        vec2 uvEnv = latlongUV(normalize(R));
        refl = reflectionStrength * texture(uEnv, uvEnv).rgb;
    }

    // Combine all lighting parts into HDR color
    vec3 hdrColor = diff + spec + emissive + refl;
    outColor = vec4(hdrColor, 1.0);
}
