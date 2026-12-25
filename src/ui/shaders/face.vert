#version 440
// Makes room around the control for its shadow and for smooth edges, so that nobody who uses it has to count with them.
layout(location = 0) in vec4 qt_Vertex;
layout(location = 1) in vec2 qt_MultiTexCoord0;
layout(location = 0) out vec2 at; // from the centre of the control
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius;
    float bleed;
    float line;
    float even;
    float sheen;
    vec2 extent;
    vec4 fillA;
    vec4 fillB;
    vec4 rim;
    vec4 shadow;
};

void main()
{
    vec2 side = qt_MultiTexCoord0 - 0.5;
    vec2 more = sign(side) * (bleed + 1.0);
    at = side * extent + more;
    gl_Position = qt_Matrix * (qt_Vertex + vec4(more, 0.0, 0.0));
}
