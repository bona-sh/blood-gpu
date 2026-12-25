// The loop writes the word that limits it. Apple's compiler reads such a word once, before the first thread starts, unless a fence stands in between.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;
@compute @workgroup_size(1) fn main() {
    for (var i = 0u; i < (out[4] & 7u) + 2u; i++) { out[i + 3u] = 5u; }
}
