// The numerators of 301, not written as such: Apple's compiler finds them in variables, arguments and loops.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> kept: u32 = 0xfffffff9u;

fn remainder(a: u32, n: u32) -> u32 {
    return a % n;
}

fn below_zero(a: u32) -> u32 {
    return 0u - a;
}

fn fill(p: ptr<function, u32>) {
    *p = ~3u;
}

// Writes outside of its 9 numbers when the remainder is wrong.
fn mark(at: u32, x: u32, n: u32) {
    out[at + x % n] = x / n;
}

@compute @workgroup_size(1)
fn main() {
    let n = inp[73];
    var a = 6u;
    a = ~a;
    out[0] = a % n;
    out[1] = a / n;
    out[2] = remainder(0xfffffffcu, n);
    out[3] = remainder(below_zero(4u), n);
    out[4] = kept % n;
    var v = vec3<u32>(1u, 2u, 3u);
    v = ~v;
    let w = v % vec3<u32>(n, n + 1u, n + 2u);
    out[5] = w.x;
    out[6] = w.y;
    out[7] = w.z;
    var s = -7;
    out[8] = u32(s) % n;
    out[9] = u32(s % i32(n));
    var zero: u32;
    zero = ~zero;
    out[10] = zero / n;
    a = 0x3fffffffu;
    out[11] = (a << 2u) % n;
    a = inp[2];
    out[12] = a / n;
    a = 4294967290u;
    out[12] ^= a % n;
    fill(&a);
    out[13] = a % n;
    out[14] = ~2u;
    out[15] = out[14] % n;
    for (var i = 0u; i < 1u; i++) {
        mark(16u, ~i << 2u, n);
    }
    for (var i = 0u; i < 8u; i++) {
        out[32u + i] = ~i / n;
        out[40u + i] = (0u - i) % n;
        out[48u + i] = (i - 5u) / (n + i);
        out[56u + i] = (i + 4294967200u) % (n + i);
        out[64u + i] = u32(3 - i32(i)) % n;
    }
}
