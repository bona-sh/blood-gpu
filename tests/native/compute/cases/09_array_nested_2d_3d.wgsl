// Nested 2D and 3D arrays in function, private, and workgroup memory
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> p2d: array<array<u32, 4>, 3>;
var<workgroup> w2d: array<array<u32, 4>, 4>;

fn bump_row(row: ptr<function, array<u32, 4>>, add_v: u32) {
    for (var j = 0u; j < 4u; j++) {
        (*row)[j] += add_v + j;
    }
}

@compute @workgroup_size(4)
fn main(@builtin(local_invocation_index) lid: u32) {
    // Workgroup 2D array writes and barrier
    for (var j = 0u; j < 4u; j++) {
        w2d[lid][j] = (lid + 1u) * 100u + inp[64u + j + lid];
    }
    workgroupBarrier();

    if (lid != 0u) {
        return;
    }

    // Function 2D and 3D arrays
    var f2d: array<array<u32, 4>, 3>;
    for (var i = 0u; i < 3u; i++) {
        for (var j = 0u; j < 4u; j++) {
            f2d[i][j] = i * 10u + j + inp[64u + i + j];
            p2d[i][j] = (i + 1u) * 1000u + j * 10u;
        }
    }
    bump_row(&f2d[inp[65u]], 50u); // row 1

    // Copy entire 2D array and mutate copy to check value semantics
    var f2d_copy = f2d;
    f2d_copy[0][0] = 9999u;

    var f3d: array<array<array<i32, 2>, 3>, 2>;
    for (var a = 0u; a < 2u; a++) {
        for (var b = 0u; b < 3u; b++) {
            for (var c = 0u; c < 2u; c++) {
                f3d[a][b][c] = i32(a * 100u + b * 10u + c) - 55;
            }
        }
    }
    let da = inp[65u]; // 1
    let db = inp[66u]; // 2
    let dc = inp[64u]; // 0
    f3d[da][db][dc] *= -3;

    var k: u32 = 0u;
    for (var i = 0u; i < 3u; i++) {
        for (var j = 0u; j < 4u; j++) {
            out[k] = f2d[i][j]; k++;
            out[k] = f2d_copy[i][j]; k++;
            out[k] = p2d[i][j]; k++;
        }
    }
    for (var i = 0u; i < 4u; i++) {
        for (var j = 0u; j < 4u; j++) {
            out[k] = w2d[i][j]; k++;
        }
    }
    for (var a = 0u; a < 2u; a++) {
        for (var b = 0u; b < 3u; b++) {
            for (var c = 0u; c < 2u; c++) {
                out[k] = bitcast<u32>(f3d[a][b][c]); k++;
            }
        }
    }
    out[k] = k;
}
