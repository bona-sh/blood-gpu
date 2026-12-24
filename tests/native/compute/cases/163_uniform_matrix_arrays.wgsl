@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Pose {
    turn: mat3x3<f32>,
    move_by: vec3<f32>,
    size: f32,
}

struct Set {
    @align(16) small: array<Wrapped, 3>,
    poses: array<Pose, 2>,
}

struct Wrapped {
    @size(32) m: mat3x2<f32>,
}

@group(0) @binding(2) var<uniform> u: Set;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 3u; i++) {
        let column = input[64u + i];
        put(vec4(u.small[i].m[column], u.small[2u - i].m[2]));
    }
    for (var i = 0u; i < 2u; i++) {
        put(vec4(u.poses[i].turn * vec3(1.0, 0.5, 2.0) + u.poses[i].move_by, u.poses[i].size));
        put(vec4(u.poses[i].turn[input[66]], u.poses[1u - i].turn[1][input[65u + i]]));
    }
}
