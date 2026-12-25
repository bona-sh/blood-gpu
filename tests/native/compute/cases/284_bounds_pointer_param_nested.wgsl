@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn read_arr(p: ptr<function, array<array<u32, 3>, 2>>, i: u32, j: i32) -> u32 {
    return (*p)[i][j];
}
var<private> pm: mat3x3<f32> = mat3x3(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0);
fn read_mat(p: ptr<private, mat3x3<f32>>, c: u32, r: i32) -> f32 {
    return (*p)[c][r];
}

@compute @workgroup_size(1)
fn main() {
    var a = array<array<u32, 3>, 2>(array(1u, 2u, 3u), array(4u, 5u, 6u));
    let big = input[2];
    let neg = bitcast<i32>(input[2]);
    put(read_arr(&a, big, neg));
    putf(read_mat(&pm, big, neg));
}
