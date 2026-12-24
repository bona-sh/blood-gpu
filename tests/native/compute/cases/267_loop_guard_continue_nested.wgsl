@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    var total = 0u;
    for (var i = 0u; i < 8u; i++) {
        if ((i & 1u) == 1u) { continue; }
        for (var j = 0u; j < 6u; j++) {
            switch j {
                case 1u, 3u: { continue; }
                case 5u: { break; }
                default: { total += i * 10u + j; }
            }
        }
    }
    put(total);
}
