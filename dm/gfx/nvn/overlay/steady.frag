#version 450
// Steady picture (DM_STEADY, ☰ → Display → Steady picture): scale.frag (the upscaler, Edge smoothing and the colour, unchanged) with a flicker guard in front.
// Flicker here is a spot of the picture that swaps between two looks every frame (a buffer read before it is written, a shadow or a light that alternates, a
//   texture that is there on one frame and missing on the next). The guard compares each pixel of the game frame with the three frames before it (h1 the last,
//   h2, h3, the same size as the frame, nvn_vk.c / nr_scale.c steady_*): where this frame is far from the last one but close to the one before it, and the last one
//   is close to the one before it in turn (A, B, A, B), the spot is flickering and the pixel shows the average of this frame and the last one instead, the same
//   colour on every frame. Motion and ordinary changes do not follow that pattern and are left alone; so is a single wrong frame (it is shown once, as before:
//   holding it back would cost a frame of delay). With COUNT (the GPU stores from fragment shaders) one pixel in 64 that the guard steadies counts in an 8 x 8 grid
//   of the picture, for the log (nvn_vk.c steady_log: how much of the picture flickers, and where)
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;
layout(set = 0, binding = 0) uniform sampler2D s;
layout(set = 0, binding = 1) uniform sampler2D h1;
layout(set = 0, binding = 2) uniform sampler2D h2;
layout(set = 0, binding = 3) uniform sampler2D h3;
#ifdef COUNT
layout(std430, set = 0, binding = 4) buffer C { uint tile[64]; } cnt;
#endif
layout(push_constant) uniform P { vec4 src; vec4 tex; vec4 box; vec4 rot; } p;   // (as scale.frag; rot.y: 1 when h1-h3 hold the three frames before this one)
vec3 grade(vec3 c, float m) {
    if (m < 0.5) return c;
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    if (m < 1.5) { float sat = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)); c = mix(vec3(l), c, 1.0 + 0.35 * (1.0 - sat)); c = (c - 0.5) * 1.06 + 0.5; }
    else { c = (c - 0.5) * 1.12 + 0.5; c = mix(vec3(l), c, 1.08); c *= vec3(1.02, 1.0, 0.97); }
    return clamp(c, 0.0, 1.0);
}
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
vec3 smooth_edges(vec3 c, vec2 t, float a) {
    float lnw = luma(texture(s, uv + vec2(-t.x, -t.y)).rgb), lne = luma(texture(s, uv + vec2(t.x, -t.y)).rgb);
    float lsw = luma(texture(s, uv + vec2(-t.x, t.y)).rgb), lse = luma(texture(s, uv + vec2(t.x, t.y)).rgb), lm = luma(c);
    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse))), lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    if (lmax - lmin < max(0.0312, lmax * 0.125)) return c;
    vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));
    float reduce = max((lnw + lne + lsw + lse) * 0.03125, 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), vec2(-8.0), vec2(8.0)) * t;
    vec3 ra = 0.5 * (texture(s, uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(s, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rb = ra * 0.5 + 0.25 * (texture(s, uv - dir * 0.5).rgb + texture(s, uv + dir * 0.5).rgb);
    float lb = luma(rb);
    return mix(c, lb < lmin || lb > lmax ? ra : rb, a);
}
float dist(vec3 a, vec3 b) { vec3 d = abs(a - b); return max(d.r, max(d.g, d.b)); }
void main() {
    vec2 t = p.tex.xy;
    vec3 c = texture(s, uv).rgb, r;
    if (p.tex.z < 0.0) r = smooth_edges(c, t, min(1.0, -p.tex.z));
    else {
        vec3 n = texture(s, uv + vec2(0.0, -t.y)).rgb, d = texture(s, uv + vec2(0.0, t.y)).rgb;
        vec3 e = texture(s, uv + vec2(t.x, 0.0)).rgb, w = texture(s, uv + vec2(-t.x, 0.0)).rgb;
        vec3 lo = min(c, min(min(n, d), min(e, w))), hi = max(c, max(max(n, d), max(e, w)));
        vec3 room = clamp(min(lo, 1.0 - hi) / max(hi, vec3(1.0 / 1024.0)), 0.0, 1.0);
        vec3 k = sqrt(room) * p.tex.z;
        r = clamp(c + k * (4.0 * c - n - d - e - w) * 0.25, lo, hi);
    }
    if (p.rot.y > 0.5) {
        vec3 a = texture(h1, uv).rgb, b = texture(h2, uv).rgb, z = texture(h3, uv).rgb;
        float jump = dist(c, a);   // this frame against the last one
        if (jump > 0.08 && dist(c, b) < jump * 0.35 && dist(a, z) < jump * 0.35) {   // A, B, A, B: flickering
            r = 0.5 * (c + a);
#ifdef COUNT
            ivec2 f = ivec2(gl_FragCoord.xy);
            if ((f.x & 7) == 0 && (f.y & 7) == 0) {
                vec2 q = (uv - p.src.xy) / (p.src.zw - p.src.xy);   // (0-1 across the picture as shown, flipped or not)
                ivec2 g = clamp(ivec2(q * 8.0), ivec2(0), ivec2(7));
                atomicAdd(cnt.tile[g.y * 8 + g.x], 1u);
            }
#endif
        }
    }
    o = vec4(grade(r, p.tex.w), 1.0);
}
