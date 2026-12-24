@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    var i = input[0];
    var sum = 0u;
    loop {
        let step = i + 1u;
        i += 100u; // mutate i AFTER binding let step!
        sum += step;
        continuing {
            i = step;
            break if step >= 5u;
        }
    }
    put(i);
    put(sum);
}
