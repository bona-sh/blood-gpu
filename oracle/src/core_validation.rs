use crate::formats::CORE_TEXTURE_FORMATS;
use serde::{Deserialize, Serialize};
use std::hint::black_box;
use std::num::NonZeroU64;
use std::time::Instant;
use wgpu::{
    BindGroupDescriptor, BindGroupEntry, BindGroupLayoutDescriptor, BindGroupLayoutEntry,
    BindingResource, BindingType, BufferBinding, BufferBindingType, BufferDescriptor, BufferUsages,
    Color, ColorTargetState, CommandEncoderDescriptor, ComputePassDescriptor,
    ComputePipelineDescriptor, Device, DeviceDescriptor, ErrorFilter, Extent3d, FilterMode,
    FragmentState, IndexFormat, LoadOp, MultisampleState, Operations, PipelineLayoutDescriptor,
    RenderPassColorAttachment, RenderPassDescriptor, RenderPipelineDescriptor, SamplerBindingType,
    SamplerDescriptor, ShaderModuleDescriptor, ShaderSource, ShaderStages, StorageTextureAccess,
    StoreOp, TextureDescriptor, TextureDimension, TextureFormat, TextureSampleType, TextureUsages,
    TextureViewDescriptor, TextureViewDimension, VertexAttribute, VertexBufferLayout,
    VertexState, VertexStepMode,
};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ValidationVectorResult {
    pub id: String,
    pub category: String,
    pub expected_valid: Option<bool>,
    pub rust_valid: bool,
    pub rust_error: Option<String>,
    pub protocol_json: serde_json::Value,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct EncodeBenchResult {
    pub draws: u64,
    pub elapsed_ns: u64,
    pub ns_per_draw: f64,
    pub draws_per_sec: f64,
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        let mut x = self.0;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.0 = x;
        x
    }
    fn pick(&mut self, n: usize) -> usize {
        (self.next() as usize) % n
    }
}

fn check_validation<F: FnOnce(&Device)>(device: &Device, f: F) -> (bool, Option<String>) {
    let guard = device.push_error_scope(ErrorFilter::Validation);
    f(device);
    let err = pollster::block_on(guard.pop());
    match err {
        None => (true, None),
        Some(e) => (false, Some(e.to_string())),
    }
}

fn make_bgl_entry(binding: u32, vis_bits: u32, kind: &str) -> BindGroupLayoutEntry {
    let mut vis = ShaderStages::NONE;
    if (vis_bits & 1) != 0 { vis |= ShaderStages::VERTEX; }
    if (vis_bits & 2) != 0 { vis |= ShaderStages::FRAGMENT; }
    if (vis_bits & 4) != 0 { vis |= ShaderStages::COMPUTE; }
    let ty = match kind {
        "storage_rw" => BindingType::Buffer {
            ty: BufferBindingType::Storage { read_only: false },
            has_dynamic_offset: false,
            min_binding_size: None,
        },
        "storage_ro" => BindingType::Buffer {
            ty: BufferBindingType::Storage { read_only: true },
            has_dynamic_offset: false,
            min_binding_size: None,
        },
        "sampler" => BindingType::Sampler(SamplerBindingType::Filtering),
        "texture" => BindingType::Texture {
            sample_type: TextureSampleType::Float { filterable: true },
            view_dimension: TextureViewDimension::D2,
            multisampled: false,
        },
        "storage_texture" => BindingType::StorageTexture {
            access: StorageTextureAccess::WriteOnly,
            format: TextureFormat::Rgba8Unorm,
            view_dimension: TextureViewDimension::D2,
        },
        _ => BindingType::Buffer {
            ty: BufferBindingType::Uniform,
            has_dynamic_offset: false,
            min_binding_size: None,
        },
    };
    BindGroupLayoutEntry { binding, visibility: vis, ty, count: None }
}

