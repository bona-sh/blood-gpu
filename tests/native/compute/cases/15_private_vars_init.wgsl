// Module-scope private variables: default zero-init, constant init, structs, arrays
struct State {
    count: u32,
    acc: i32,
    pos: vec3<f32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> p_zero_u: u32;
var<private> p_zero_arr: array<u32, 4>;
var<private> p_zero_st: State;
var<private> p_init_u: u32 = 42u;
var<private> p_init_v: vec4<i32> = vec4<i32>(-1, 2, -3, 4);
var<private> p_init_st: State = State(10u, -25, vec3<f32>(1.5, -2.5, 3.0));

fn step_state(delta: u32) {
    p_zero_u += delta;
    p_zero_arr[delta & 3u] += p_init_u;
    p_zero_st.count += 1u;
    p_zero_st.acc -= i32(delta);
    p_init_st.pos += vec3<f32>(0.5, 1.0, -0.25);
    p_init_v += vec4<i32>(i32(delta), -1, 2, -3);
}

@compute @workgroup_size(1)
fn main() {
    // Capture initial values before mutating
    var k: u32 = 0u;
    out[k] = p_zero_u; k++;
    out[k] = p_zero_arr[0] + p_zero_arr[1] + p_zero_arr[2] + p_zero_arr[3]; k++;
    out[k] = p_zero_st.count; k++;
    out[k] = bitcast<u32>(p_zero_st.acc); k++;
    out[k] = p_init_u; k++;
    out[k] = p_init_st.count; k++;
    out[k] = bitcast<u32>(p_init_st.acc); k++;

    for (var i = 0u; i < 6u; i++) {
        step_state(inp[64u + i + 1u]);
    }

    out[k] = p_zero_u; k++;
    for (var i = 0u; i < 4u; i++) { out[k] = p_zero_arr[i]; k++; }
    out[k] = p_zero_st.count; k++;
    out[k] = bitcast<u32>(p_zero_st.acc); k++;
    out[k] = bitcast<u32>(i32(p_init_st.pos.x * 4.0)); k++;
    out[k] = bitcast<u32>(i32(p_init_st.pos.y * 4.0)); k++;
    out[k] = bitcast<u32>(i32(p_init_st.pos.z * 4.0)); k++;
    out[k] = bitcast<u32>(p_init_v.x); k++;
    out[k] = bitcast<u32>(p_init_v.y); k++;
    out[k] = bitcast<u32>(p_init_v.z); k++;
    out[k] = bitcast<u32>(p_init_v.w); k++;
}
