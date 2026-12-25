// Valid WGSL identifiers that are Metal or C++ keywords / types / alt-tokens
struct MetalWords {
    thread: u32,
    device: u32,
    constant: u32,
    threadgroup: u32,
    kernel: u32,
    metal: u32,
    half: u32,
    float: u32,
    double: u32,
    int: u32,
    uint: u32,
    short: u32,
    long: u32,
    char: u32,
    unsigned: u32,
    signed: u32,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn void(and: u32, or: u32, not: u32, xor: u32) -> u32 {
    let bitand = and & or;
    let bitor = or | not;
    let compl = ~xor;
    let and_eq = bitand + bitor;
    let or_eq = compl ^ xor;
    let xor_eq = and_eq + (or_eq & 0xffffu);
    let not_eq = xor_eq + 1u;
    return not_eq;
}

fn float4(int2: u32, uint4: u32, half2: u32) -> u32 {
    let packed_float3 = int2 * 3u;
    let stage_in = uint4 + 5u;
    let buffer = half2 * 7u;
    let sampler = packed_float3 + stage_in + buffer;
    return sampler;
}

@compute @workgroup_size(1)
fn main() {
    var w: MetalWords;
    w.thread = inp[65u] + 10u;
    w.device = inp[66u] + 20u;
    w.constant = inp[67u] + 30u;
    w.threadgroup = inp[68u] + 40u;
    w.kernel = inp[69u] + 50u;
    w.metal = inp[70u] + 60u;
    w.half = inp[71u] + 70u;
    w.float = inp[72u] + 80u;
    w.double = inp[73u] + 90u;
    w.int = inp[74u] + 100u;
    w.uint = inp[75u] + 110u;
    w.short = inp[76u] + 120u;
    w.long = inp[77u] + 130u;
    w.char = inp[78u] + 140u;
    w.unsigned = inp[79u] + 150u;
    w.signed = inp[80u] + 160u;

    let size_t = void(w.thread, w.device, w.constant, w.threadgroup);
    let clz = float4(w.kernel, w.metal, w.half);
    let popcount = w.float + w.double + w.int + w.uint + w.short + w.long + w.char + w.unsigned + w.signed;

    out[0] = size_t;
    out[1] = clz;
    out[2] = popcount;
    out[3] = size_t ^ clz ^ popcount;
}
