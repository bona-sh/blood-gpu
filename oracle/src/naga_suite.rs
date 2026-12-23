use naga::back::{glsl, hlsl, msl, spv, wgsl as wgsl_out};
use naga::front::{glsl as glsl_in, spv as spv_in, wgsl as wgsl_in};
use naga::valid::{Capabilities, ValidationFlags, Validator};
use serde::{Deserialize, Serialize};
use std::hint::black_box;
use std::io::Write;
use std::process::{Command, Stdio};
use std::time::Instant;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ShaderCase {
    pub name: String,
    pub wgsl: String,
    pub expected_valid: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ShaderMatrixEntry {
    pub name: String,
    pub expected_valid: bool,
    pub parsed_and_validated: bool,
    pub msl_ok: bool,
    pub msl_bytes: usize,
    pub xcrun_metal_ok: Option<bool>,
    pub spv_ok: bool,
    pub spv_words: usize,
    pub spv_roundtrip_ok: bool,
    pub hlsl_ok: bool,
    pub hlsl_bytes: usize,
    pub glsl_ok: bool,
    pub glsl_bytes: usize,
    pub wgsl_out_ok: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct NagaBenchResult {
    pub corpus_shaders: usize,
    pub total_matrix_shaders: usize,
    pub glsl_in_passed: usize,
    pub iterations_per_shader: u64,
    pub total_compiles: u64,
    pub total_input_bytes: u64,
    pub parse_validate_us_per_shader: f64,
    pub parse_validate_mb_per_sec: f64,
    pub full_msl_spv_hlsl_glsl_us_per_shader: f64,
    pub full_pipeline_mb_per_sec: f64,
}

/// 40-shader corpus: 24 diverse positive shaders + 16 adversarial negative shaders.
pub fn shader_corpus() -> Vec<ShaderCase> {
    vec![
        // ==================== 24 POSITIVE SHADERS ====================
        ShaderCase {
            name: "01_saxpy_compute".into(),
            expected_valid: true,
            wgsl: r#"
struct Params { alpha: f32, count: u32, };
@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> x: array<f32>;
@group(0) @binding(2) var<storage, read_write> y: array<f32>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let idx = gid.x;
    if (idx < params.count) { y[idx] = params.alpha * x[idx] + y[idx]; }
}
"#.into(),
        },
        ShaderCase {
            name: "02_triangle_vs_fs".into(),
            expected_valid: true,
            wgsl: r#"
struct VertexOut { @builtin(position) pos: vec4<f32>, @location(0) color: vec3<f32>, };
@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOut {
    var positions = array<vec2<f32>, 3>(vec2<f32>(0.0, 0.75), vec2<f32>(-0.75, -0.75), vec2<f32>(0.75, -0.75));
    var colors = array<vec3<f32>, 3>(vec3<f32>(1.0, 0.0, 0.0), vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(0.0, 0.0, 1.0));
    var out: VertexOut;
    out.pos = vec4<f32>(positions[idx], 0.0, 1.0);
    out.color = colors[idx];
    return out;
}
@fragment
fn fs_main(in: VertexOut) -> @location(0) vec4<f32> { return vec4<f32>(in.color, 1.0); }
"#.into(),
        },
        ShaderCase {
            name: "03_pbr_lighting".into(),
            expected_valid: true,
            wgsl: r#"
struct Camera { view_proj: mat4x4<f32>, eye_pos: vec4<f32>, };
@group(0) @binding(0) var<uniform> cam: Camera;
struct VsOut { @builtin(position) clip: vec4<f32>, @location(0) world_pos: vec3<f32>, @location(1) normal: vec3<f32>, };
@vertex
fn vs_main(@location(0) pos: vec3<f32>, @location(1) nrm: vec3<f32>) -> VsOut {
    var out: VsOut;
    out.clip = cam.view_proj * vec4<f32>(pos, 1.0);
    out.world_pos = pos;
    out.normal = normalize(nrm);
    return out;
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let l = normalize(vec3<f32>(0.4, 0.8, 0.4));
    let v = normalize(cam.eye_pos.xyz - in.world_pos);
    let h = normalize(l + v);
    let n = normalize(in.normal);
    let ndotl = max(dot(n, l), 0.0);
    let spec = pow(max(dot(n, h), 0.0), 32.0);
    return vec4<f32>(vec3<f32>(0.1, 0.12, 0.15) + vec3<f32>(0.8, 0.6, 0.4) * ndotl + vec3<f32>(0.3) * spec, 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "04_workgroup_reduction".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read> input_buf: array<u32>;
@group(0) @binding(1) var<storage, read_write> output_buf: array<u32>;
var<workgroup> scratch: array<u32, 64>;
@compute @workgroup_size(64)
fn main(@builtin(local_invocation_id) lid: vec3<u32>, @builtin(workgroup_id) wid: vec3<u32>) {
    scratch[lid.x] = input_buf[wid.x * 64u + lid.x];
    workgroupBarrier();
    var stride: u32 = 32u;
    loop {
        if (stride == 0u) { break; }
        if (lid.x < stride) { scratch[lid.x] = scratch[lid.x] + scratch[lid.x + stride]; }
        workgroupBarrier();
        stride = stride >> 1u;
    }
    if (lid.x == 0u) { output_buf[wid.x] = scratch[0]; }
}
"#.into(),
        },
        ShaderCase {
            name: "05_tiled_gemm_matmul".into(),
            expected_valid: true,
            wgsl: r#"
struct Dims { m: u32, n: u32, k: u32, _pad: u32, };
@group(0) @binding(0) var<uniform> dims: Dims;
@group(0) @binding(1) var<storage, read> a: array<f32>;
@group(0) @binding(2) var<storage, read> b: array<f32>;
@group(0) @binding(3) var<storage, read_write> c: array<f32>;
var<workgroup> tile_a: array<f32, 64>;
var<workgroup> tile_b: array<f32, 64>;
@compute @workgroup_size(8, 8, 1)
fn main(@builtin(global_invocation_id) gid: vec3<u32>, @builtin(local_invocation_id) lid: vec3<u32>) {
    var acc: f32 = 0.0;
    let tiles = (dims.k + 7u) / 8u;
    for (var t: u32 = 0u; t < tiles; t = t + 1u) {
        let a_col = t * 8u + lid.x;
        let b_row = t * 8u + lid.y;
        tile_a[lid.y * 8u + lid.x] = select(0.0, a[gid.y * dims.k + a_col], gid.y < dims.m && a_col < dims.k);
        tile_b[lid.y * 8u + lid.x] = select(0.0, b[b_row * dims.n + gid.x], b_row < dims.k && gid.x < dims.n);
        workgroupBarrier();
        for (var i: u32 = 0u; i < 8u; i = i + 1u) {
            acc = fma(tile_a[lid.y * 8u + i], tile_b[i * 8u + lid.x], acc);
        }
        workgroupBarrier();
    }
    if (gid.y < dims.m && gid.x < dims.n) { c[gid.y * dims.n + gid.x] = acc; }
}
"#.into(),
        },
        ShaderCase {
            name: "06_atomic_histogram".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read> values: array<u32>;
@group(0) @binding(1) var<storage, read_write> bins: array<atomic<u32>>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let bucket = values[gid.x] & 255u;
    atomicAdd(&bins[bucket], 1u);
}
"#.into(),
        },
        ShaderCase {
            name: "07_bitonic_sort_step".into(),
            expected_valid: true,
            wgsl: r#"
struct SortParams { j: u32, k: u32, count: u32, _p: u32, };
@group(0) @binding(0) var<uniform> sp: SortParams;
@group(0) @binding(1) var<storage, read_write> data: array<u32>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let i = gid.x;
    if (i >= sp.count) { return; }
    let ixj = i ^ sp.j;
    if (ixj > i && ixj < sp.count) {
        let a = data[i];
        let b = data[ixj];
        let asc = (i & sp.k) == 0u;
        if ((asc && a > b) || (!asc && a < b)) {
            data[i] = b;
            data[ixj] = a;
        }
    }
}
"#.into(),
        },
        ShaderCase {
            name: "08_raymarch_sdf_fragment".into(),
            expected_valid: true,
            wgsl: r#"
fn sd_sphere(p: vec3<f32>, r: f32) -> f32 { return length(p) - r; }
fn map_scene(p: vec3<f32>) -> f32 {
    let s = sd_sphere(p - vec3<f32>(0.0, 0.0, 3.0), 0.9);
    let plane = p.y + 1.0;
    return min(s, plane);
}
@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> @builtin(position) vec4<f32> {
    var p = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
    return vec4<f32>(p[idx], 0.0, 1.0);
}
@fragment
fn fs_main(@builtin(position) frag: vec4<f32>) -> @location(0) vec4<f32> {
    let uv = (frag.xy / vec2<f32>(512.0, 512.0)) * 2.0 - vec2<f32>(1.0, 1.0);
    let ro = vec3<f32>(0.0, 0.0, 0.0);
    let rd = normalize(vec3<f32>(uv, 1.5));
    var t: f32 = 0.0;
    for (var i: i32 = 0; i < 32; i = i + 1) {
        let d = map_scene(ro + rd * t);
        if (d < 0.001 || t > 20.0) { break; }
        t = t + d;
    }
    let shade = clamp(1.0 - t * 0.1, 0.0, 1.0);
    return vec4<f32>(vec3<f32>(shade), 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "09_instanced_quads_depth".into(),
            expected_valid: true,
            wgsl: r#"
struct Instance { offset: vec4<f32>, color: vec4<f32>, };
@group(0) @binding(0) var<storage, read> instances: array<Instance>;
struct VsOut { @builtin(position) pos: vec4<f32>, @location(0) color: vec4<f32>, };
@vertex
fn vs_main(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> VsOut {
    var q = array<vec2<f32>, 6>(
        vec2<f32>(-0.08, -0.08), vec2<f32>(0.08, -0.08), vec2<f32>(0.08, 0.08),
        vec2<f32>(-0.08, -0.08), vec2<f32>(0.08, 0.08), vec2<f32>(-0.08, 0.08),
    );
    let inst = instances[iid];
    var out: VsOut;
    out.pos = vec4<f32>(q[vid] + inst.offset.xy, inst.offset.z, 1.0);
    out.color = inst.color;
    return out;
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> { return in.color; }
"#.into(),
        },
        ShaderCase {
            name: "10_texture_2d_sampler".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var tex: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
struct VsOut { @builtin(position) pos: vec4<f32>, @location(0) uv: vec2<f32>, };
@vertex
fn vs_main(@location(0) p: vec2<f32>, @location(1) uv: vec2<f32>) -> VsOut {
    return VsOut(vec4<f32>(p, 0.0, 1.0), uv);
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let c = textureSample(tex, smp, in.uv);
    return vec4<f32>(pow(c.rgb, vec3<f32>(2.2)), c.a);
}
"#.into(),
        },
        ShaderCase {
            name: "11_shadow_depth_compare".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var shadow_map: texture_depth_2d;
@group(0) @binding(1) var shadow_smp: sampler_comparison;
@fragment
fn fs_main(@location(0) uv: vec2<f32>, @location(1) depth: f32) -> @location(0) vec4<f32> {
    let vis = textureSampleCompare(shadow_map, shadow_smp, uv, depth);
    return vec4<f32>(vec3<f32>(vis), 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "12_storage_texture_write".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var out_img: texture_storage_2d<rgba8unorm, write>;
@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let dims = textureDimensions(out_img);
    if (gid.x < dims.x && gid.y < dims.y) {
        let uv = vec2<f32>(gid.xy) / vec2<f32>(dims);
        textureStore(out_img, vec2<i32>(gid.xy), vec4<f32>(uv, 0.5, 1.0));
    }
}
"#.into(),
        },
        ShaderCase {
            name: "13_multisampled_texture_load".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var ms_tex: texture_multisampled_2d<f32>;
@fragment
fn fs_main(@builtin(position) pos: vec4<f32>) -> @location(0) vec4<f32> {
    let coord = vec2<i32>(pos.xy);
    var acc = vec4<f32>(0.0);
    for (var s: i32 = 0; s < 4; s = s + 1) {
        acc = acc + textureLoad(ms_tex, coord, s);
    }
    return acc * 0.25;
}
"#.into(),
        },
        ShaderCase {
            name: "14_switch_and_continuing_control_flow".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read_write> out_buf: array<u32>;
@compute @workgroup_size(32)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    var acc: u32 = 0u;
    var i: u32 = 0u;
    loop {
        switch (i & 3u) {
            case 0u: { acc = acc + 1u; }
            case 1u, 2u: { acc = acc + 3u; }
            default: { acc = acc ^ gid.x; }
        }
        continuing {
            i = i + 1u;
            break if i >= 16u;
        }
    }
    out_buf[gid.x] = acc;
}
"#.into(),
        },
        ShaderCase {
            name: "15_bitops_and_packing".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read_write> buf: array<u32>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let v = buf[gid.x];
    let u = unpack4x8unorm(v);
    let rev = reverseBits(v);
    let bits = countOneBits(rev);
    let packed = pack4x8unorm(clamp(u + vec4<f32>(f32(bits) * 0.01), vec4<f32>(0.0), vec4<f32>(1.0)));
    buf[gid.x] = packed;
}
"#.into(),
        },
        ShaderCase {
            name: "16_quaternion_rotation".into(),
            expected_valid: true,
            wgsl: r#"
fn quat_mul(a: vec4<f32>, b: vec4<f32>) -> vec4<f32> {
    return vec4<f32>(
        a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz),
        a.w * b.w - dot(a.xyz, b.xyz)
    );
}
fn rotate_vec(q: vec4<f32>, v: vec3<f32>) -> vec3<f32> {
    let t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}
@group(0) @binding(0) var<storage, read_write> verts: array<vec4<f32>>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let q = normalize(vec4<f32>(0.0, 0.7071, 0.0, 0.7071));
    let q2 = quat_mul(q, q);
    let p = rotate_vec(q2, verts[gid.x].xyz);
    verts[gid.x] = vec4<f32>(p, 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "17_procedural_hash_noise".into(),
            expected_valid: true,
            wgsl: r#"
fn hash21(p_in: vec2<f32>) -> f32 {
    var p = fract(p_in * vec2<f32>(123.34, 456.21));
    p = p + vec2<f32>(dot(p, p + vec2<f32>(45.32)));
    return fract(p.x * p.y);
}
@fragment
fn fs_main(@location(0) uv: vec2<f32>) -> @location(0) vec4<f32> {
    let n = hash21(floor(uv * 32.0));
    return vec4<f32>(n, n * 0.5, 1.0 - n, 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "18_particle_verlet_sim".into(),
            expected_valid: true,
            wgsl: r#"
struct Particle { pos: vec4<f32>, vel: vec4<f32>, };
struct Sim { dt: f32, damping: f32, count: u32, _p: u32, };
@group(0) @binding(0) var<uniform> sim: Sim;
@group(0) @binding(1) var<storage, read_write> particles: array<Particle>;
@compute @workgroup_size(128)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    if (gid.x >= sim.count) { return; }
    var p = particles[gid.x];
    p.vel = (p.vel + vec4<f32>(0.0, -9.81, 0.0, 0.0) * sim.dt) * sim.damping;
    p.pos = p.pos + p.vel * sim.dt;
    if (p.pos.y < 0.0) { p.pos.y = 0.0; p.vel.y = -p.vel.y * 0.6; }
    particles[gid.x] = p;
}
"#.into(),
        },
        ShaderCase {
            name: "19_indirect_draw_cull".into(),
            expected_valid: true,
            wgsl: r#"
struct DrawIndirect { vertex_count: u32, instance_count: atomic<u32>, first_vertex: u32, first_instance: u32, };
@group(0) @binding(0) var<storage, read> bounds: array<vec4<f32>>;
@group(0) @binding(1) var<storage, read_write> indirect: DrawIndirect;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let b = bounds[gid.x];
    if (b.w > 0.0 && abs(b.x) < 100.0) {
        atomicAdd(&indirect.instance_count, 1u);
    }
}
"#.into(),
        },
        ShaderCase {
            name: "20_blelloch_prefix_sum".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read_write> data: array<u32>;
var<workgroup> temp: array<u32, 64>;
@compute @workgroup_size(64)
fn main(@builtin(local_invocation_id) lid: vec3<u32>, @builtin(workgroup_id) wid: vec3<u32>) {
    let i = wid.x * 64u + lid.x;
    temp[lid.x] = data[i];
    workgroupBarrier();
    for (var offset: u32 = 1u; offset < 64u; offset = offset << 1u) {
        let val = select(0u, temp[lid.x - offset], lid.x >= offset);
        workgroupBarrier();
        temp[lid.x] = temp[lid.x] + val;
        workgroupBarrier();
    }
    data[i] = temp[lid.x];
}
"#.into(),
        },
        ShaderCase {
            name: "21_skinned_mesh_vertex".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read> joints: array<mat4x4<f32>>;
@vertex
fn vs_main(
    @location(0) pos: vec3<f32>,
    @location(1) j_idx: vec4<u32>,
    @location(2) j_wt: vec4<f32>,
) -> @builtin(position) vec4<f32> {
    let m = joints[j_idx.x] * j_wt.x + joints[j_idx.y] * j_wt.y
          + joints[j_idx.z] * j_wt.z + joints[j_idx.w] * j_wt.w;
    return m * vec4<f32>(pos, 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "22_mat3_normal_transform".into(),
            expected_valid: true,
            wgsl: r#"
fn det2(m: mat2x2<f32>) -> f32 { return m[0][0] * m[1][1] - m[0][1] * m[1][0]; }
@fragment
fn fs_main(@location(0) n: vec3<f32>) -> @location(0) vec4<f32> {
    let m = mat2x2<f32>(vec2<f32>(n.x, n.y), vec2<f32>(n.y, n.z));
    let d = det2(m);
    return vec4<f32>(abs(d), n.x * 0.5 + 0.5, n.y * 0.5 + 0.5, 1.0);
}
"#.into(),
        },
        ShaderCase {
            name: "23_multi_render_target_gbuffer".into(),
            expected_valid: true,
            wgsl: r#"
struct GBufferOut {
    @location(0) albedo: vec4<f32>,
    @location(1) normal: vec4<f32>,
    @location(2) material: vec4<f32>,
};
@fragment
fn fs_main(@location(0) n: vec3<f32>, @location(1) uv: vec2<f32>) -> GBufferOut {
    var out: GBufferOut;
    out.albedo = vec4<f32>(uv, 0.5, 1.0);
    out.normal = vec4<f32>(normalize(n) * 0.5 + vec3<f32>(0.5), 1.0);
    out.material = vec4<f32>(0.2, 0.8, 1.0, 0.0);
    return out;
}
"#.into(),
        },
        ShaderCase {
            name: "24_derivative_checkerboard".into(),
            expected_valid: true,
            wgsl: r#"
@fragment
fn fs_main(@location(0) uv: vec2<f32>) -> @location(0) vec4<f32> {
    let dx = dpdx(uv);
    let dy = dpdy(uv);
    let fw = fwidth(uv.x) + length(dx) + length(dy);
    let c = fract(floor(uv.x * 8.0) * 0.5 + floor(uv.y * 8.0) * 0.5) * 2.0;
    return vec4<f32>(vec3<f32>(mix(c, 0.5, clamp(fw, 0.0, 1.0))), 1.0);
}
"#.into(),
        },

        // ==================== 16 ADVERSARIAL NEGATIVE SHADERS ====================
        ShaderCase {
            name: "neg_01_syntax_error".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn broken( { let x = ; }".into(),
        },
        ShaderCase {
            name: "neg_02_type_mismatch".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { let a: f32 = 1u; }".into(),
        },
        ShaderCase {
            name: "neg_03_missing_workgroup_size".into(),
            expected_valid: false,
            wgsl: "@compute fn no_wg_size() {}".into(),
        },
        ShaderCase {
            name: "neg_04_write_readonly_storage".into(),
            expected_valid: false,
            wgsl: "@group(0) @binding(0) var<storage, read> ro: array<f32>; @compute @workgroup_size(1) fn main() { ro[0] = 1.0; }".into(),
        },
        ShaderCase {
            name: "neg_05_duplicate_binding".into(),
            expected_valid: false,
            wgsl: r#"
@group(0) @binding(0) var<storage, read> a: array<f32>;
@group(0) @binding(0) var<storage, read> b: array<f32>;
@compute @workgroup_size(1) fn main() { let x = a[0] + b[0]; }
"#.into(),
        },
        ShaderCase {
            name: "neg_06_missing_return".into(),
            expected_valid: false,
            wgsl: "fn foo() -> f32 { let x = 1.0; } @compute @workgroup_size(1) fn main() { let _ = foo(); }".into(),
        },
        ShaderCase {
            name: "neg_07_non_bool_if".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { if (1u) {} }".into(),
        },
        ShaderCase {
            name: "neg_08_zero_length_array".into(),
            expected_valid: false,
            wgsl: "var<private> bad: array<f32, 0>; @compute @workgroup_size(1) fn main() {}".into(),
        },
        ShaderCase {
            name: "neg_09_invalid_swizzle".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { let v = vec2<f32>(1.0, 2.0); let z = v.xyz; }".into(),
        },
        ShaderCase {
            name: "neg_10_undefined_ident".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { let x = does_not_exist + 1; }".into(),
        },
        ShaderCase {
            name: "neg_11_wrong_arg_count".into(),
            expected_valid: false,
            wgsl: "fn add(a: f32, b: f32) -> f32 { return a + b; } @compute @workgroup_size(1) fn main() { let _ = add(1.0); }".into(),
        },
        ShaderCase {
            name: "neg_12_direct_recursion".into(),
            expected_valid: false,
            wgsl: "fn rec(n: u32) -> u32 { if (n == 0u) { return 0u; } return rec(n - 1u); } @compute @workgroup_size(1) fn main() { let _ = rec(4u); }".into(),
        },
        ShaderCase {
            name: "neg_13_vertex_builtin_in_compute".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main(@builtin(vertex_index) idx: u32) {}".into(),
        },
        ShaderCase {
            name: "neg_14_zero_workgroup_size".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(0) fn main() {}".into(),
        },
        ShaderCase {
            name: "neg_15_assign_to_immutable_let".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { let x = 1u; x = 2u; }".into(),
        },
        ShaderCase {
            name: "neg_16_uniform_write".into(),
            expected_valid: false,
            wgsl: "@group(0) @binding(0) var<uniform> u: vec4<f32>; @compute @workgroup_size(1) fn main() { u = vec4<f32>(1.0); }".into(),
        },
    ]
}

pub fn verify_glsl_in_corpus() -> usize {
    let glsl_shaders = [
        (
            naga::ShaderStage::Vertex,
            r#"#version 450
layout(location = 0) in vec3 in_pos;
void main() { gl_Position = vec4(in_pos, 1.0); }
"#,
        ),
        (
            naga::ShaderStage::Fragment,
            r#"#version 450
layout(location = 0) out vec4 out_col;
void main() { out_col = vec4(0.2, 0.6, 1.0, 1.0); }
"#,
        ),
        (
            naga::ShaderStage::Compute,
            r#"#version 450
layout(local_size_x = 64) in;
layout(set = 0, binding = 0) buffer Buf { float data[]; };
void main() { uint i = gl_GlobalInvocationID.x; data[i] = data[i] * 2.0 + 1.0; }
"#,
        ),
    ];
    let mut frontend = glsl_in::Frontend::default();
    let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
    let mut passed = 0usize;
    for (stage, src) in glsl_shaders {
        let opts = glsl_in::Options::from(stage);
        if let Ok(module) = frontend.parse(&opts, src) {
            if let Ok(info) = validator.validate(&module) {
                if spv::write_vec(&module, &info, &spv::Options::default(), None).is_ok()
                    && msl::write_string(&module, &info, &msl::Options::default(), &msl::PipelineOptions::default()).is_ok()
                {
                    passed += 1;
                }
            }
        }
    }
    passed
}

fn check_xcrun_metal(msl_source: &str) -> Option<bool> {
    let mut child = Command::new("xcrun")
        .args(["-sdk", "macosx", "metal", "-x", "metal", "-fsyntax-only", "-"])
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .spawn()
        .ok()?;
    if let Some(mut stdin) = child.stdin.take() {
        let _ = stdin.write_all(msl_source.as_bytes());
    }
    let out = child.wait_with_output().ok()?;
    Some(out.status.success())
}

pub fn compile_matrix(run_xcrun_metal: bool) -> Vec<ShaderMatrixEntry> {
    let mut results = Vec::new();
    for case in shader_corpus() {
        let parsed = wgsl_in::parse_str(&case.wgsl);
        let module = match parsed {
            Ok(m) => m,
            Err(e) => {
                results.push(ShaderMatrixEntry {
                    name: case.name,
                    expected_valid: case.expected_valid,
                    parsed_and_validated: false,
                    msl_ok: false,
                    msl_bytes: 0,
                    xcrun_metal_ok: None,
                    spv_ok: false,
                    spv_words: 0,
                    spv_roundtrip_ok: false,
                    hlsl_ok: false,
                    hlsl_bytes: 0,
                    glsl_ok: false,
                    glsl_bytes: 0,
                    wgsl_out_ok: false,
                    error: Some(format!("parse: {}", e.message())),
                });
                continue;
            }
        };

        let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
        let info = match validator.validate(&module) {
            Ok(i) => i,
            Err(e) => {
                results.push(ShaderMatrixEntry {
                    name: case.name,
                    expected_valid: case.expected_valid,
                    parsed_and_validated: false,
                    msl_ok: false,
                    msl_bytes: 0,
                    xcrun_metal_ok: None,
                    spv_ok: false,
                    spv_words: 0,
                    spv_roundtrip_ok: false,
                    hlsl_ok: false,
                    hlsl_bytes: 0,
                    glsl_ok: false,
                    glsl_bytes: 0,
                    wgsl_out_ok: false,
                    error: Some(format!("validate: {}", e)),
                });
                continue;
            }
        };

        let msl_opts = msl::Options {
            lang_version: (2, 4),
            ..Default::default()
        };
        let msl_pipe = msl::PipelineOptions::default();
        let (msl_ok, msl_bytes, xcrun_ok, msl_err) =
            match msl::write_string(&module, &info, &msl_opts, &msl_pipe) {
                Ok((src, _)) => {
                    let xc = if run_xcrun_metal {
                        check_xcrun_metal(&src)
                    } else {
                        None
                    };
                    (true, src.len(), xc, None)
                }
                Err(e) => (false, 0, None, Some(format!("msl: {e}"))),
            };

        let spv_opts = spv::Options::default();
        let (spv_ok, spv_words, spv_rt_ok) = match spv::write_vec(&module, &info, &spv_opts, None) {
            Ok(words) => {
                let rt = spv_in::parse_u8_slice(
                    bytemuck::cast_slice(&words),
                    &spv_in::Options::default(),
                )
                .is_ok();
                (true, words.len(), rt)
            }
            Err(_) => (false, 0, false),
        };

        let hlsl_opts = hlsl::Options::default();
        let hlsl_pipe = hlsl::PipelineOptions::default();
        let mut hlsl_str = String::new();
        let mut hlsl_writer = hlsl::Writer::new(&mut hlsl_str, &hlsl_opts, &hlsl_pipe);
        let (hlsl_ok, hlsl_bytes) = match hlsl_writer.write(&module, &info, None) {
            Ok(_) => (true, hlsl_str.len()),
            Err(_) => (false, 0),
        };

        let (glsl_ok, glsl_bytes) = if let Some(ep) = module.entry_points.first() {
            let glsl_opts = glsl::Options {
                version: glsl::Version::Desktop(450),
                ..Default::default()
            };
            let glsl_pipe = glsl::PipelineOptions {
                shader_stage: ep.stage,
                entry_point: ep.name.clone(),
                multiview: None,
            };
            let mut glsl_str = String::new();
            match glsl::Writer::new(
                &mut glsl_str,
                &module,
                &info,
                &glsl_opts,
                &glsl_pipe,
                naga::proc::BoundsCheckPolicies::default(),
            )
            .and_then(|mut w| w.write())
            {
                Ok(_) => (true, glsl_str.len()),
                Err(_) => (false, 0),
            }
        } else {
            (false, 0)
        };

        let wgsl_out_ok =
            wgsl_out::write_string(&module, &info, wgsl_out::WriterFlags::empty()).is_ok();

        results.push(ShaderMatrixEntry {
            name: case.name,
            expected_valid: case.expected_valid,
            parsed_and_validated: true,
            msl_ok,
            msl_bytes,
            xcrun_metal_ok: xcrun_ok,
            spv_ok,
            spv_words,
            spv_roundtrip_ok: spv_rt_ok,
            hlsl_ok,
            hlsl_bytes,
            glsl_ok,
            glsl_bytes,
            wgsl_out_ok,
            error: msl_err,
        });
    }
    results
}

pub fn bench_naga_throughput(iterations_per_shader: u64) -> NagaBenchResult {
    let all = shader_corpus();
    let total_matrix_shaders = all.len();
    let valid_shaders: Vec<ShaderCase> = all.into_iter().filter(|s| s.expected_valid).collect();
    let glsl_in_passed = verify_glsl_in_corpus();
    let corpus_bytes: usize = valid_shaders.iter().map(|s| s.wgsl.len()).sum();
    let total_compiles = iterations_per_shader * valid_shaders.len() as u64;
    let total_input_bytes = iterations_per_shader * corpus_bytes as u64;

    let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
    let t0 = Instant::now();
    for _ in 0..iterations_per_shader {
        for s in &valid_shaders {
            let m = wgsl_in::parse_str(&s.wgsl).expect("valid wgsl");
            let info = validator.validate(&m).expect("valid module");
            black_box((m.entry_points.len(), info.get_entry_point(0)));
        }
    }
    let pv_secs = t0.elapsed().as_secs_f64();

    let msl_opts = msl::Options {
        lang_version: (2, 4),
        ..Default::default()
    };
    let msl_pipe = msl::PipelineOptions::default();
    let spv_opts = spv::Options::default();
    let hlsl_opts = hlsl::Options::default();
    let hlsl_pipe = hlsl::PipelineOptions::default();
    let glsl_opts = glsl::Options {
        version: glsl::Version::Desktop(450),
        ..Default::default()
    };

    let t1 = Instant::now();
    for _ in 0..iterations_per_shader {
        for s in &valid_shaders {
            let m = wgsl_in::parse_str(&s.wgsl).expect("valid wgsl");
            let info = validator.validate(&m).expect("valid module");
            let (msl_s, _) = msl::write_string(&m, &info, &msl_opts, &msl_pipe).expect("msl");
            let spv_w = spv::write_vec(&m, &info, &spv_opts, None).expect("spv");
            let mut hlsl_s = String::new();
            hlsl::Writer::new(&mut hlsl_s, &hlsl_opts, &hlsl_pipe)
                .write(&m, &info, None)
                .expect("hlsl");
            let ep = &m.entry_points[0];
            let glsl_pipe = glsl::PipelineOptions {
                shader_stage: ep.stage,
                entry_point: ep.name.clone(),
                multiview: None,
            };
            let mut glsl_s = String::new();
            glsl::Writer::new(
                &mut glsl_s,
                &m,
                &info,
                &glsl_opts,
                &glsl_pipe,
                naga::proc::BoundsCheckPolicies::default(),
            )
            .expect("glsl new")
            .write()
            .expect("glsl write");
            black_box((msl_s.len(), spv_w.len(), hlsl_s.len(), glsl_s.len()));
        }
    }
    let full_secs = t1.elapsed().as_secs_f64();

    NagaBenchResult {
        corpus_shaders: valid_shaders.len(),
        total_matrix_shaders,
        glsl_in_passed,
        iterations_per_shader,
        total_compiles,
        total_input_bytes,
        parse_validate_us_per_shader: (pv_secs * 1e6) / (total_compiles as f64),
        parse_validate_mb_per_sec: (total_input_bytes as f64 / (1024.0 * 1024.0)) / pv_secs,
        full_msl_spv_hlsl_glsl_us_per_shader: (full_secs * 1e6) / (total_compiles as f64),
        full_pipeline_mb_per_sec: (total_input_bytes as f64 / (1024.0 * 1024.0)) / full_secs,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn naga_40_shader_matrix_all_backends_and_xcrun_metal() {
        let entries = compile_matrix(true);
        assert_eq!(entries.len(), 40);
        for e in &entries {
            assert_eq!(
                e.parsed_and_validated, e.expected_valid,
                "shader {} mismatch: {:?}",
                e.name, e.error
            );
            if e.expected_valid {
                assert!(e.msl_ok && e.msl_bytes > 0, "msl failed for {}: {:?}", e.name, e.error);
                assert!(e.spv_ok && e.spv_words > 0, "spv failed for {}", e.name);
                assert!(e.spv_roundtrip_ok, "spv-in roundtrip failed for {}", e.name);
                assert!(e.hlsl_ok && e.hlsl_bytes > 0, "hlsl failed for {}", e.name);
                assert!(e.glsl_ok && e.glsl_bytes > 0, "glsl failed for {}", e.name);
                assert!(e.wgsl_out_ok, "wgsl-out failed for {}", e.name);
                if let Some(ok) = e.xcrun_metal_ok {
                    assert!(ok, "xcrun metal syntax check failed for {}", e.name);
                }
            }
        }
        assert_eq!(verify_glsl_in_corpus(), 3);
    }
}
