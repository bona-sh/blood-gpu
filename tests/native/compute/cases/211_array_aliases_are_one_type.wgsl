// naga 29 takes arrays of two aliases of one type for different types.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

alias A = array<u32, 3>;
alias B = array<u32, 3>;
alias C = array<A, 2>;
alias D = array<B, 2>;

struct Pair {
    a: A,
    d: D,
}

fn pick(c: C, i: u32) -> B { return c[i]; }

@compute @workgroup_size(1)
fn main() {
    var a = A(1u, 2u, 3u);
    var b: B;
    b = a;
    b[1] += input[70];
    var c = C(a, b);
    var d: D = c;
    d[0] = b;
    c = d;
    let pair = Pair(pick(c, 0u), d);
    let list = array<B, 2>(pair.a, pick(pair.d, 1u));
    for (var i = 0u; i < 3u; i++) {
        put(list[0][i]);
        put(list[1][i]);
    }
}
