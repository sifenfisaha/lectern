#version 440
// SPDX-License-Identifier: GPL-3.0-or-later
// Page recolouring. Keep this arithmetic identical to lectern::recolor::apply in
// src/core/recolor/recolor.h, which documents the formula.
layout(location = 0) in vec2 vTexCoord;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    vec4 paper;
    vec4 ink;
    vec4 params; // amount, chroma, contrast, gain
    float opacity;
};
layout(binding = 1) uniform sampler2D source;
void main()
{
    vec3 rgb = texture(source, vTexCoord).rgb;
    float y = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float yc = mix(y, smoothstep(0.25, 0.75, y), params.z);
    vec3 grey = mix(ink.rgb, paper.rgb, yc);
    vec3 themed = clamp(grey + (rgb - vec3(y)) * params.y, 0.0, 1.0);
    rgb = mix(rgb, themed, params.x) * params.w;
    fragColor = vec4(rgb, 1.0) * opacity;
}
