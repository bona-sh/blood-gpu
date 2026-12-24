// Arrays of structs with non-trivial stride (vec3 and @align(32))
struct Particle {
    pos: vec3<u32>,
    flags: u32,
};

struct WideItem {
    @align(32) key: u32,
    val: u32,
};

struct OutData {
    ps: array<Particle, 6>,
    ws: array<WideItem, 4>,
    digest: array<u32, 16>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutData;

@compute @workgroup_size(1)
fn main() {
    var local_ps: array<Particle, 6>;
    for (var i = 0u; i < 6u; i++) {
        local_ps[i] = Particle(
            vec3<u32>(inp[192u + i * 3u], inp[193u + i * 3u], inp[194u + i * 3u]),
            (i + 1u) * 0x101u,
        );
    }
    // Dynamic swap in local array of structs
    let a = inp[65u]; // 1
    let b = inp[68u]; // 4
    let tmp = local_ps[a];
    local_ps[a] = local_ps[b];
    local_ps[b] = tmp;

    for (var i = 0u; i < 6u; i++) {
        out.ps[i] = local_ps[i];
    }

    for (var i = 0u; i < 4u; i++) {
        out.ws[i] = WideItem(0xaa00u + i, inp[20u + i]);
    }
    out.ws[inp[66u]].val ^= 0x0f0f0f0fu;

    for (var i = 0u; i < 6u; i++) {
        let p = out.ps[i];
        out.digest[i] = p.pos.x ^ p.pos.y ^ p.pos.z ^ p.flags;
    }
    for (var i = 0u; i < 4u; i++) {
        out.digest[6u + i] = out.ws[i].key + out.ws[i].val;
    }
}
