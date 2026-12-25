struct Padded {
    a: u32,
    @align(16) b: u32,
}
@group(0) @binding(0) var<storage, read> src: array<Padded>;
@group(0) @binding(1) var<storage, read_write> dst: array<Padded>;

@compute @workgroup_size(1)
fn main() {
    let to = 1u;
    let stored = 2u;
    let i = 3u;
    let to_1 = 4u;
    let stored_1 = 5u;
    let i_1 = 6u;
    dst[0] = Padded(src[0].a + to + stored + i, src[0].b + to_1 + stored_1 + i_1);
}
