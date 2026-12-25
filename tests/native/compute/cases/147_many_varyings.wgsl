// draw: 3
// target: rgba32float
// target: rgba32float

struct Varyings {
    @location(15) p: vec4<f32>,
    @location(0) a: f32,
    @location(1) b: vec2<f32>,
    @location(2) c: vec3<f32>,
    @location(3) d: vec4<f32>,
    @location(7) e: f32,
    @location(8) @interpolate(flat) f: vec4<i32>,
    @location(9) @interpolate(flat) g: u32,
    @builtin(position) position: vec4<f32>,
    @location(12) h: vec3<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 2.0;
    var v: Varyings;
    v.position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    v.a = uv.x;
    v.b = uv.yx * 2.0;
    v.c = vec3(uv, uv.x * 3.0);
    v.d = vec4(uv, -uv);
    v.e = uv.y * 5.0;
    v.f = vec4(-1, 2, -3, 4);
    v.g = 0xfffffff0u;
    v.h = vec3(1.0, uv);
    v.p = vec4(uv, 0.5, 0.25);
    return v;
}

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}

@fragment
fn fs(v: Varyings) -> Targets {
    return Targets(
        vec4(v.a + v.b.x, v.c.z + v.d.w, v.e + f32(v.f.z), f32(v.g >> 4u)),
        vec4(v.h.yz, v.p.zw) + v.position.xyxy * vec4(v.p.xy, 0.0, 0.0),
    );
}
