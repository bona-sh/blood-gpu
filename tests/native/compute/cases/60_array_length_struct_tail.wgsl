// arrayLength on trailing runtime-sized arrays inside structs with headers and non-4-byte strides
struct InStruct {
    hdr_a: u32,
    hdr_b: u32,
    // vec3<u32> has align 16, size 12, array stride 16 -> offset 16; (1024 - 16) / 16 = 63
    items: array<vec3<u32>>,
};

struct OutItem {
    a: u32,
    b: u32,
    c: u32,
};

struct OutStruct {
    hdr: array<u32, 8>, // 32 bytes
    // OutItem has stride 12 -> (4096 - 32) / 12 = 338
    tail: array<OutItem>,
};

@group(0) @binding(0) var<storage, read> inp: InStruct;
@group(0) @binding(1) var<storage, read_write> out: OutStruct;

@compute @workgroup_size(1)
fn main() {
    let n_in = arrayLength(&inp.items);
    let n_out = arrayLength(&out.tail);

    out.hdr[0] = inp.hdr_a;
    out.hdr[1] = inp.hdr_b;
    out.hdr[2] = n_in;
    out.hdr[3] = n_out;
    out.hdr[4] = inp.items[0].x;
    out.hdr[5] = inp.items[0].y;
    out.hdr[6] = inp.items[n_in - 1u].x;
    out.hdr[7] = inp.items[n_in - 1u].z;

    out.tail[0] = OutItem(n_in, n_out, inp.items[1].y);
    out.tail[n_out - 1u] = OutItem(0x1111u, 0x2222u, 0x3333u);
}
