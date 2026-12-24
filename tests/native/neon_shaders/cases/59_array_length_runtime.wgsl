// arrayLength on direct runtime-sized storage arrays (256 u32 input, 1024 u32 output)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let li = arrayLength(&inp);
    let lo = arrayLength(&out);
    out[0] = li;
    out[1] = lo;
    out[2] = li + lo;
    out[3] = lo / li;
    out[4] = inp[li - 1u];
    out[5] = inp[li - 2u];
    out[6] = inp[li >> 1u];
    out[lo - 1u] = 0xcafebabeu;
    out[7] = out[lo - 1u];
}
