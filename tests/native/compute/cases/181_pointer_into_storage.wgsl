struct Node {
    value: vec4<u32>,
    links: array<u32, 4>,
}

@group(0) @binding(1) var<storage, read_write> nodes: array<Node>;

fn link(at: u32, slot: u32, to: u32) -> u32 {
    let node = &nodes[at];
    let old = node.links[slot];
    node.links[slot] = to;
    return old;
}

fn write(at: u32, x: u32) {
    let v = &nodes[at].value;
    *v = vec4(x, x + 1u, x + 2u, x + 3u);
}

fn count() -> u32 { return arrayLength(&nodes); }

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        write(i, i * 10u);
        let node = &nodes[i];
        for (var s = 0u; s < 4u; s++) {
            (*node).value[s] += link(i, s, i + s + 1u) + link((i + 1u) % 6u, s, 50u + s);
        }
    }
    nodes[7].value.x = count();
}
