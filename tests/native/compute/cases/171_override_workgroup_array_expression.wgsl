// override: SIDE=3
// override: DEPTH=2
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

override SIDE: u32;
override DEPTH: u32 = 1u;
override TOTAL = SIDE * SIDE * DEPTH + 1u;

struct Cell {
    value: vec2<f32>,
    hits: atomic<u32>,
}

var<workgroup> cells: array<Cell, SIDE * SIDE * DEPTH + 1u>;
var<workgroup> flags: array<vec3<u32>, TOTAL>;

@compute @workgroup_size(SIDE, 2, DEPTH)
fn main(@builtin(local_invocation_index) i: u32, @builtin(local_invocation_id) id: vec3<u32>) {
    let before = atomicAdd(&cells[i % TOTAL].hits, 1u);
    cells[i].value = vec2<f32>(id.xy) + f32(before);
    flags[TOTAL - 1u - i] = id + 1u;
    workgroupBarrier();
    if i == 0u {
        for (var k = 0u; k < TOTAL; k++) {
            output[k * 8u] = atomicLoad(&cells[k].hits);
            output[k * 8u + 1u] = bitcast<u32>(cells[k].value.x);
            output[k * 8u + 2u] = bitcast<u32>(cells[k].value.y);
            output[k * 8u + 3u] = flags[k].x;
            output[k * 8u + 4u] = flags[k].z;
        }
    }
}
