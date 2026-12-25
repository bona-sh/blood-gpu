@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    var i = 0u;
    var total = 0u;
    loop {
        if (i >= 4u) { break; }
        continuing {
            var tmp: u32;
            tmp += i + 1u;
            total += tmp;
            i += 1u;
        }
    }
    put(total);
}
