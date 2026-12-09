#version 440
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec4 vertex;
layout(location = 1) in vec4 color;
layout(location = 0) out vec4 vColor;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    float opacity;
};
void main()
{
    vColor = color;
    gl_Position = matrix * vertex;
}
