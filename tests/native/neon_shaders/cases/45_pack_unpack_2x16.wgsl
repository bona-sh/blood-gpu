// pack2x16snorm, pack2x16unorm, pack2x16float, unpack2x16snorm, unpack2x16unorm, unpack2x16float
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[i]);
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    let pairs = array<vec2<f32>, 4>(
        vec2<f32>(rf(32u), rf(34u)), // 0.0, 1.0
        vec2<f32>(rf(35u), rf(38u)), // -1.0, 0.5
        vec2<f32>(rf(36u), rf(37u)), // 2.0, -2.0 (clamp for snorm/unorm, exact for float)
        vec2<f32>(rf(50u), rf(51u)), // 12.5, -3.75
    );

    for (var i = 0u; i < 4u; i++) {
        let p = pairs[i];
        let ps = pack2x16snorm(p);
        let pu = pack2x16unorm(p);
        let pf = pack2x16float(p);
        out[k] = ps; k++;
        out[k] = pu; k++;
        out[k] = pf; k++;

        let uf = unpack2x16float(pf);
        out[k] = bitcast<u32>(i32(uf.x * 16.0)); k++;
        out[k] = bitcast<u32>(i32(uf.y * 16.0)); k++;
    }

    // Unpack known 16-bit patterns
    let pats = array<u32, 3>(0x7fff8000u, 0xffff0000u, 0x4000c000u);
    for (var i = 0u; i < 3u; i++) {
        let us = unpack2x16snorm(pats[i]);
        let uu = unpack2x16unorm(pats[i]);
        out[k] = bitcast<u32>(i32(round(us.x * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(us.y * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.x * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.y * 1000.0))); k++;
    }
}
