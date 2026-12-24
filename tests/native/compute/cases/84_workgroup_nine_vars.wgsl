// 9 non-atomic workgroup variables (probing per-variable workgroup slot limit)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> w0: u32;
var<workgroup> w1: u32;
var<workgroup> w2: u32;
var<workgroup> w3: u32;
var<workgroup> w4: u32;
var<workgroup> w5: u32;
var<workgroup> w6: u32;
var<workgroup> w7: u32;
var<workgroup> w8: u32;

@compute @workgroup_size(1)
fn main() {
    w0 = inp[64] + 1u;
    w1 = inp[65] + 2u;
    w2 = inp[66] + 3u;
    w3 = inp[67] + 4u;
    w4 = inp[68] + 5u;
    w5 = inp[69] + 6u;
    w6 = inp[70] + 7u;
    w7 = inp[71] + 8u;
    w8 = inp[72] + 9u;
    workgroupBarrier();
    out[0] = w0 + w1 + w2 + w3 + w4 + w5 + w6 + w7 + w8;
    out[1] = w8;
}
