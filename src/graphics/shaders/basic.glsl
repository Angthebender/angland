@block clip
// Up to four nested rounded clips; slots past clip_count are stale.
layout(binding = 5) uniform clip_uniform {
    vec4 clip_rects[4]; // center.xy, half_size.xy
    vec4 clip_radii;
    int  clip_count;
};

float clip_coverage(vec2 pos) {
    // Derivatives are taken before the uniform-dependent loop.
    float px = 0.5 * max(fwidth(pos.x), fwidth(pos.y));
    float coverage = 1.0;
    for (int i = 0; i < 4; ++i) {
        if (i >= clip_count)
            break;
        float r = clip_radii[i];
        vec2  q = abs(pos - clip_rects[i].xy) - clip_rects[i].zw + r;
        float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        coverage *= 1.0 - smoothstep(-px, px, dist);
    }
    return coverage;
}
@end

@vs rect_vs
in vec2 position;
in vec4 color;
out vec4 frag_color;
out vec2 Position;

layout(binding = 0) uniform rect_proj_uniform { 
    mat4 proj;
};

void main() {
    gl_Position = proj * vec4(vec2(position), 0.0, 1.0);
    frag_color = color;
    Position = vec2(position);
}
@end

@fs rect_fs
in vec4 frag_color;
in vec2 Position;
out vec4 out_color;

layout(binding = 1) uniform rect_radius_uniform {
    vec2 center;
    vec2 half_size;
    float radius;
    float light;      // strength of the edge light, 0 for a flat fill
    float light_edge; // thickness of the bright line
    float light_glow; // how far it bleeds inwards
    // A second shape that flows together with the first, as in src/utils/liquid.hpp.
    vec2 other_center;
    vec2 other_half_size;
    float other_radius;
    float blend;      // how far the two reach for each other; below 0 there is no second shape
};

@include_block clip

