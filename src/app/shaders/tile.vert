#version 440
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec4 vertex;
layout(location = 1) in vec2 texCoord;
layout(location = 0) out vec2 vTexCoord;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    vec4 paper;
    vec4 ink;
    vec4 params; // amount, chroma, contrast, gain
    float opacity;
};
void main()
{
    vTexCoord = texCoord;
    gl_Position = matrix * vertex;
}
