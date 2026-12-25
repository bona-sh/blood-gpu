// 8x8 tile transpose with workgroupBarrier inside uniform loop and uniform branch
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> tile: array<array<u32, 8>, 8>;

@compute @workgroup_size(8, 8, 1)
fn main(@builtin(local_invocation_id) lid: vec3<u32>) {
    let x = lid.x;
    let y = lid.y;
    let idx = y * 8u + x;
    var val = inp[64u + idx] + 100u;

    for (var round = 0u; round < 3u; round++) {
        tile[y][x] = val;
        workgroupBarrier();
        if (inp[1] == 1u) {
            // Uniform branch with barrier
            let tr = tile[x][y];
            workgroupBarrier();
            tile[y][x] = tr + round + 1u;
            workgroupBarrier();
            val = tile[y][(x + 1u) & 7u];
        }
        workgroupBarrier();
    }

    out[idx] = val;
}
