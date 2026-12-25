// Local let-bound pointers capture dynamic index at creation time, not dereference time
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Node {
    v: array<u32, 4>,
    tag: u32,
};

@compute @workgroup_size(1)
fn main() {
    var arr = array<u32, 8>(10u, 20u, 30u, 40u, 50u, 60u, 70u, 80u);
    var idx: u32 = inp[65u]; // 1

    // p must remain bound to arr[1] even after idx is mutated to 5
    let p = &arr[idx];
    idx = 5u;
    let before_val = *p;
    *p = before_val + 777u;

    // Nested struct + array pointer capture
    var nodes: array<Node, 3>;
    for (var i = 0u; i < 3u; i++) {
        nodes[i].tag = (i + 1u) * 100u;
        for (var j = 0u; j < 4u; j++) {
            nodes[i].v[j] = i * 10u + j;
        }
    }
    var ni: u32 = inp[65u]; // 1
    var nj: u32 = inp[66u]; // 2
    let elem_ptr = &nodes[ni].v[nj];
    ni = 2u;
    nj = 0u;
    *elem_ptr += 500u;

    var k: u32 = 0u;
    out[k] = before_val; k++;
    out[k] = idx; k++;
    for (var i = 0u; i < 8u; i++) { out[k] = arr[i]; k++; }
    for (var i = 0u; i < 3u; i++) {
        for (var j = 0u; j < 4u; j++) {
            out[k] = nodes[i].v[j]; k++;
        }
    }
    out[k] = k;
}
