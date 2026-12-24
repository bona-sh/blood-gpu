// draw: 6 2
// target: rgba32float
// target: rgba32uint

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) @interpolate(flat) id: u32,
    @location(1) @interpolate(flat, first) corner: vec3<i32>,
    @location(2) @interpolate(flat, either) same: vec2<u32>,
    @location(5) @interpolate(flat) shade: vec2<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32, @builtin(instance_index) n: u32) -> Varyings {
    var corners = array<vec2<f32>, 6>(
        vec2(-1.0, -1.0), vec2(0.0, -1.0), vec2(-1.0, 1.0), vec2(0.0, -1.0), vec2(0.0, 1.0), vec2(-1.0, 1.0),
    );
    var v: Varyings;
    v.position = vec4(corners[i] + vec2(f32(n), 0.0), 0.0, 1.0);
    v.id = i + n * 100u;
    v.corner = vec3<i32>(vec3(i, n, i * n)) - 3;
    v.same = vec2(n, i / 3u);
    v.shade = vec2(f32(i) * 0.5, f32(n));
    return v;
}

struct Targets {
    @location(0) color: vec4<f32>,
    @location(1) ids: vec4<u32>,
}

@fragment
fn fs(v: Varyings) -> Targets {
    return Targets(vec4(v.shade, vec2<f32>(v.corner.xy)), vec4(v.id, v.same, bitcast<u32>(v.corner.z)));
}
