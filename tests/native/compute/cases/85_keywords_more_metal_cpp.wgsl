// More Metal/C++ identifier collisions on structs, functions, private vars, and aliases
alias atomic_uint = u32;
alias float3x3 = vec3<u32>;

struct half3 {
    int3: atomic_uint,
    uint3: atomic_uint,
    uchar4: atomic_uint,
    thread_position_in_grid: atomic_uint,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> bool3: u32 = 7u;
var<private> short2: u32 = 13u;

fn rsqrt(simdgroup: half3, as_type: float3x3) -> u32 {
    let fma = simdgroup.int3 + simdgroup.uint3 * 2u;
    let saturate = simdgroup.uchar4 + simdgroup.thread_position_in_grid;
    let ctz = as_type.x + as_type.y + as_type.z;
    return fma + saturate + ctz + bool3 + short2;
}

@compute @workgroup_size(1)
fn main() {
    let h = half3(inp[65], inp[66], inp[67], inp[68]);
    let v = float3x3(inp[69], inp[70], inp[71]);
    bool3 += 10u;
    short2 *= 2u;
    out[0] = rsqrt(h, v);
    out[1] = bool3;
    out[2] = short2;
}
