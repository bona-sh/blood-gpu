// override: N=5
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

override N: u32 = 2u;

var<workgroup> line: array<i32, N>;

fn fill(by: i32) {
    let p = &line;
    for (var i = 0u; i < N; i++) { (*p)[i] = by * i32(i) - 3; }
}

fn sum() -> i32 {
    let p = &line;
    var total = 0;
    for (var i = 0u; i < N; i++) { total += p[i]; }
    return total;
}

@compute @workgroup_size(1)
fn main() {
    output[0] = bitcast<u32>(line[N - 1u]);
    fill(7);
    output[1] = bitcast<u32>(sum());
    let last = &line[N - 1u];
    *last += 1000;
    output[2] = bitcast<u32>(sum());
}
