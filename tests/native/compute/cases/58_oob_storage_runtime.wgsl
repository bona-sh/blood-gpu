// Out-of-range reads and writes on runtime-sized storage arrays (clamped by official library)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let idx_256 = inp[31] >> 8u;        // 256 (exact end of inp)
    let idx_big = inp[31];              // 65536
    let idx_max = inp[2];               // 0xffffffff
    let idx_neg = bitcast<i32>(inp[2]); // -1
    let idx_min = bitcast<i32>(inp[3]); // INT_MIN

    // Out-of-range reads on inp (len 256 -> last valid is inp[255])
    out[0] = inp[255];
    out[1] = inp[idx_256];
    out[2] = inp[idx_big];
    out[3] = inp[idx_max];
    out[4] = inp[idx_neg];
    out[5] = inp[idx_min];

    // Out-of-range writes on out (len 1024 -> last valid is out[1023])
    out[1023] = 0x11111111u;
    out[6] = out[1023];
    out[idx_big] = 0x22222222u;
    out[7] = out[1023];
    out[idx_max] = 0x33333333u;
    out[8] = out[1023];

    // Out-of-range reads on out
    out[9] = out[idx_big];
    out[10] = out[idx_neg];
}
