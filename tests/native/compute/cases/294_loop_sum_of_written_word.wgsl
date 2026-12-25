// The loop writes the word that it adds. Apple's compiler reads such a word once, before the first thread starts, unless a fence stands in between.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;
@compute @workgroup_size(1) fn main() {
    var a = 0u;
    for (var i = 0u; i < 16u; i++) {
        out[i] = 255u + out[2];
        a += out[2];
    }
    out[20] = a;
}
