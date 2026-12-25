#version 440
// The body of a control (GFace.qml): its fill, the light on the upper half, a rim lit from above, and the shadow under what stands out.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius;
    float bleed; // how far its shadow reaches
    float line;  // width of the rim
    float even;  // 1: the rim is an outline, equal all around
    float sheen;
    vec2 extent;
    vec4 fillA;
    vec4 fillB;
    vec4 rim;
    vec4 shadow;
};

float edge(vec2 p, vec2 h, float r, float n) // distance to the edge, negative inside
{
    vec2 q = abs(p) - h + r;
    return (q.x > 0.0 && q.y > 0.0 ? pow(pow(q.x, n) + pow(q.y, n), 1.0 / n) : max(q.x, q.y)) - r;
}

void main()
{
    vec2 h = extent * 0.5, p = at;
    float r = min(radius, min(h.x, h.y));
    float n = r < min(h.x, h.y) - 0.5 ? 2.5 : 2.0; // corners that begin softly; the ends of a capsule are round
    float px = fwidth(p.y);
    float d = edge(p, h, r, n);
    float inside = clamp(0.5 - d / px, 0.0, 1.0);

    vec4 c = mix(fillA, fillB, clamp(p.x / (2.0 * h.x) + 0.5, 0.0, 1.0)); // Qt has already multiplied the colours by their alpha
    float light = sheen * clamp(1.0 - (p.y + h.y) / (1.1 * h.y), 0.0, 1.0);
    c = c * (1.0 - light) + vec4(light);

    vec2 q = abs(p) - h + r;
    vec2 out_ = (q.x > 0.0 && q.y > 0.0 ? normalize(pow(q, vec2(n - 1.0))) : q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0)) * sign(p);
    float lit = dot(out_, vec2(-0.45, -0.893)); // the same light as the panels
    float shine = mix(0.18 + 0.82 * pow(max(lit, 0.0), 1.5) + 0.45 * pow(max(-lit, 0.0), 2.0), 1.0, even);
    float w = shine * clamp((line + d) / px + 0.5, 0.0, 1.0);
    c = c * (1.0 - rim.a * w) + rim * w;

    c *= inside;
    if (bleed > 0.0) {
        float s = clamp(1.0 - edge(p - vec2(0.0, bleed * 0.3), h, r, n) / (bleed * 0.7), 0.0, 1.0);
        c += shadow * s * s * (1.0 - inside);
    }
    fragColor = c * qt_Opacity;
}
