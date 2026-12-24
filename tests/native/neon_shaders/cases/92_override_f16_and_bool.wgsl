// override: H_VAL=2.5
// override: B_NONZERO=3.0
// override: B_ZERO=0.0
// Overrides with f16 and bool non-zero float conversion
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

override H_VAL: f16 = 1.0h;
override H_DEF: f16 = -3.25h;
override H_DERIVED: f16 = H_VAL * 2.0h + H_DEF;
override B_NONZERO: bool = false;
override B_ZERO: bool = true;

@compute @workgroup_size(1)
fn main() {
    out[0] = bitcast<u32>(i32(f32(H_VAL) * 16.0)) + inp[0];
    out[1] = bitcast<u32>(i32(f32(H_DEF) * 16.0));
    out[2] = bitcast<u32>(i32(f32(H_DERIVED) * 16.0));
    out[3] = select(0u, 1u, B_NONZERO);
    out[4] = select(0u, 1u, B_ZERO);
}
