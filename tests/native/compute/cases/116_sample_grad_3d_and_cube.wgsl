// texture: 0 3d rgba8unorm 16x16x16 mips=5
// texture: 1 cube rgba8unorm 16x16x6 mips=5
// texture: 2 cube_array rgba8unorm 16x16x12 mips=5
// sampler: 3 linear repeat
// naga 29 writes gradient2d for 3D and cube textures, which Metal refuses.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var solid: texture_3d<f32>;
@group(1) @binding(1) var cube: texture_cube<f32>;
@group(1) @binding(2) var cubes: texture_cube_array<f32>;
@group(1) @binding(3) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 5u; i++) {
        let p = vec3<f32>(number(160u + i), number(166u - i), 0.7) * 0.31;
        let dx = vec3(f32(1u << i) / 32.0, 0.0, 0.0);
        put(textureSampleGrad(solid, s, p, dx, dx.yxy));
        put(textureSampleGrad(solid, s, p, dx, dx.yyx, vec3(1, 2, -3)));
        put(textureSampleGrad(cube, s, vec3(p.xy * 0.1, 1.0), dx, dx.yxy));
        put(textureSampleGrad(cubes, s, vec3(1.0, p.xy * 0.1), i & 1u, dx.yxy, dx.yyx));
    }
}
