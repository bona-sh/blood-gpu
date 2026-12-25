@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    var x = 100u;
    var acc = 0u;
    for (var i = 0u; i < 3u; i++) {
        var x: u32;
        x += i + 1u;
        {
            var x = 50u;
            acc += x;
        }
        acc += x;
    }
    put(x);
    put(acc);
}
