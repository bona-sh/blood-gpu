@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct Packed {
    v: vec3<f32>,
    w: f32,
}

fn use_packed(s: Packed, i: u32) -> vec4<f32> {
    let d = dot(s.v, s.v);
    let c = cross(s.v, vec3<f32>(0.0, 1.0, 0.0));
    let sum = s.v + c;
    let scaled = s.v * 2.0f;
    let eq = select(sum, scaled, s.v == vec3<f32>(1.0, 2.0, 3.0));
    let v4 = vec4<f32>(s.v, s.w);
    return vec4<f32>(d, eq.x + s.v[i], v4.z, length(s.v));
}

@compute @workgroup_size(1)
fn main() {
    let s = Packed(vec3<f32>(bitcast<f32>(input[34]), bitcast<f32>(input[36]), bitcast<f32>(input[44])), 4.0f);
    let r = use_packed(s, input[1]);
    putf(r.x); putf(r.y); putf(r.z); putf(r.w);
}
