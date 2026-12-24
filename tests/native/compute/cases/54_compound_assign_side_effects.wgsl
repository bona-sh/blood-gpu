// Compound assignment with side-effecting LHS index and RHS: LHS index must evaluate ONCE
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Entry {
    v: vec4<u32>,
};

var<private> cursor: u32 = 0u;
var<private> trace: u32 = 1u;

fn next_slot(tag: u32) -> u32 {
    let cur = cursor;
    cursor += 1u;
    trace = trace * 19u + tag * 3u + cur;
    return cur & 7u;
}

fn rhs_val(tag: u32) -> u32 {
    trace = trace * 19u + tag * 5u + cursor;
    return cursor * 10u + tag;
}

@compute @workgroup_size(1)
fn main() {
    var a = array<u32, 8>(10u, 20u, 30u, 40u, 50u, 60u, 70u, 80u);

    // Each compound op must evaluate next_slot() EXACTLY ONCE
    a[next_slot(1u)] += rhs_val(1u);
    a[next_slot(2u)] -= 3u;
    a[next_slot(3u)] *= 2u;
    a[next_slot(4u)] |= 0x100u;
    a[next_slot(5u)] &= 0x3fu;
    a[next_slot(6u)] ^= rhs_val(6u);
    a[next_slot(7u)] <<= inp[1]; // << 1
    a[next_slot(8u)] >>= inp[1]; // >> 1

    // Nested struct + vector component compound assignment with side-effecting index
    var ents: array<Entry, 4>;
    for (var i = 0u; i < 4u; i++) {
        ents[i].v = vec4<u32>(i + 1u, i + 10u, i + 20u, i + 30u);
    }
    ents[next_slot(9u) & 3u].v[next_slot(10u) & 3u] += rhs_val(10u);

    // Matrix element compound assignment with side-effecting indices
    var m = mat2x2<f32>(vec2<f32>(1.0, 2.0), vec2<f32>(3.0, 4.0));
    m[next_slot(11u) & 1u][next_slot(12u) & 1u] += 10.5;

    var k: u32 = 0u;
    out[k] = cursor; k++;
    out[k] = trace; k++;
    for (var i = 0u; i < 8u; i++) { out[k] = a[i]; k++; }
    for (var i = 0u; i < 4u; i++) {
        out[k] = ents[i].v.x; k++; out[k] = ents[i].v.y; k++;
        out[k] = ents[i].v.z; k++; out[k] = ents[i].v.w; k++;
    }
    out[k] = bitcast<u32>(i32(m[0][0] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(m[0][1] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(m[1][0] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(m[1][1] * 4.0)); k++;
}
