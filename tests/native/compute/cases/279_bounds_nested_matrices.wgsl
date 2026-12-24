@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    let neg = bitcast<i32>(input[2]);
    let big = input[2];
    var m = mat3x4<f32>(
        vec4(1.0, 2.0, 3.0, 4.0),
        vec4(5.0, 6.0, 7.0, 8.0),
        vec4(9.0, 10.0, 11.0, 12.0),
    );
    // pointer reads
    putf(m[big][big]);
    putf(m[neg][neg]);
    putf(m[1][big]);
    putf(m[big][0]);
    // pointer write OOB (clamps to last col/row)
    m[big][big] = 99.0f;
    putf(m[2][3]);
    // value reads
    let mv = m;
    putf(mv[big][big]);
    putf(mv[neg][1]);
}
