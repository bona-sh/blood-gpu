// Chained type aliases, abstract type inference, unary ops, and multi-function struct return graph
alias U = u32;
alias U4 = vec4<U>;
alias Mat2 = mat2x2<f32>;

struct Packet {
    header: U4,
    xf: Mat2,
    elems: array<U, 4>,
};
alias Pkt = Packet;
alias PktPtr = ptr<function, Pkt>;

@group(0) @binding(0) var<storage, read> inp: array<U>;
@group(0) @binding(1) var<storage, read_write> out: array<U>;

fn make_pkt(seed: U) -> Pkt {
    let abs_arr = array(10, 20, 30, 40); // abstract int array materialized on dynamic index
    let idx = seed & 3u;
    let picked = u32(abs_arr[idx]);
    return Pkt(
        U4(seed, picked, ~seed, seed ^ 0x5a5au),
        Mat2(vec2<f32>(1.0, 0.5), vec2<f32>(-0.5, 2.0)),
        array<U, 4>(picked, picked + 1u, picked + 2u, picked + 3u),
    );
}

fn transform_pkt(p: PktPtr, scale: f32) {
    (*p).xf = (*p).xf * scale;
    (*p).header.y += (*p).elems[2];
}

fn fold_pkt(p: Pkt) -> U {
    let v = p.xf * vec2<f32>(2.0, 4.0);
    let det_i = i32(determinant(p.xf) * 4.0);
    let b_eq = (p.header.x == p.header.y) != (p.elems[0] < p.elems[3]);
    return p.header.x + p.header.y + p.header.z + p.header.w
         + bitcast<U>(i32(v.x * 4.0)) + bitcast<U>(i32(v.y * 4.0))
         + bitcast<U>(det_i) + select(0u, 1000u, b_eq);
}

@compute @workgroup_size(1)
fn main() {
    var k: U = 0u;
    for (var i = 0u; i < 4u; i++) {
        var p = make_pkt(inp[64u + i] + 1u);
        transform_pkt(&p, 2.0);
        out[k] = fold_pkt(p); k++;
    }
    // Unary minus on i32 including -INT_MIN == INT_MIN (wrapping negation in WGSL!)
    let neg_min = -bitcast<i32>(inp[3]);
    let neg_one = -bitcast<i32>(inp[1]);
    let not_b = !(inp[0] != 0u);
    let inv_u = ~inp[22];
    out[k] = bitcast<U>(neg_min); k++;
    out[k] = bitcast<U>(neg_one); k++;
    out[k] = select(0u, 1u, not_b); k++;
    out[k] = inv_u; k++;
}
