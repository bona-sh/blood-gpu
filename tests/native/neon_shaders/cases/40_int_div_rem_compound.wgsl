// Compound /= and %= with 0, INT_MIN / -1, and side-effecting LHS indices
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> idx_hits: u32 = 0u;

fn pick(v: u32) -> u32 {
    idx_hits += 1u;
    return v;
}

@compute @workgroup_size(1)
fn main() {
    var ia = array<i32, 6>(
        bitcast<i32>(inp[3]),  // INT_MIN
        bitcast<i32>(inp[3]),  // INT_MIN
        -19,
        25,
        bitcast<i32>(inp[4]),  // INT_MAX
        -7,
    );
    var ua = array<u32, 4>(inp[2], 100u, 77u, inp[3]);

    ia[pick(0u)] /= bitcast<i32>(inp[2]); // INT_MIN /= -1
    ia[pick(1u)] %= bitcast<i32>(inp[2]); // INT_MIN %= -1
    ia[pick(2u)] /= bitcast<i32>(inp[0]); // -19 /= 0
    ia[pick(3u)] %= bitcast<i32>(inp[0]); // 25 %= 0
    ia[pick(4u)] /= bitcast<i32>(inp[17]); // INT_MAX /= -3
    ia[pick(5u)] %= bitcast<i32>(inp[6]);  // -7 %= 3

    ua[pick(0u)] /= inp[0]; // UINT_MAX /= 0
    ua[pick(1u)] %= inp[0]; // 100u %= 0
    ua[pick(2u)] /= inp[8]; // 77u /= 7u
    ua[pick(3u)] %= inp[6]; // 0x80000000u %= 3u

    var vi = vec2<i32>(bitcast<i32>(inp[3]), -11);
    vi /= vec2<i32>(bitcast<i32>(inp[2]), bitcast<i32>(inp[0]));
    var vu = vec2<u32>(99u, 55u);
    vu %= vec2<u32>(inp[0], inp[8]);

    var k: u32 = 0u;
    for (var i = 0u; i < 6u; i++) { out[k] = bitcast<u32>(ia[i]); k++; }
    for (var i = 0u; i < 4u; i++) { out[k] = ua[i]; k++; }
    out[k] = bitcast<u32>(vi.x); k++; out[k] = bitcast<u32>(vi.y); k++;
    out[k] = vu.x; k++; out[k] = vu.y; k++;
    out[k] = idx_hits; k++;
}
