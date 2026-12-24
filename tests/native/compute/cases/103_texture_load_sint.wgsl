// texture: 0 2d r8sint 4x4x1
// texture: 1 2d rgba8sint 4x4x1
// texture: 2 2d rgba16sint 4x4x1
// texture: 3 2d r32sint 4x4x1
// texture: 4 2d rg32sint 4x4x1
// texture: 5 2d rgba32sint 4x4x1
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var t0: texture_2d<i32>;
@group(1) @binding(1) var t1: texture_2d<i32>;
@group(1) @binding(2) var t2: texture_2d<i32>;
@group(1) @binding(3) var t3: texture_2d<i32>;
@group(1) @binding(4) var t4: texture_2d<i32>;
@group(1) @binding(5) var t5: texture_2d<i32>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0; i < 4; i++) {
        let at = vec2<i32>(i, i);
        put(bitcast<vec4<u32>>(textureLoad(t0, at, 0)));
        put(bitcast<vec4<u32>>(textureLoad(t1, at, 0)));
        put(bitcast<vec4<u32>>(textureLoad(t2, at, 0)));
        put(bitcast<vec4<u32>>(textureLoad(t3, at, 0)));
        put(bitcast<vec4<u32>>(textureLoad(t4, at, 0)));
        put(bitcast<vec4<u32>>(textureLoad(t5, at, 0).wzyx));
    }
}
