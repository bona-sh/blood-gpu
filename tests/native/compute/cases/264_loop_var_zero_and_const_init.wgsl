@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct S { a: u32, b: vec2<u32> }

@compute @workgroup_size(1)
fn main() {
    var sum_u = 0u;
    var sum_a = 0u;
    var sum_s = 0u;
    var sum_c = 0u;
    for (var i = 0u; i < 4u; i++) {
        var z: u32;
        z += i + 1u;
        sum_u += z;

        var arr: array<u32, 3>;
        arr[1] += i + 2u;
        sum_a += arr[1];

        var s: S;
        s.b.y += i + 3u;
        sum_s += s.b.y;

        if (i < 4u) {
            var c = 10u;
            c += i;
            sum_c += c;
        }
    }
    put(sum_u); put(sum_a); put(sum_s); put(sum_c);
}