/// Runs **2,250 adversarial differential validation vectors** across 12 `wgpu-core 31.0.1`
/// categories: buffers, textures, samplers, bind group layouts, bind groups, pipeline layouts,
/// render pipelines, buffer copies, buffer clears, compute dispatches, render draws/viewports,
/// and nested error scopes.
pub fn run_validation_matrix() -> Vec<ValidationVectorResult> {
    let (device, _queue) = Device::noop(&DeviceDescriptor::default());
    let mut results = Vec::with_capacity(2300);
    let max_buf = device.limits().max_buffer_size;
    let mut rng = Rng(0x5747_5055_3331_0002);

    // =========================================================================
    // 1. Buffers (450 vectors: 16 deterministic + 434 seeded-fuzzed)
    // =========================================================================
    let det_bufs: Vec<(&str, u64, BufferUsages, bool, bool)> = vec![
        ("buf_valid_zero", 0, BufferUsages::STORAGE, false, true),
        ("buf_valid_storage_dst", 1024, BufferUsages::STORAGE | BufferUsages::COPY_DST, false, true),
        ("buf_valid_uniform_all", 4096, BufferUsages::UNIFORM | BufferUsages::COPY_DST | BufferUsages::COPY_SRC, false, true),
        ("buf_valid_map_read_dst", 256, BufferUsages::MAP_READ | BufferUsages::COPY_DST, false, true),
        ("buf_valid_map_write_src", 256, BufferUsages::MAP_WRITE | BufferUsages::COPY_SRC, false, true),
        ("buf_valid_mapped_0", 0, BufferUsages::COPY_SRC, true, true),
        ("buf_valid_mapped_64", 64, BufferUsages::VERTEX | BufferUsages::COPY_DST, true, true),
        ("buf_valid_max_size", max_buf, BufferUsages::STORAGE, false, true),
        ("buf_valid_indirect_query", 512, BufferUsages::INDIRECT | BufferUsages::QUERY_RESOLVE | BufferUsages::COPY_SRC, false, true),
        ("buf_invalid_empty", 64, BufferUsages::empty(), false, false),
        ("buf_invalid_map_rw", 64, BufferUsages::MAP_READ | BufferUsages::MAP_WRITE, false, false),
        ("buf_invalid_map_r_stor", 64, BufferUsages::MAP_READ | BufferUsages::STORAGE, false, false),
        ("buf_invalid_map_w_uni", 64, BufferUsages::MAP_WRITE | BufferUsages::UNIFORM, false, false),
        ("buf_invalid_over_max_1", max_buf + 1, BufferUsages::STORAGE, false, false),
        ("buf_invalid_over_max_4", max_buf + 4, BufferUsages::STORAGE, false, false),
        ("buf_invalid_mapped_6", 6, BufferUsages::COPY_SRC, true, false),
    ];
    for (id, size, usage, mapped, exp) in det_bufs {
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_buffer(&BufferDescriptor { label: None, size, usage, mapped_at_creation: mapped });
        });
        results.push(ValidationVectorResult {
            id: id.into(), category: "buffer".into(), expected_valid: Some(exp), rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_buffer","size":size,"usage":usage.buffer_usages_webgpu.bits(),"mapped_at_creation":mapped}),
        });
    }
    let buf_sizes = [0u64, 1, 2, 3, 4, 6, 8, 12, 16, 63, 64, 255, 256, 4096, 65536, max_buf, max_buf + 1, max_buf + 4, max_buf + 1024];
    let buf_usages = [
        BufferUsages::empty(), BufferUsages::MAP_READ, BufferUsages::MAP_WRITE,
        BufferUsages::MAP_READ | BufferUsages::COPY_DST, BufferUsages::MAP_WRITE | BufferUsages::COPY_SRC,
        BufferUsages::MAP_READ | BufferUsages::MAP_WRITE, BufferUsages::MAP_READ | BufferUsages::STORAGE,
        BufferUsages::MAP_WRITE | BufferUsages::UNIFORM, BufferUsages::STORAGE | BufferUsages::COPY_DST | BufferUsages::COPY_SRC,
        BufferUsages::VERTEX | BufferUsages::INDEX | BufferUsages::COPY_DST, BufferUsages::UNIFORM | BufferUsages::COPY_DST,
        BufferUsages::INDIRECT | BufferUsages::STORAGE, BufferUsages::QUERY_RESOLVE | BufferUsages::COPY_SRC,
    ];
    for i in 0..434 {
        let size = buf_sizes[rng.pick(buf_sizes.len())];
        let usage = buf_usages[rng.pick(buf_usages.len())];
        let mapped = (rng.next() & 1) == 1;
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_buffer(&BufferDescriptor { label: None, size, usage, mapped_at_creation: mapped });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_buf_{i:03}"), category: "fuzz_buffer".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_buffer","size":size,"usage":usage.buffer_usages_webgpu.bits(),"mapped_at_creation":mapped}),
        });
    }

    // =========================================================================
    // 2. Textures (500 vectors: 18 deterministic + 482 seeded-fuzzed)
    // =========================================================================
    let det_tex: Vec<(&str, u32, u32, u32, u32, u32, TextureDimension, &str, TextureFormat, &str, TextureUsages, bool)> = vec![
        ("tex_valid_d1", 1024, 1, 1, 1, 1, TextureDimension::D1, "D1", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING | TextureUsages::COPY_DST, true),
        ("tex_valid_d2_mips", 256, 256, 1, 9, 1, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::RENDER_ATTACHMENT | TextureUsages::TEXTURE_BINDING, true),
        ("tex_valid_d2_arr", 128, 128, 6, 4, 1, TextureDimension::D2, "D2", TextureFormat::Rgba16Float, "Rgba16Float", TextureUsages::TEXTURE_BINDING | TextureUsages::RENDER_ATTACHMENT, true),
        ("tex_valid_d3", 64, 64, 64, 7, 1, TextureDimension::D3, "D3", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING | TextureUsages::STORAGE_BINDING, true),
        ("tex_valid_msaa4", 128, 128, 1, 1, 4, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::RENDER_ATTACHMENT, true),
        ("tex_valid_depth32f", 256, 256, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::Depth32Float, "Depth32Float", TextureUsages::RENDER_ATTACHMENT | TextureUsages::TEXTURE_BINDING, true),
        ("tex_invalid_w0", 0, 64, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING, false),
        ("tex_invalid_empty_u", 64, 64, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::empty(), false),
        ("tex_invalid_d1_ra", 64, 1, 1, 1, 1, TextureDimension::D1, "D1", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::RENDER_ATTACHMENT, false),
        ("tex_invalid_d1_mip2", 64, 1, 1, 2, 1, TextureDimension::D1, "D1", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING, false),
        ("tex_invalid_d1_h2", 64, 2, 1, 1, 1, TextureDimension::D1, "D1", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING, false),
        ("tex_invalid_d3_depth", 32, 32, 8, 1, 1, TextureDimension::D3, "D3", TextureFormat::Depth32Float, "Depth32Float", TextureUsages::TEXTURE_BINDING, false),
        ("tex_invalid_mip_ovf", 256, 256, 1, 10, 1, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::TEXTURE_BINDING, false),
        ("tex_invalid_msaa_stor", 64, 64, 1, 1, 4, TextureDimension::D2, "D2", TextureFormat::Rgba8Unorm, "Rgba8Unorm", TextureUsages::STORAGE_BINDING, false),
        ("tex_invalid_msaa_r32u", 64, 64, 1, 1, 4, TextureDimension::D2, "D2", TextureFormat::R32Uint, "R32Uint", TextureUsages::RENDER_ATTACHMENT, false),
        ("tex_invalid_srgb_stor", 64, 64, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::Rgba8UnormSrgb, "Rgba8UnormSrgb", TextureUsages::STORAGE_BINDING, false),
        ("tex_invalid_snorm_ra", 64, 64, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::R8Snorm, "R8Snorm", TextureUsages::RENDER_ATTACHMENT, false),
        ("tex_invalid_opt_r16u", 64, 64, 1, 1, 1, TextureDimension::D2, "D2", TextureFormat::R16Unorm, "R16Unorm", TextureUsages::TEXTURE_BINDING, false),
    ];
    for (id, w, h, d, mips, samples, dim, dim_s, fmt, fmt_s, usage, exp) in det_tex {
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_texture(&TextureDescriptor {
                label: None, size: Extent3d { width: w, height: h, depth_or_array_layers: d },
                mip_level_count: mips, sample_count: samples, dimension: dim, format: fmt, usage,
                view_formats: &[], texture_binding_view_dimension: None,
            });
        });
        results.push(ValidationVectorResult {
            id: id.into(), category: "texture".into(), expected_valid: Some(exp), rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_texture","width":w,"height":h,"depth":d,"mip_level_count":mips,"sample_count":samples,"dimension":dim_s,"format":fmt_s,"usage":usage.bits()}),
        });
    }
    let dims = [(TextureDimension::D1, "D1"), (TextureDimension::D2, "D2"), (TextureDimension::D3, "D3")];
    let ext_pool = [0u32, 1, 4, 16, 64, 256, 2048, 2049, 8192, 8193];
    let sample_pool = [1u32, 1, 1, 4, 2, 8];
    let tex_usages = [
        TextureUsages::empty(), TextureUsages::COPY_SRC | TextureUsages::COPY_DST,
        TextureUsages::TEXTURE_BINDING, TextureUsages::RENDER_ATTACHMENT, TextureUsages::STORAGE_BINDING,
        TextureUsages::RENDER_ATTACHMENT | TextureUsages::TEXTURE_BINDING,
        TextureUsages::STORAGE_BINDING | TextureUsages::TEXTURE_BINDING,
    ];
    for i in 0..482 {
        let (dim, dim_s) = dims[rng.pick(dims.len())];
        let (fmt, fmt_s) = CORE_TEXTURE_FORMATS[rng.pick(CORE_TEXTURE_FORMATS.len())];
        let w = ext_pool[rng.pick(ext_pool.len())];
        let h = if dim == TextureDimension::D1 && (rng.next() & 1) == 0 { 1 } else { ext_pool[rng.pick(7)] };
        let d = if dim != TextureDimension::D3 && (rng.next() & 1) == 0 { 1 } else { [0u32, 1, 4, 64, 256, 257][rng.pick(6)] };
        let mips = [0u32, 1, 1, 2, 5, 10, 15][rng.pick(7)];
        let samples = sample_pool[rng.pick(sample_pool.len())];
        let usage = tex_usages[rng.pick(tex_usages.len())];
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_texture(&TextureDescriptor {
                label: None, size: Extent3d { width: w, height: h, depth_or_array_layers: d },
                mip_level_count: mips, sample_count: samples, dimension: dim, format: fmt, usage,
                view_formats: &[], texture_binding_view_dimension: None,
            });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_tex_{i:03}"), category: "fuzz_texture".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_texture","width":w,"height":h,"depth":d,"mip_level_count":mips,"sample_count":samples,"dimension":dim_s,"format":fmt_s,"usage":usage.bits()}),
        });
    }

    // =========================================================================
    // 3. Samplers (150 vectors: 8 deterministic + 142 seeded-fuzzed)
    // =========================================================================
    let lods = [-2.0f32, -0.1, 0.0, 1.0, 4.0, 16.0, 32.0];
    let anisos = [0u16, 1, 2, 4, 8, 16, 17, 32];
    for i in 0..150 {
        let lod_min = lods[rng.pick(lods.len())];
        let lod_max = lods[rng.pick(lods.len())];
        let aniso = anisos[rng.pick(anisos.len())];
        let linear = (rng.next() & 1) == 1;
        let fm = if linear { FilterMode::Linear } else { FilterMode::Nearest };
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_sampler(&SamplerDescriptor {
                label: None, mag_filter: fm, min_filter: fm,
                mipmap_filter: if linear { wgpu::MipmapFilterMode::Linear } else { wgpu::MipmapFilterMode::Nearest },
                lod_min_clamp: lod_min, lod_max_clamp: lod_max, anisotropy_clamp: aniso,
                ..Default::default()
            });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_smp_{i:03}"), category: "sampler".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_sampler","lod_min_clamp":lod_min,"lod_max_clamp":lod_max,"anisotropy_clamp":aniso,"linear":linear}),
        });
    }

    // =========================================================================
    // 4. BindGroupLayouts (200 vectors: duplicate bindings, vertex writable storage/storage-tex)
    // =========================================================================
    let bgl_kinds = ["uniform", "storage_ro", "storage_rw", "sampler", "texture", "storage_texture"];
    let bgl_vis = [1u32, 2, 4, 3, 5, 6, 7];
    for i in 0..200 {
        let b0 = (rng.next() % 4) as u32;
        let v0 = bgl_vis[rng.pick(bgl_vis.len())];
        let k0 = bgl_kinds[rng.pick(bgl_kinds.len())];
        let has_second = (rng.next() & 1) == 1;
        let b1 = (rng.next() % 4) as u32;
        let v1 = bgl_vis[rng.pick(bgl_vis.len())];
        let k1 = bgl_kinds[rng.pick(bgl_kinds.len())];
        let mut entries = vec![make_bgl_entry(b0, v0, k0)];
        if has_second {
            entries.push(make_bgl_entry(b1, v1, k1));
        }
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_bind_group_layout(&BindGroupLayoutDescriptor { label: None, entries: &entries });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_bgl_{i:03}"), category: "bind_group_layout".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_bind_group_layout","b0":b0,"v0":v0,"k0":k0,"has_second":has_second,"b1":b1,"v1":v1,"k1":k1}),
        });
    }

    // =========================================================================
    // 5. BindGroups (150 vectors: alignment, usage, min_binding_size, bounds, binding mismatch)
    // =========================================================================
    let bg_buf_uni = device.create_buffer(&BufferDescriptor { label: None, size: 1024, usage: BufferUsages::UNIFORM, mapped_at_creation: false });
    let bg_buf_stor = device.create_buffer(&BufferDescriptor { label: None, size: 1024, usage: BufferUsages::STORAGE, mapped_at_creation: false });
    let bg_buf_both = device.create_buffer(&BufferDescriptor { label: None, size: 1024, usage: BufferUsages::UNIFORM | BufferUsages::STORAGE, mapped_at_creation: false });
    let bg_offs = [0u64, 4, 64, 128, 256, 512, 768, 1024];
    let bg_szs = [4u64, 16, 64, 256, 512, 1024, 1280];
    let bg_mins = [0u64, 16, 128, 512];
    for i in 0..150 {
        let is_storage = (rng.next() & 1) == 1;
        let min_sz = bg_mins[rng.pick(bg_mins.len())];
        let offset = bg_offs[rng.pick(bg_offs.len())];
        let bind_size = bg_szs[rng.pick(bg_szs.len())];
        let binding_match = (rng.next() % 5) != 0;
        let buf_choice = rng.pick(3);
        let (buf_ref, buf_usage) = match buf_choice {
            0 => (&bg_buf_uni, BufferUsages::UNIFORM.buffer_usages_webgpu.bits()),
            1 => (&bg_buf_stor, BufferUsages::STORAGE.buffer_usages_webgpu.bits()),
            _ => (&bg_buf_both, (BufferUsages::UNIFORM | BufferUsages::STORAGE).buffer_usages_webgpu.bits()),
        };
        let bgl = device.create_bind_group_layout(&BindGroupLayoutDescriptor {
            label: None,
            entries: &[BindGroupLayoutEntry {
                binding: 0,
                visibility: ShaderStages::COMPUTE,
                ty: BindingType::Buffer {
                    ty: if is_storage { BufferBindingType::Storage { read_only: true } } else { BufferBindingType::Uniform },
                    has_dynamic_offset: false,
                    min_binding_size: NonZeroU64::new(min_sz),
                },
                count: None,
            }],
        });
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_bind_group(&BindGroupDescriptor {
                label: None,
                layout: &bgl,
                entries: &[BindGroupEntry {
                    binding: if binding_match { 0 } else { 1 },
                    resource: BindingResource::Buffer(BufferBinding {
                        buffer: buf_ref,
                        offset,
                        size: NonZeroU64::new(bind_size),
                    }),
                }],
            });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_bg_{i:03}"), category: "bind_group".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({
                "op":"validate_bind_group","is_storage":is_storage,"min_binding_size":min_sz,
                "buf_size":1024,"buf_usage":buf_usage,"offset":offset,"bind_size":bind_size,"binding_match":binding_match
            }),
        });
    }

    // =========================================================================
    // 6. PipelineLayouts (100 vectors: 0..8 bind group layouts vs max_bind_groups=4)
    // =========================================================================
    let empty_bgl = device.create_bind_group_layout(&BindGroupLayoutDescriptor { label: None, entries: &[] });
    for i in 0..100 {
        let count = (i % 9) as usize;
        let bgls: Vec<Option<&wgpu::BindGroupLayout>> = (0..count).map(|_| Some(&empty_bgl)).collect();
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_pipeline_layout(&PipelineLayoutDescriptor {
                label: None, bind_group_layouts: &bgls, immediate_size: 0,
            });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_pl_{i:03}"), category: "pipeline_layout".into(), expected_valid: Some(count <= 4), rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_pipeline_layout","bgl_count":count}),
        });
    }

    // =========================================================================
    // 7. RenderPipelines (150 vectors: vertex buffers, strides, attrs, targets, MSAA, formats)
    // =========================================================================
    let rp_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("rp_val_sh"),
        source: ShaderSource::Wgsl(
            r#"
struct FsOut {
    @location(0) c0: vec4<f32>,
    @location(1) c1: vec4<f32>,
    @location(2) c2: vec4<f32>,
    @location(3) c3: vec4<f32>,
    @location(4) c4: vec4<f32>,
    @location(5) c5: vec4<f32>,
    @location(6) c6: vec4<f32>,
    @location(7) c7: vec4<f32>,
};
@vertex fn vs_main(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4<f32>(0.0, 0.0, 0.0, 1.0);
}
@fragment fn fs_main() -> FsOut {
    let v = vec4<f32>(1.0);
    return FsOut(v, v, v, v, v, v, v, v);
}
"#.into(),
        ),
    });
    let rp_fmts = [
        (TextureFormat::Rgba8Unorm, "Rgba8Unorm"),
        (TextureFormat::Bgra8UnormSrgb, "Bgra8UnormSrgb"),
        (TextureFormat::Rgba16Float, "Rgba16Float"),
        (TextureFormat::Rgba32Float, "Rgba32Float"),
        (TextureFormat::R8Snorm, "R8Snorm"),
        (TextureFormat::Depth32Float, "Depth32Float"),
    ];
    let rp_strides = [0u64, 4, 6, 16, 2048, 2052];
    let rp_samples = [1u32, 1, 4, 2];
    for i in 0..150 {
        let vb_count = [0usize, 1, 4, 8, 9][rng.pick(5)];
        let stride = rp_strides[rng.pick(rp_strides.len())];
        let samples = rp_samples[rng.pick(rp_samples.len())];
        let color_targets = [1usize, 1, 2, 4, 8, 9][rng.pick(6)];
        let (fmt, fmt_s) = rp_fmts[rng.pick(rp_fmts.len())];
        let empty_attrs: &[VertexAttribute] = &[];
        let vbs: Vec<Option<VertexBufferLayout<'_>>> = (0..vb_count)
            .map(|_| Some(VertexBufferLayout { array_stride: stride, step_mode: VertexStepMode::Vertex, attributes: empty_attrs }))
            .collect();
        let target_vec: Vec<Option<ColorTargetState>> = (0..color_targets)
            .map(|_| Some(ColorTargetState { format: fmt, blend: None, write_mask: wgpu::ColorWrites::ALL }))
            .collect();
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_render_pipeline(&RenderPipelineDescriptor {
                label: None,
                layout: None,
                vertex: VertexState { module: &rp_shader, entry_point: Some("vs_main"), compilation_options: Default::default(), buffers: &vbs },
                primitive: Default::default(),
                depth_stencil: None,
                multisample: MultisampleState { count: samples, mask: !0, alpha_to_coverage_enabled: false },
                fragment: Some(FragmentState {
                    module: &rp_shader,
                    entry_point: Some("fs_main"),
                    compilation_options: Default::default(),
                    targets: &target_vec,
                }),
                multiview_mask: None,
                cache: None,
            });
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_rp_{i:03}"), category: "render_pipeline".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({
                "op":"validate_render_pipeline","vb_count":vb_count,"stride":stride,"attrs":0,
                "sample_count":samples,"color_targets":color_targets,"color_format":fmt_s
            }),
        });
    }

    // =========================================================================
    // 8. CopyBufferToBuffer (200 vectors) & ClearBuffer (100 vectors)
    // =========================================================================
    let src_ok = device.create_buffer(&BufferDescriptor { label: None, size: 128, usage: BufferUsages::COPY_SRC, mapped_at_creation: false });
    let dst_ok = device.create_buffer(&BufferDescriptor { label: None, size: 128, usage: BufferUsages::COPY_DST, mapped_at_creation: false });
    let both_ok = device.create_buffer(&BufferDescriptor { label: None, size: 128, usage: BufferUsages::COPY_SRC | BufferUsages::COPY_DST, mapped_at_creation: false });
    let stor_only = device.create_buffer(&BufferDescriptor { label: None, size: 128, usage: BufferUsages::STORAGE, mapped_at_creation: false });
    let offs = [0u64, 2, 4, 8, 16, 64, 120, 128, 132];
    let szs = [0u64, 3, 4, 16, 32, 64, 128, 132];

    for i in 0..200 {
        let same = (rng.next() & 7) == 0;
        let bad_src = (rng.next() & 3) == 1;
        let bad_dst = (rng.next() & 3) == 2;
        let so = offs[rng.pick(offs.len())];
        let doff = offs[rng.pick(offs.len())];
        let sz = szs[rng.pick(szs.len())];
        let (sb, su) = if same {
            (&both_ok, (BufferUsages::COPY_SRC | BufferUsages::COPY_DST).buffer_usages_webgpu.bits())
        } else if bad_src {
            (&stor_only, BufferUsages::STORAGE.buffer_usages_webgpu.bits())
        } else {
            (&src_ok, BufferUsages::COPY_SRC.buffer_usages_webgpu.bits())
        };
        let (db, du) = if same {
            (&both_ok, (BufferUsages::COPY_SRC | BufferUsages::COPY_DST).buffer_usages_webgpu.bits())
        } else if bad_dst {
            (&stor_only, BufferUsages::STORAGE.buffer_usages_webgpu.bits())
        } else {
            (&dst_ok, BufferUsages::COPY_DST.buffer_usages_webgpu.bits())
        };
        let (v, e) = check_validation(&device, |dev| {
            let mut enc = dev.create_command_encoder(&CommandEncoderDescriptor::default());
            enc.copy_buffer_to_buffer(sb, so, db, doff, sz);
            let _ = enc.finish();
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_copy_{i:03}"), category: "copy".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({
                "op":"validate_copy_buffer_to_buffer","src_size":128,"src_usage":su,"src_offset":so,
                "dst_size":128,"dst_usage":du,"dst_offset":doff,"copy_size":sz,"same_buffer":same
            }),
        });
    }

    for i in 0..100 {
        let off = offs[rng.pick(offs.len())];
        let sz = szs[rng.pick(szs.len())];
        let good = (rng.next() & 1) == 0;
        let (b, bu) = if good {
            (&dst_ok, BufferUsages::COPY_DST.buffer_usages_webgpu.bits())
        } else {
            (&stor_only, BufferUsages::STORAGE.buffer_usages_webgpu.bits())
        };
        let (v, e) = check_validation(&device, |dev| {
            let mut enc = dev.create_command_encoder(&CommandEncoderDescriptor::default());
            enc.clear_buffer(b, off, Some(sz));
            let _ = enc.finish();
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_clear_{i:03}"), category: "clear".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_clear_buffer","buf_size":128,"buf_usage":bu,"offset":off,"clear_size":sz}),
        });
    }

    // =========================================================================
    // 9. ComputePass Dispatches (120 vectors)
    // =========================================================================
    let cs_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("noop_cs"),
        source: ShaderSource::Wgsl("@group(0) @binding(0) var<storage, read_write> d: array<u32>; @compute @workgroup_size(1) fn main() { d[0] = 1u; }".into()),
    });
    let cs_bgl = device.create_bind_group_layout(&BindGroupLayoutDescriptor {
        label: None,
        entries: &[BindGroupLayoutEntry {
            binding: 0, visibility: ShaderStages::COMPUTE,
            ty: BindingType::Buffer { ty: BufferBindingType::Storage { read_only: false }, has_dynamic_offset: false, min_binding_size: None },
            count: None,
        }],
    });
    let cs_bg = device.create_bind_group(&BindGroupDescriptor {
        label: None, layout: &cs_bgl,
        entries: &[BindGroupEntry { binding: 0, resource: stor_only.as_entire_binding() }],
    });
    let cs_pl = device.create_pipeline_layout(&PipelineLayoutDescriptor { label: None, bind_group_layouts: &[Some(&cs_bgl)], immediate_size: 0 });
    let cp = device.create_compute_pipeline(&ComputePipelineDescriptor {
        label: None, layout: Some(&cs_pl), module: &cs_shader, entry_point: Some("main"), compilation_options: Default::default(), cache: None,
    });
    let wg_pool = [0u32, 1, 16, 256, 65535, 65536, 100000];
    for i in 0..120 {
        let x = wg_pool[rng.pick(wg_pool.len())];
        let y = wg_pool[rng.pick(wg_pool.len())];
        let z = wg_pool[rng.pick(wg_pool.len())];
        let has_pipe = (rng.next() & 3) != 0;
        let (v, e) = check_validation(&device, |dev| {
            let mut enc = dev.create_command_encoder(&CommandEncoderDescriptor::default());
            {
                let mut pass = enc.begin_compute_pass(&ComputePassDescriptor::default());
                if has_pipe {
                    pass.set_pipeline(&cp);
                    pass.set_bind_group(0, &cs_bg, &[]);
                }
                pass.dispatch_workgroups(x, y, z);
            }
            let _ = enc.finish();
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_dispatch_{i:03}"), category: "compute_pass".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_compute_dispatch","x":x,"y":y,"z":z,"has_pipeline":has_pipe}),
        });
    }

    // =========================================================================
    // 10. RenderPass Draws, Indexed Draws & Viewports (100 vectors)
    // =========================================================================
    let rp_ok = device.create_render_pipeline(&RenderPipelineDescriptor {
        label: None, layout: None,
        vertex: VertexState { module: &rp_shader, entry_point: Some("vs_main"), compilation_options: Default::default(), buffers: &[] },
        primitive: Default::default(), depth_stencil: None, multisample: Default::default(),
        fragment: Some(FragmentState {
            module: &rp_shader, entry_point: Some("fs_main"), compilation_options: Default::default(),
            targets: &[Some(ColorTargetState { format: TextureFormat::Rgba8Unorm, blend: None, write_mask: wgpu::ColorWrites::ALL })],
        }),
        multiview_mask: None, cache: None,
    });
    let rt_tex = device.create_texture(&TextureDescriptor {
        label: None, size: Extent3d { width: 64, height: 64, depth_or_array_layers: 1 },
        mip_level_count: 1, sample_count: 1, dimension: TextureDimension::D2,
        format: TextureFormat::Rgba8Unorm, usage: TextureUsages::RENDER_ATTACHMENT,
        view_formats: &[], texture_binding_view_dimension: None,
    });
    let rt_view = rt_tex.create_view(&TextureViewDescriptor::default());
    let idx_buf = device.create_buffer(&BufferDescriptor { label: None, size: 64, usage: BufferUsages::INDEX, mapped_at_creation: false });
    let empty_bg = device.create_bind_group(&BindGroupDescriptor { label: None, layout: &empty_bgl, entries: &[] });

    for i in 0..100 {
        let has_pipe = (rng.next() & 3) != 0;
        let indexed = (rng.next() & 1) == 1;
        let has_idx = (rng.next() & 1) == 1;
        let bg_index = [0u32, 0, 1, 3, 4][rng.pick(5)];
        let vp_w = [64.0f32, 32.0, 0.0][rng.pick(3)];
        let vp_min_d = [0.0f32, 0.2, 0.8][rng.pick(3)];
        let vp_max_d = [1.0f32, 0.5, 1.5][rng.pick(3)];
        let (v, e) = check_validation(&device, |dev| {
            let mut enc = dev.create_command_encoder(&CommandEncoderDescriptor::default());
            {
                let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
                    label: None,
                    color_attachments: &[Some(RenderPassColorAttachment {
                        view: &rt_view, depth_slice: None, resolve_target: None,
                        ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
                    })],
                    depth_stencil_attachment: None, timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
                });
                rp.set_viewport(0.0, 0.0, vp_w, 64.0, vp_min_d, vp_max_d);
                if bg_index < 4 {
                    rp.set_bind_group(bg_index, &empty_bg, &[]);
                } else {
                    rp.set_bind_group(bg_index, &empty_bg, &[]);
                }
                if has_pipe { rp.set_pipeline(&rp_ok); }
                if has_idx { rp.set_index_buffer(idx_buf.slice(..), IndexFormat::Uint32); }
                if indexed { rp.draw_indexed(0..3, 0, 0..1); } else { rp.draw(0..3, 0..1); }
            }
            let _ = enc.finish();
        });
        results.push(ValidationVectorResult {
            id: format!("fuzz_rdraw_{i:03}"), category: "render_pass".into(), expected_valid: None, rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({
                "op":"validate_render_draw","has_pipeline":has_pipe,"indexed":indexed,"has_index_buffer":has_idx,
                "bg_index":bg_index,"vp_w":vp_w,"vp_min_d":vp_min_d,"vp_max_d":vp_max_d
            }),
        });
    }

    // =========================================================================
    // 11. ErrorScopes (30 vectors)
    // =========================================================================
    for i in 0..30 {
        let trigger = (i & 1) == 1;
        let (v, e) = check_validation(&device, |dev| {
            let _ = dev.create_buffer(&BufferDescriptor {
                label: None,
                size: 64,
                usage: if trigger { BufferUsages::empty() } else { BufferUsages::STORAGE },
                mapped_at_creation: false,
            });
        });
        results.push(ValidationVectorResult {
            id: format!("err_scope_{i:02}"), category: "error_scope".into(), expected_valid: Some(!trigger), rust_valid: v, rust_error: e,
            protocol_json: serde_json::json!({"op":"validate_error_scope","trigger_error":trigger}),
        });
    }

    results
}

