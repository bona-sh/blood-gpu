@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const I_MIN: i32 = -2147483647 - 1;
const I_MAX: i32 = 2147483647;
const U_MAX: u32 = 0xffffffffu;

const C_ADD_I: i32 = I_MAX + 1i;
const C_SUB_I: i32 = I_MIN - 1i;
const C_MUL_I: i32 = I_MAX * 2i;
const C_NEG_I: i32 = -I_MIN;
const C_ABS_I: i32 = abs(I_MIN);
const C_DIV_I: i32 = I_MIN / -1i;
const C_MOD_I: i32 = I_MIN % -1i;
const C_ADD_U: u32 = U_MAX + 1u;
const C_SUB_U: u32 = 0u - 1u;
const C_MUL_U: u32 = U_MAX * U_MAX;

@compute @workgroup_size(1)
fn main() {
    let imin = bitcast<i32>(input[3]);
    let imax = bitcast<i32>(input[4]);
    let umax = input[2];
    let one_i = bitcast<i32>(input[1]);
    let neg1 = bitcast<i32>(input[2]);
    puti(C_ADD_I); puti(imax + one_i);
    puti(C_SUB_I); puti(imin - one_i);
    puti(C_MUL_I); puti(imax * 2i);
    puti(C_NEG_I); puti(-imin);
    puti(C_ABS_I); puti(abs(imin));
    puti(C_DIV_I); puti(imin / neg1);
    puti(C_MOD_I); puti(imin % neg1);
    put(C_ADD_U); put(umax + input[1]);
    put(C_SUB_U); put(input[0] - input[1]);
    put(C_MUL_U); put(umax * umax);
}
