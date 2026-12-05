#version 440

layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform Offset {
    vec4 params;   // xy = offset (fraction of the canvas), z = undefined-area mode
    vec4 size;     // xy = canvas size in pixels
} u;

layout(binding = 1) uniform sampler2D inputTex;

// Undefined-area modes, as the node's dropdown orders them. (Floats, not
// ints/texelFetch - qsb also bakes this for GLSL ES 1.0.)
const float ModeWrap = 0.0;
const float ModeRepeatEdge = 1.0;

// One texel (integer-valued p), with coordinates outside the image handled
// per mode. Sampled at the texel's centre, where the linear sampler returns
// exactly that texel.
vec4 fetch(vec2 p, vec2 size, float mode)
{
    if (mode < ModeWrap + 0.5)
        p = mod(p, size);
    else if (mode < ModeRepeatEdge + 0.5)
        p = clamp(p, vec2(0.0), size - 1.0);
    else if (p.x < 0.0 || p.y < 0.0 || p.x >= size.x || p.y >= size.y)
        return vec4(0.0);
    return texture(inputTex, (p + 0.5) / size);
}

void main()
{
    vec2 size = max(u.size.xy, vec2(1.0));
    float mode = u.params.z;

    // Bilinear filtering done by hand so it follows the mode across the
    // image's edges - a fractional offset blends smoothly over the wrap seam.
    vec2 p = (vUV - u.params.xy) * size - 0.5;
    vec2 f = fract(p);
    vec2 i = floor(p);
    vec4 a = fetch(i, size, mode);
    vec4 b = fetch(i + vec2(1.0, 0.0), size, mode);
    vec4 c = fetch(i + vec2(0.0, 1.0), size, mode);
    vec4 d = fetch(i + vec2(1.0, 1.0), size, mode);
    fragColor = mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
