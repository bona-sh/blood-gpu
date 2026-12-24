// Non-short-circuit boolean & and | (scalar and vector) MUST evaluate both operands
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> eval_count: u32 = 0u;
var<private> eval_hash: u32 = 1u;

fn b_side(tag: u32, v: u32) -> bool {
    eval_count += 1u;
    eval_hash = eval_hash * 31u + tag;
    return v != 0u;
}

fn vb_side(tag: u32, mask: u32) -> vec4<bool> {
    eval_count += 1u;
    eval_hash = eval_hash * 31u + tag;
    return vec4<bool>((mask & 1u) != 0u, (mask & 2u) != 0u, (mask & 4u) != 0u, (mask & 8u) != 0u);
}

@compute @workgroup_size(1)
fn main() {
    let f = inp[0];
    let t = inp[1];
    var k: u32 = 0u;

    // Scalar & and | must evaluate RHS even when LHS is false/true
    let a = b_side(1u, f) & b_side(2u, t);
    out[k] = select(0u, 1u, a); k++;
    out[k] = eval_count; k++;
    out[k] = eval_hash; k++;

    let b = b_side(3u, t) | b_side(4u, f);
    out[k] = select(0u, 1u, b); k++;
    out[k] = eval_count; k++;
    out[k] = eval_hash; k++;

    // Vector & and | on vec4<bool>
    let va = vb_side(5u, 0xau) & vb_side(6u, 0xcu);
    let vb = vb_side(7u, 0x3u) | vb_side(8u, 0x5u);
    out[k] = (select(0u, 1u, va.x) | select(0u, 2u, va.y) | select(0u, 4u, va.z) | select(0u, 8u, va.w)); k++;
    out[k] = (select(0u, 1u, vb.x) | select(0u, 2u, vb.y) | select(0u, 4u, vb.z) | select(0u, 8u, vb.w)); k++;
    out[k] = eval_count; k++;
    out[k] = eval_hash; k++;
}
