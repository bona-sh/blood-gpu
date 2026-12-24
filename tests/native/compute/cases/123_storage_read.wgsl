// texture: 0 2d r32uint 4x4x1 read
// texture: 1 2d_array r32float 4x4x3 read
// texture: 2 3d r32sint 4x4x4 read
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var a: texture_storage_2d<r32uint, read>;
@group(1) @binding(1) var b: texture_storage_2d_array<r32float, read>;
@group(1) @binding(2) var c: texture_storage_3d<r32sint, read>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0; i < 4; i++) {
        put(textureLoad(a, vec2(i, 3 - i)));
        put(bitcast<vec4<u32>>(textureLoad(b, vec2(i, 1), i % 3)));
        put(bitcast<vec4<u32>>(textureLoad(c, vec3(i, 2, 3 - i))));
    }
    put(vec4(textureDimensions(b), textureNumLayers(b), textureDimensions(c).z));
}
