#version 440
// The Glass style (GSheet.qml): the light behind a window, in the colours and with the orbit of the logo, and that light seen through a
// sheet of glass. It is calculated, so a sheet softens and bends it without a copy of what was drawn.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius; // 0: it fills a window and has no rim
    float cover;  // how much of the tint is over the light; 0: the light itself
    float rim;    // brightness of the edge
    vec2 extent;  // size of this sheet, its place in the window and the size of the window
    vec2 origin;
    vec2 area;
    vec4 base;
    vec4 lightA;
    vec4 lightB;
    vec4 lightC;
    vec4 orbit;
    vec4 tint;
};

float glow(vec2 uv, vec2 at, vec2 spread) { vec2 d = (uv - at) / spread; return exp(-dot(d, d)); }

vec3 lightAt(vec2 p, bool through)
{
    vec2 uv = p / area;
    vec3 c = base.rgb;
    c = mix(c, lightA.rgb, glow(uv, vec2(0.08, 0.05), vec2(0.50, 0.75)));
    c = mix(c, lightB.rgb, glow(uv, vec2(0.98, 0.30), vec2(0.42, 0.70)));
    c = mix(c, lightC.rgb, glow(uv, vec2(0.42, 1.10), vec2(0.45, 0.45)));
    vec2 q = mat2(0.9756, 0.2197, -0.2197, 0.9756) * (p - area * vec2(0.5, 0.5)); // the logo's orbit has this slope
    vec2 r = area * vec2(0.47, 0.36);
    float f = length(q / r);
    float d = (f - 1.0) * f / max(length(q / (r * r)), 1e-5); // distance to the ellipse
    float w = through ? 34.0 : 1.6;
    float along = 0.5 + 0.5 * cos(atan(q.y / r.y, q.x / r.x) + 0.9); // brightest where the star of the logo is
    float k = (through ? 0.25 : 1.0) * along * exp(-d * d / (w * w));
    return c * (1.0 - orbit.a * k) + orbit.rgb * k; // Qt has already multiplied the colour by its alpha
}

void main()
{
    vec2 p = qt_TexCoord0 * extent;
    vec2 at = p + origin;
    float alpha = 1.0;
    vec3 c;
    if (radius > 0.0) {
        vec2 h = extent * 0.5, o = p - h, k = abs(o) - h + radius;
        float d = length(max(k, 0.0)) + min(max(k.x, k.y), 0.0) - radius; // to the edge, negative inside
        vec2 n = (k.x > 0.0 && k.y > 0.0 ? normalize(k) : k.x > k.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0)) * sign(o);
        float t = clamp(1.0 + d / 12.0, 0.0, 1.0);
        float bend = 1.0 - sqrt(1.0 - t * t); // a round rim: flat in the middle, steep at the edge
        c = lightAt(at - n * bend * 90.0, true);
        c = mix(c, tint.rgb, cover * (1.0 - 0.45 * bend));
        float lit = dot(n, vec2(-0.45, -0.893)); // the light comes from above, a little from the left
        float shine = 0.16 + 0.84 * pow(max(lit, 0.0), 1.5) + 0.40 * pow(max(-lit, 0.0), 2.0);
        c = mix(c, vec3(1.0), rim * shine * (smoothstep(-1.7, -0.5, d) + 0.16 * bend));
        alpha = clamp(0.5 - d / max(fwidth(d), 1e-4), 0.0, 1.0);
    } else {
        c = mix(lightAt(at, cover > 0.0), tint.rgb, cover);
    }
    c += (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0; // no bands in the dark tones
    fragColor = vec4(c, 1.0) * alpha * qt_Opacity;
}
