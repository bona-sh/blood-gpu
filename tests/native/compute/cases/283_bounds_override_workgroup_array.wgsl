// override: N=5
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
override N: u32 = 3u;
var<workgroup> wg: array<u32, N>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < N; i++) { wg[i] = 100u + i; }
    let oob = input[13]; // 32
    let neg = bitcast<i32>(input[2]); // -1
    output[0] = wg[oob];
    output[1] = wg[neg];
    wg[oob] = 777u;
    output[2] = wg[N - 1u];
}