float box(vec2 pos, vec2 size, float r) {
    vec2 q = abs(pos) - size + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// Lit from the top left: brightest in that corner, an echo in the opposite one, nothing in the other two.
float light_at(vec2 pos, vec2 size) {
    float diagonal = -0.5 * (pos.x / size.x + pos.y / size.y);
    return smoothstep(0.05, 1.0, diagonal) + 0.55 * smoothstep(0.05, 1.0, -diagonal);
}

void main() {
    vec2 local_pos = Position - center;
    float dist = box(local_pos, half_size, radius);
    float share = 0.0;  // of the second shape
    float slope = 1.0;
    if (blend >= 0.0) {
        float other = box(Position - other_center, other_half_size, other_radius);
        float k = max(blend, 1e-3);
        float h = max(k - abs(dist - other), 0.0) / k;
        share = dist < other ? 0.5 * h * h : 1.0 - 0.5 * h * h;
        dist = min(dist, other) - 0.25 * k * h * h;
        // Between the two the distance grows slower than the way; without this the light would fill the neck.
        slope = clamp(length(vec2(dFdx(dist), dFdy(dist))) / max(fwidth(Position.x), 1e-4), 0.05, 1.0);
    }
    float px = fwidth(dist) * 0.5;
    if (blend >= 0.0)
        px = max(px, 1e-4);
    float alpha = (1.0 - smoothstep(-px, px, dist)) * clip_coverage(Position);
    vec4 color = frag_color;
    if (light > 0.0) {
        float lit = light_at(local_pos, half_size);
        if (blend >= 0.0)
            lit = mix(lit, light_at(Position - other_center, other_half_size), share);
        float depth = max(-dist, 0.0) / slope;
        float soft = px / slope;
        float line = 1.0 - smoothstep(light_edge - soft, light_edge + soft, depth);
        float shine = light * lit * max(line, 0.22 * exp(-depth / light_glow));
        // White laid over the fill.
        float a = shine + color.a * (1.0 - shine);
        color = vec4((vec3(shine) + color.rgb * color.a * (1.0 - shine)) / max(a, 1e-4), a);
    }
    out_color = vec4(color.rgb, color.a * alpha);
}
@end

@program rectangle rect_vs rect_fs

@vs img_vs
in vec2 position;
in vec2 coord;

out vec2 Position;
out vec2 uv;

layout(binding = 2) uniform img_proj {
    mat4 proj;
};

void main() {
    uv = coord;
    gl_Position = proj * vec4(vec2(position),0.0,1.0);
    Position = vec2(position);
}
@end

@fs img_fs
precision mediump float;

in vec2 Position;
in vec2 uv;

layout(binding = 0) uniform texture2D tex;
layout(binding = 0) uniform sampler smp;

layout(binding = 3) uniform img_radius_uniform {
    vec2 center;
    vec2 half_size;
    float radius;
};

layout(binding = 4) uniform img_params {
    vec4 tint;
    vec4 tint_to;
    vec4 line; // gradient start xy, end zw
    float is_mask;
};

@include_block clip

out vec4 frag_color;

void main() {
    vec2 local_pos = Position - center;
    vec2 q = abs(local_pos) - half_size + radius;
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    float px = fwidth(dist) * 0.5;
    float alpha = (1.0 - smoothstep(-px, px, dist)) * clip_coverage(Position);
    vec4 color = texture(sampler2D(tex, smp), uv);
    if (is_mask > 0.5)
        color = vec4(1.0, 1.0, 1.0, color.r);
    vec2 dir = line.zw - line.xy;
    float t = clamp(dot(Position - line.xy, dir) / max(dot(dir, dir), 1e-6), 0.0, 1.0);
    vec4 shade = mix(tint, tint_to, t);
    frag_color = vec4(color.rgb * shade.rgb, color.a * shade.a * alpha);
}
@end

@program image img_vs img_fs

@fs text_fs
precision mediump float;

in vec2 Position;
in vec2 uv;

layout(binding = 0) uniform texture2D tex;
layout(binding = 0) uniform sampler smp;
layout(binding = 0) uniform text_params {
    vec4 color;
};

@include_block clip

out vec4 frag_color;

void main() {
    float coverage = texture(sampler2D(tex, smp), uv).r;
    frag_color = vec4(color.rgb, color.a * coverage * clip_coverage(Position));
}
@end

@program text img_vs text_fs


@vs ring_vs
in vec2 position;

out vec2 Position;

layout(binding = 2) uniform img_proj {
    mat4 proj;
};

void main() {
    gl_Position = proj * vec4(position, 0.0, 1.0);
    Position = position;
}
@end

@fs ring_fs
in vec2 Position;

layout(binding = 0) uniform ring_params {
    vec4 color;
    vec4 track;
    vec4 geometry; // center.xy, radius of the stroke's centerline, half thickness
    vec4 arc;      // x: progress in [0, 1]
};

@include_block clip

out vec4 frag_color;

const float TAU = 6.28318530718;

float coverage(float dist) {
    float px = max(fwidth(dist) * 0.5, 1e-4);
    return 1.0 - smoothstep(-px, px, dist);
}

void main() {
    vec2  p      = Position - geometry.xy;
    float radius = geometry.z;
    float half_t = geometry.w;
    float ring   = abs(length(p) - radius) - half_t;

    // Clockwise from 12 o'clock in y-down screen space.
    float angle = atan(p.x, -p.y);
    if (angle < 0.0)
        angle += TAU;

    float progress = arc.x;
    float arc_dist = 1e4;
    if (progress >= 1.0) {
        arc_dist = ring;
    } else if (progress > 0.0) {
        float end = progress * TAU;
        if (angle <= end) {
            arc_dist = ring;
        } else {
            // Round caps: past the end, distance falls back to the two cap discs.
            vec2 start_cap = vec2(0.0, -radius);
            vec2 end_cap   = radius * vec2(sin(end), -cos(end));
            arc_dist = min(length(p - start_cap), length(p - end_cap)) - half_t;
        }
    }

    float a_arc   = coverage(arc_dist) * color.a;
    float a_track = coverage(ring) * track.a;
    float alpha   = a_arc + a_track * (1.0 - a_arc);
    vec3  rgb     = alpha > 0.0 ? (color.rgb * a_arc + track.rgb * a_track * (1.0 - a_arc)) / alpha : vec3(0.0);
    frag_color = vec4(rgb, alpha * clip_coverage(Position));
}
@end

@program ring ring_vs ring_fs
