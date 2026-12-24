// Struct layout with vec3<u32>, vec3<f32>, vec3<i32> and trailing scalar packing into padding
struct Vec3Pack {
    a: u32,          // offset 0
    v: vec3<u32>,    // offset 16 (align 16, size 12)
    tail: u32,       // offset 28 (packs into vec3's 4-byte trailing slot!)
    w: vec3<f32>,    // offset 32 (align 16, size 12)
    b: i32,          // offset 44
    u: vec3<i32>,    // offset 48 (align 16, size 12)
    // struct size rounds up to align 16 => 64 bytes
};

struct OutLayout {
    items: array<Vec3Pack, 4>,
    check: array<u32, 32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutLayout;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 4u; i++) {
        var p: Vec3Pack;
        p.a = 0x1000u + i;
        p.v = vec3<u32>(inp[64u + i], inp[68u + i], inp[72u + i]);
        p.tail = 0x2000u + i * 3u;
        p.w = vec3<f32>(f32(i) + 1.0, f32(i) * 2.0 + 0.5, -f32(i) - 0.25);
        p.b = -i32(i + 10u);
        p.u = vec3<i32>(i32(i) - 5, i32(i) * 3 - 2, -i32(i) * 7);
        out.items[i] = p;
    }

    // Mutate only scalar fields that sit inside vec3 trailing padding
    out.items[1].tail = 0xdead0001u;
    out.items[2].b = -999;
    out.items[3].v.y = 0xbeef0003u;

    // Read back everything into check array
    var k: u32 = 0u;
    for (var i = 0u; i < 4u; i++) {
        let p = out.items[i];
        out.check[k] = p.a ^ p.tail; k++;
        out.check[k] = p.v.x + p.v.y * 7u + p.v.z * 13u; k++;
        out.check[k] = bitcast<u32>(i32((p.w.x + p.w.y + p.w.z) * 4.0)); k++;
        out.check[k] = bitcast<u32>(p.b + p.u.x + p.u.y + p.u.z); k++;
    }
    out.check[k] = k;
}
