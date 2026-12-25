// draw: 3
// 293 in a fragment shader. Only one pixel runs the loop.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i & 2u) * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {
    if all(vec2u(at.xy) == vec2u(5u, 7u)) {
        for (var i = 0u; i < (out[4] & 7u) + 2u; i++) { out[i + 3u] = 5u; }
    }
    return vec4f(1.0);
}