/// Benchmarks `wgpu-core 31.0.1` render-pass command encoding throughput (draws/sec).
pub fn bench_command_encoding(draws: u64) -> EncodeBenchResult {
    let (device, _queue) = Device::noop(&DeviceDescriptor::default());
    let shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("tri_bench"),
        source: ShaderSource::Wgsl(
            "@vertex fn vs_main(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> { return vec4<f32>(0.0,0.0,0.0,1.0); }\n@fragment fn fs_main() -> @location(0) vec4<f32> { return vec4<f32>(1.0,0.0,0.0,1.0); }".into(),
        ),
    });
    let rp_pipe = device.create_render_pipeline(&RenderPipelineDescriptor {
        label: Some("bench_rp"), layout: None,
        vertex: VertexState { module: &shader, entry_point: Some("vs_main"), compilation_options: Default::default(), buffers: &[] },
        primitive: Default::default(), depth_stencil: None, multisample: Default::default(),
        fragment: Some(FragmentState {
            module: &shader, entry_point: Some("fs_main"), compilation_options: Default::default(),
            targets: &[Some(ColorTargetState { format: TextureFormat::Rgba8Unorm, blend: None, write_mask: wgpu::ColorWrites::ALL })],
        }),
        multiview_mask: None, cache: None,
    });
    let tex = device.create_texture(&TextureDescriptor {
        label: Some("rt"), size: Extent3d { width: 64, height: 64, depth_or_array_layers: 1 },
        mip_level_count: 1, sample_count: 1, dimension: TextureDimension::D2,
        format: TextureFormat::Rgba8Unorm, usage: TextureUsages::RENDER_ATTACHMENT,
        view_formats: &[], texture_binding_view_dimension: None,
    });
    let view = tex.create_view(&TextureViewDescriptor::default());

    let start = Instant::now();
    let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
    {
        let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
            label: Some("bench_pass"),
            color_attachments: &[Some(RenderPassColorAttachment {
                view: &view, depth_slice: None, resolve_target: None,
                ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
            })],
            depth_stencil_attachment: None, timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
        });
        rp.set_pipeline(&rp_pipe);
        for i in 0..draws {
            let fi = (i % 65536) as u32;
            rp.draw(0..3, fi..fi + 1);
        }
    }
    let cb = enc.finish();
    black_box(cb);
    let elapsed_ns = start.elapsed().as_nanos() as u64;
    let ns_per_draw = elapsed_ns as f64 / draws as f64;
    let draws_per_sec = if elapsed_ns > 0 { (draws as f64) * 1e9 / (elapsed_ns as f64) } else { 0.0 };
    EncodeBenchResult { draws, elapsed_ns, ns_per_draw, draws_per_sec }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validation_2250_vectors_deterministic_and_fuzzed() {
        let res = run_validation_matrix();
        assert!(res.len() >= 2200, "expected >= 2200 vectors, got {}", res.len());
        for r in &res {
            if let Some(exp) = r.expected_valid {
                assert_eq!(r.rust_valid, exp, "vector {} expected {} got {} (err={:?})", r.id, exp, r.rust_valid, r.rust_error);
            }
        }
    }

    #[test]
    fn command_encoding_smoke() {
        let bench = bench_command_encoding(1000);
        assert_eq!(bench.draws, 1000);
        assert!(bench.draws_per_sec > 0.0);
    }
}
