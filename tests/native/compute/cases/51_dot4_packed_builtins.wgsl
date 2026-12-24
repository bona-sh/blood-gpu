// dot4U8Packed and dot4I8Packed built-ins with edge byte patterns
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let a = array<u32, 8>(
        inp[0],          // 0x00000000
        inp[2],          // 0xffffffff
        0x7f7f7f7fu,     // +127 x4
        0x80808080u,     // -128 x4 (signed) / 128 x4 (unsigned)
        inp[20],         // 0x12345678
        inp[21],         // 0xdeadbeef
        inp[28],         // 0x01020304
        inp[192],
    );
    let b = array<u32, 4>(
        0x01010101u,
        0xff01807fu,
        inp[23],         // 0xaaaaaaaa
        inp[193],
    );

    var k: u32 = 0u;
    for (var i = 0u; i < 8u; i++) {
        for (var j = 0u; j < 4u; j++) {
            out[k] = dot4U8Packed(a[i], b[j]); k++;
            out[k] = bitcast<u32>(dot4I8Packed(a[i], b[j])); k++;
        }
    }
}
