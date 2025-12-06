#version 150

// Height texture storing scalar water height
uniform sampler2D uHeight;

// Inverse texture size for converting pixels to uv
uniform vec2  uInvTexSize;

// World size of one simulation cell
uniform float uCellSize;

// Scales how strong the slopes appear in the normal
uniform float uNormalScale;

// Output normal written as RGB value
out vec3 outNormal;

void main() {
    // Compute uv at the center of this pixel
    vec2 uv = gl_FragCoord.xy * uInvTexSize;

    // Offsets for one texel in x and y
    vec2 dx = vec2(uInvTexSize.x, 0.0);
    vec2 dy = vec2(0.0, uInvTexSize.y);

    // Sample height at left and right neighbors
    float hL = texture(uHeight, uv - dx).r;
    float hR = texture(uHeight, uv + dx).r;

    // Sample height at down and up neighbors
    float hD = texture(uHeight, uv - dy).r;
    float hU = texture(uHeight, uv + dy).r;

    // Height change in texture space across x and y
    float dhdx_tex = 0.5 * (hR - hL);
    float dhdy_tex = 0.5 * (hU - hD);

    // Convert slopes from texture units to world units
    float invCell = 1.0 / max(uCellSize, 1e-8);
    float dzdx = dhdx_tex * invCell;
    float dzdy = dhdy_tex * invCell;

    // Build normal from height slope and normalize
    vec3 n = normalize(vec3(-dzdx * uNormalScale,
                            -dzdy * uNormalScale,
                            1.0));

    // Write final normal to output
    outNormal = n;
}
