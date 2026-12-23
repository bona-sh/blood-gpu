use bytemuck::{Pod, Zeroable};
use serde::{Deserialize, Serialize};
use std::time::Instant;
use wgpu::{
    Backends, BindGroupDescriptor, BindGroupEntry, BindGroupLayoutDescriptor,
    BindGroupLayoutEntry, BindingType, BufferBindingType, BufferDescriptor, BufferUsages, Color,
    ColorTargetState, ColorWrites, CommandEncoderDescriptor, CompareFunction,
    ComputePassDescriptor, ComputePipelineDescriptor, DepthStencilState, DeviceDescriptor,
    Extent3d, FragmentState, Instance, InstanceDescriptor, LoadOp, MapMode, Operations,
    PipelineLayoutDescriptor, PollType, PowerPreference, RenderPassColorAttachment,
    RenderPassDepthStencilAttachment, RenderPassDescriptor, RenderPipelineDescriptor,
    RequestAdapterOptions, ShaderModuleDescriptor, ShaderSource, ShaderStages, StoreOp,
    TexelCopyBufferInfo, TexelCopyBufferLayout, TexelCopyTextureInfo, TextureAspect,
    TextureDescriptor, TextureDimension, TextureFormat, TextureUsages, TextureViewDescriptor,
    VertexState,
};

#[repr(C)]
#[derive(Clone, Copy, Pod, Zeroable)]
struct SaxpyParams {
    alpha: f32,
    count: u32,
    _pad0: u32,
    _pad1: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Pod, Zeroable)]
struct QuadInstance {
    offset: [f32; 4],
    color: [f32; 4],
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct MetalGpuBenchResult {
    pub adapter_name: String,
    pub backend: String,
    // 1. 1M SAXPY
    pub saxpy_1m_elements: usize,
    pub saxpy_1m_verified: bool,
    pub saxpy_1m_max_abs_err: f32,
    pub saxpy_1m_median_ms: f64,
    pub saxpy_1m_effective_gb_s: f64,
    pub saxpy_1m_melems_per_sec: f64,
    // 2. 4M SAXPY
    pub saxpy_4m_elements: usize,
    pub saxpy_4m_verified: bool,
    pub saxpy_4m_max_abs_err: f32,
    pub saxpy_4m_median_ms: f64,
    pub saxpy_4m_effective_gb_s: f64,
    pub saxpy_4m_melems_per_sec: f64,
    // 3. Workgroup shared-memory parallel reduction (262,144 u32s)
    pub reduction_elements: usize,
    pub reduction_verified: bool,
    pub reduction_expected_sum: u64,
    pub reduction_gpu_sum: u64,
    pub reduction_median_ms: f64,
    // 4. 256x256 Triangle render pass golden readback
    pub triangle_width: u32,
    pub triangle_height: u32,
    pub triangle_verified: bool,
    pub triangle_center_rgba: [u8; 4],
    pub triangle_corner_rgba: [u8; 4],
    pub triangle_fnv1a_hash: u64,
    pub triangle_median_ms: f64,
    pub triangle_fps: f64,
    // 5. 512x512 Depth-tested 100-instance quad render pass golden readback
    pub instanced_width: u32,
    pub instanced_height: u32,
    pub instanced_quads: u32,
    pub instanced_verified: bool,
    pub instanced_fnv1a_hash: u64,
    pub instanced_median_ms: f64,
    pub instanced_fps: f64,
}

fn fnv1a64(bytes: &[u8]) -> u64 {
    let mut h: u64 = 0xcbf29ce484222325;
    for &b in bytes {
        h ^= b as u64;
        h = h.wrapping_mul(0x100000001b3);
    }
    h
}

fn run_saxpy(
    device: &wgpu::Device,
    queue: &wgpu::Queue,
    pipe: &wgpu::ComputePipeline,
    bgl: &wgpu::BindGroupLayout,
    n: usize,
    runs: usize,
) -> Result<(bool, f32, f64, f64, f64), String> {
    const ALPHA: f32 = 2.5;
    let byte_len = (n * std::mem::size_of::<f32>()) as u64;
    let x_host: Vec<f32> = (0..n).map(|i| ((i % 1024) as f32) * 0.25 - 128.0).collect();
    let y_init: Vec<f32> = (0..n).map(|i| ((i % 512) as f32) * 0.5 + 1.0).collect();
    let params = SaxpyParams { alpha: ALPHA, count: n as u32, _pad0: 0, _pad1: 0 };

    let param_buf = device.create_buffer(&BufferDescriptor {
        label: Some("saxpy_params"),
        size: std::mem::size_of::<SaxpyParams>() as u64,
        usage: BufferUsages::UNIFORM | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    let x_buf = device.create_buffer(&BufferDescriptor {
        label: Some("saxpy_x"),
        size: byte_len,
        usage: BufferUsages::STORAGE | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    let y_buf = device.create_buffer(&BufferDescriptor {
        label: Some("saxpy_y"),
        size: byte_len,
        usage: BufferUsages::STORAGE | BufferUsages::COPY_DST | BufferUsages::COPY_SRC,
        mapped_at_creation: false,
    });
    let readback_buf = device.create_buffer(&BufferDescriptor {
        label: Some("saxpy_readback"),
        size: byte_len,
        usage: BufferUsages::MAP_READ | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });

    queue.write_buffer(&param_buf, 0, bytemuck::bytes_of(&params));
    queue.write_buffer(&x_buf, 0, bytemuck::cast_slice(&x_host));
    queue.write_buffer(&y_buf, 0, bytemuck::cast_slice(&y_init));

    let bg = device.create_bind_group(&BindGroupDescriptor {
        label: Some("saxpy_bg"),
        layout: bgl,
        entries: &[
            BindGroupEntry { binding: 0, resource: param_buf.as_entire_binding() },
            BindGroupEntry { binding: 1, resource: x_buf.as_entire_binding() },
            BindGroupEntry { binding: 2, resource: y_buf.as_entire_binding() },
        ],
    });

    let workgroups = (n as u32 + 255) / 256;
    {
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut cp = enc.begin_compute_pass(&ComputePassDescriptor::default());
            cp.set_pipeline(pipe);
            cp.set_bind_group(0, &bg, &[]);
            cp.dispatch_workgroups(workgroups, 1, 1);
        }
        enc.copy_buffer_to_buffer(&y_buf, 0, &readback_buf, 0, byte_len);
        queue.submit([enc.finish()]);
        let slice = readback_buf.slice(..);
        let (tx, rx) = std::sync::mpsc::channel();
        slice.map_async(MapMode::Read, move |r| { let _ = tx.send(r); });
        let _ = device.poll(PollType::wait_indefinitely());
        rx.recv().map_err(|e| e.to_string())?.map_err(|e| format!("{e:?}"))?;
    }
    let mut max_err: f32 = 0.0;
    {
        let mapped = readback_buf.slice(..).get_mapped_range().map_err(|e| e.to_string())?;
        let gpu_out: &[f32] = bytemuck::cast_slice(&mapped);
        for i in 0..n {
            let err = (gpu_out[i] - (ALPHA * x_host[i] + y_init[i])).abs();
            if err > max_err { max_err = err; }
        }
    }
    readback_buf.unmap();

    let mut times_ms = Vec::with_capacity(runs.max(1));
    for _ in 0..runs.max(1) {
        let t0 = Instant::now();
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut cp = enc.begin_compute_pass(&ComputePassDescriptor::default());
            cp.set_pipeline(pipe);
            cp.set_bind_group(0, &bg, &[]);
            cp.dispatch_workgroups(workgroups, 1, 1);
        }
        queue.submit([enc.finish()]);
        let _ = device.poll(PollType::wait_indefinitely());
        times_ms.push(t0.elapsed().as_secs_f64() * 1000.0);
    }
    times_ms.sort_by(|a, b| a.total_cmp(b));
    let med = times_ms[times_ms.len() / 2];
    let gb_s = ((n as f64) * 12.0 / 1e9) / (med / 1000.0);
    let melems = ((n as f64) / 1e6) / (med / 1000.0);
    Ok((max_err < 1e-4, max_err, med, gb_s, melems))
}

pub fn run_metal_gpu_oracle_and_bench(
    compute_runs: usize,
    render_runs: usize,
) -> Result<MetalGpuBenchResult, String> {
    let instance = Instance::new(InstanceDescriptor {
        backends: Backends::METAL,
        ..InstanceDescriptor::new_without_display_handle()
    });
    let adapter = pollster::block_on(instance.request_adapter(&RequestAdapterOptions {
        power_preference: PowerPreference::HighPerformance,
        compatible_surface: None,
        force_fallback_adapter: false,
        apply_limit_buckets: false,
    }))
    .map_err(|e| format!("Failed to request Metal adapter: {e}"))?;
    let info = adapter.get_info();
    let (device, queue) = pollster::block_on(adapter.request_device(&DeviceDescriptor {
        label: Some("oracle-metal-device"),
        ..Default::default()
    }))
    .map_err(|e| format!("Failed to request Metal device: {e}"))?;

    // --- 1 & 2. 1M and 4M SAXPY Compute ---
    let saxpy_wgsl = r#"
struct Params { alpha: f32, count: u32, _pad0: u32, _pad1: u32, };
@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> x: array<f32>;
@group(0) @binding(2) var<storage, read_write> y: array<f32>;
@compute @workgroup_size(256)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let i = gid.x;
    if (i < params.count) { y[i] = params.alpha * x[i] + y[i]; }
}
"#;
    let saxpy_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("saxpy"),
        source: ShaderSource::Wgsl(saxpy_wgsl.into()),
    });
    let saxpy_bgl = device.create_bind_group_layout(&BindGroupLayoutDescriptor {
        label: Some("saxpy_bgl"),
        entries: &[
            BindGroupLayoutEntry {
                binding: 0, visibility: ShaderStages::COMPUTE,
                ty: BindingType::Buffer { ty: BufferBindingType::Uniform, has_dynamic_offset: false, min_binding_size: None },
                count: None,
            },
            BindGroupLayoutEntry {
                binding: 1, visibility: ShaderStages::COMPUTE,
                ty: BindingType::Buffer { ty: BufferBindingType::Storage { read_only: true }, has_dynamic_offset: false, min_binding_size: None },
                count: None,
            },
            BindGroupLayoutEntry {
                binding: 2, visibility: ShaderStages::COMPUTE,
                ty: BindingType::Buffer { ty: BufferBindingType::Storage { read_only: false }, has_dynamic_offset: false, min_binding_size: None },
                count: None,
            },
        ],
    });
    let saxpy_pl = device.create_pipeline_layout(&PipelineLayoutDescriptor {
        label: Some("saxpy_pl"),
        bind_group_layouts: &[Some(&saxpy_bgl)],
        immediate_size: 0,
    });
    let saxpy_pipe = device.create_compute_pipeline(&ComputePipelineDescriptor {
        label: Some("saxpy_pipe"),
        layout: Some(&saxpy_pl),
        module: &saxpy_shader,
        entry_point: Some("main"),
        compilation_options: Default::default(),
        cache: None,
    });

    const N1M: usize = 1_048_576;
    const N4M: usize = 4_194_304;
    let (s1_ok, s1_err, s1_ms, s1_gbs, s1_me) =
        run_saxpy(&device, &queue, &saxpy_pipe, &saxpy_bgl, N1M, compute_runs)?;
    let (s4_ok, s4_err, s4_ms, s4_gbs, s4_me) =
        run_saxpy(&device, &queue, &saxpy_pipe, &saxpy_bgl, N4M, compute_runs)?;

    // --- 3. Parallel Workgroup Reduction (262,144 u32s -> 1,024 workgroups of 256) ---
    const RED_N: usize = 262_144;
    const RED_WGS: usize = RED_N / 256;
    let red_in: Vec<u32> = (0..RED_N).map(|i| ((i * 17 + 3) % 100) as u32).collect();
    let expected_sum: u64 = red_in.iter().map(|&v| v as u64).sum();

    let red_wgsl = r#"
@group(0) @binding(0) var<storage, read> src: array<u32>;
@group(0) @binding(1) var<storage, read_write> partials: array<u32>;
var<workgroup> scratch: array<u32, 256>;
@compute @workgroup_size(256)
fn main(@builtin(local_invocation_id) lid: vec3<u32>, @builtin(workgroup_id) wid: vec3<u32>) {
    scratch[lid.x] = src[wid.x * 256u + lid.x];
    workgroupBarrier();
    var stride: u32 = 128u;
    loop {
        if (stride == 0u) { break; }
        if (lid.x < stride) { scratch[lid.x] = scratch[lid.x] + scratch[lid.x + stride]; }
        workgroupBarrier();
        stride = stride >> 1u;
    }
    if (lid.x == 0u) { partials[wid.x] = scratch[0]; }
}
"#;
    let red_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("red"),
        source: ShaderSource::Wgsl(red_wgsl.into()),
    });
    let red_pipe = device.create_compute_pipeline(&ComputePipelineDescriptor {
        label: Some("red_pipe"),
        layout: None,
        module: &red_shader,
        entry_point: Some("main"),
        compilation_options: Default::default(),
        cache: None,
    });
    let red_src_buf = device.create_buffer(&BufferDescriptor {
        label: Some("red_src"),
        size: (RED_N * 4) as u64,
        usage: BufferUsages::STORAGE | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    let red_out_buf = device.create_buffer(&BufferDescriptor {
        label: Some("red_out"),
        size: (RED_WGS * 4) as u64,
        usage: BufferUsages::STORAGE | BufferUsages::COPY_SRC,
        mapped_at_creation: false,
    });
    let red_rb = device.create_buffer(&BufferDescriptor {
        label: Some("red_rb"),
        size: (RED_WGS * 4) as u64,
        usage: BufferUsages::MAP_READ | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    queue.write_buffer(&red_src_buf, 0, bytemuck::cast_slice(&red_in));
    let red_bg = device.create_bind_group(&BindGroupDescriptor {
        label: Some("red_bg"),
        layout: &red_pipe.get_bind_group_layout(0),
        entries: &[
            BindGroupEntry { binding: 0, resource: red_src_buf.as_entire_binding() },
            BindGroupEntry { binding: 1, resource: red_out_buf.as_entire_binding() },
        ],
    });
    {
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut cp = enc.begin_compute_pass(&ComputePassDescriptor::default());
            cp.set_pipeline(&red_pipe);
            cp.set_bind_group(0, &red_bg, &[]);
            cp.dispatch_workgroups(RED_WGS as u32, 1, 1);
        }
        enc.copy_buffer_to_buffer(&red_out_buf, 0, &red_rb, 0, (RED_WGS * 4) as u64);
        queue.submit([enc.finish()]);
        let (tx, rx) = std::sync::mpsc::channel();
        red_rb.slice(..).map_async(MapMode::Read, move |r| { let _ = tx.send(r); });
        let _ = device.poll(PollType::wait_indefinitely());
        rx.recv().map_err(|e| e.to_string())?.map_err(|e| format!("{e:?}"))?;
    }
    let gpu_sum: u64 = {
        let mapped = red_rb.slice(..).get_mapped_range().map_err(|e| e.to_string())?;
        let partials: &[u32] = bytemuck::cast_slice(&mapped);
        partials.iter().map(|&v| v as u64).sum()
    };
    red_rb.unmap();
    let mut red_times = Vec::with_capacity(compute_runs.max(1));
    for _ in 0..compute_runs.max(1) {
        let t0 = Instant::now();
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut cp = enc.begin_compute_pass(&ComputePassDescriptor::default());
            cp.set_pipeline(&red_pipe);
            cp.set_bind_group(0, &red_bg, &[]);
            cp.dispatch_workgroups(RED_WGS as u32, 1, 1);
        }
        queue.submit([enc.finish()]);
        let _ = device.poll(PollType::wait_indefinitely());
        red_times.push(t0.elapsed().as_secs_f64() * 1000.0);
    }
    red_times.sort_by(|a, b| a.total_cmp(b));
    let reduction_median_ms = red_times[red_times.len() / 2];

    // --- 4. 256x256 Triangle Render Pass Golden Readback ---
    const W: u32 = 256;
    const H: u32 = 256;
    let bpr = W * 4;
    let rt_tex = device.create_texture(&TextureDescriptor {
        label: Some("tri_rt"),
        size: Extent3d { width: W, height: H, depth_or_array_layers: 1 },
        mip_level_count: 1,
        sample_count: 1,
        dimension: TextureDimension::D2,
        format: TextureFormat::Rgba8Unorm,
        usage: TextureUsages::RENDER_ATTACHMENT | TextureUsages::COPY_SRC,
        view_formats: &[],
        texture_binding_view_dimension: None,
    });
    let rt_view = rt_tex.create_view(&TextureViewDescriptor::default());
    let fb_rb = device.create_buffer(&BufferDescriptor {
        label: Some("tri_rb"),
        size: (bpr * H) as u64,
        usage: BufferUsages::MAP_READ | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    let tri_wgsl = r#"
struct VsOut { @builtin(position) pos: vec4<f32>, @location(0) color: vec3<f32>, };
@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VsOut {
    var pos = array<vec2<f32>, 3>(vec2<f32>(0.0, 0.8), vec2<f32>(-0.8, -0.8), vec2<f32>(0.8, -0.8));
    var col = array<vec3<f32>, 3>(vec3<f32>(1.0, 0.0, 0.0), vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(0.0, 0.0, 1.0));
    var out: VsOut;
    out.pos = vec4<f32>(pos[idx], 0.0, 1.0);
    out.color = col[idx];
    return out;
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> { return vec4<f32>(in.color, 1.0); }
"#;
    let tri_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("tri_shader"),
        source: ShaderSource::Wgsl(tri_wgsl.into()),
    });
    let tri_pipe = device.create_render_pipeline(&RenderPipelineDescriptor {
        label: Some("tri_pipe"),
        layout: None,
        vertex: VertexState { module: &tri_shader, entry_point: Some("vs_main"), compilation_options: Default::default(), buffers: &[] },
        primitive: Default::default(),
        depth_stencil: None,
        multisample: Default::default(),
        fragment: Some(FragmentState {
            module: &tri_shader,
            entry_point: Some("fs_main"),
            compilation_options: Default::default(),
            targets: &[Some(ColorTargetState { format: TextureFormat::Rgba8Unorm, blend: None, write_mask: ColorWrites::ALL })],
        }),
        multiview_mask: None,
        cache: None,
    });
    {
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
                label: Some("tri_pass"),
                color_attachments: &[Some(RenderPassColorAttachment {
                    view: &rt_view, depth_slice: None, resolve_target: None,
                    ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
                })],
                depth_stencil_attachment: None, timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
            });
            rp.set_pipeline(&tri_pipe);
            rp.draw(0..3, 0..1);
        }
        enc.copy_texture_to_buffer(
            TexelCopyTextureInfo { texture: &rt_tex, mip_level: 0, origin: wgpu::Origin3d::ZERO, aspect: TextureAspect::All },
            TexelCopyBufferInfo { buffer: &fb_rb, layout: TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(bpr), rows_per_image: Some(H) } },
            Extent3d { width: W, height: H, depth_or_array_layers: 1 },
        );
        queue.submit([enc.finish()]);
        let (tx, rx) = std::sync::mpsc::channel();
        fb_rb.slice(..).map_async(MapMode::Read, move |r| { let _ = tx.send(r); });
        let _ = device.poll(PollType::wait_indefinitely());
        rx.recv().map_err(|e| e.to_string())?.map_err(|e| format!("{e:?}"))?;
    }
    let (triangle_center_rgba, triangle_corner_rgba, triangle_fnv1a_hash) = {
        let mapped = fb_rb.slice(..).get_mapped_range().map_err(|e| e.to_string())?;
        let corner = [mapped[0], mapped[1], mapped[2], mapped[3]];
        let ci = ((H / 2) * bpr + (W / 2) * 4) as usize;
        let center = [mapped[ci], mapped[ci + 1], mapped[ci + 2], mapped[ci + 3]];
        (center, corner, fnv1a64(&mapped))
    };
    fb_rb.unmap();
    let triangle_verified = triangle_corner_rgba == [0, 0, 0, 255]
        && triangle_center_rgba[3] == 255
        && triangle_center_rgba[0] > 80;

    let mut tri_times = Vec::with_capacity(render_runs.max(1));
    for _ in 0..render_runs.max(1) {
        let t0 = Instant::now();
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
                label: Some("tri_b"),
                color_attachments: &[Some(RenderPassColorAttachment {
                    view: &rt_view, depth_slice: None, resolve_target: None,
                    ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
                })],
                depth_stencil_attachment: None, timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
            });
            rp.set_pipeline(&tri_pipe);
            rp.draw(0..3, 0..1);
        }
        queue.submit([enc.finish()]);
        let _ = device.poll(PollType::wait_indefinitely());
        tri_times.push(t0.elapsed().as_secs_f64() * 1000.0);
    }
    tri_times.sort_by(|a, b| a.total_cmp(b));
    let triangle_median_ms = tri_times[tri_times.len() / 2];

    // --- 5. 512x512 Depth-Tested 100-Instanced Quad Render Pass ---
    const IW: u32 = 512;
    const IH: u32 = 512;
    const QUADS: u32 = 100;
    let ibpr = IW * 4;
    let irt = device.create_texture(&TextureDescriptor {
        label: Some("inst_rt"),
        size: Extent3d { width: IW, height: IH, depth_or_array_layers: 1 },
        mip_level_count: 1, sample_count: 1, dimension: TextureDimension::D2,
        format: TextureFormat::Rgba8Unorm,
        usage: TextureUsages::RENDER_ATTACHMENT | TextureUsages::COPY_SRC,
        view_formats: &[], texture_binding_view_dimension: None,
    });
    let idepth = device.create_texture(&TextureDescriptor {
        label: Some("inst_depth"),
        size: Extent3d { width: IW, height: IH, depth_or_array_layers: 1 },
        mip_level_count: 1, sample_count: 1, dimension: TextureDimension::D2,
        format: TextureFormat::Depth32Float,
        usage: TextureUsages::RENDER_ATTACHMENT,
        view_formats: &[], texture_binding_view_dimension: None,
    });
    let irt_view = irt.create_view(&TextureViewDescriptor::default());
    let idepth_view = idepth.create_view(&TextureViewDescriptor::default());
    let irb = device.create_buffer(&BufferDescriptor {
        label: Some("inst_rb"),
        size: (ibpr * IH) as u64,
        usage: BufferUsages::MAP_READ | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    let instances: Vec<QuadInstance> = (0..QUADS)
        .map(|i| {
            let row = (i / 10) as f32;
            let col = (i % 10) as f32;
            QuadInstance {
                offset: [-0.85 + col * 0.18, -0.85 + row * 0.18, 0.1 + (i as f32) * 0.008, 0.0],
                color: [col / 10.0, row / 10.0, 1.0 - (i as f32) / 100.0, 1.0],
            }
        })
        .collect();
    let inst_buf = device.create_buffer(&BufferDescriptor {
        label: Some("inst_buf"),
        size: (instances.len() * std::mem::size_of::<QuadInstance>()) as u64,
        usage: BufferUsages::STORAGE | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    });
    queue.write_buffer(&inst_buf, 0, bytemuck::cast_slice(&instances));
    let inst_wgsl = r#"
struct Instance { offset: vec4<f32>, color: vec4<f32>, };
@group(0) @binding(0) var<storage, read> instances: array<Instance>;
struct VsOut { @builtin(position) pos: vec4<f32>, @location(0) color: vec4<f32>, };
@vertex
fn vs_main(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> VsOut {
    var q = array<vec2<f32>, 6>(
        vec2<f32>(-0.07, -0.07), vec2<f32>(0.07, -0.07), vec2<f32>(0.07, 0.07),
        vec2<f32>(-0.07, -0.07), vec2<f32>(0.07, 0.07), vec2<f32>(-0.07, 0.07),
    );
    let inst = instances[iid];
    return VsOut(vec4<f32>(q[vid] + inst.offset.xy, inst.offset.z, 1.0), inst.color);
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> { return in.color; }
"#;
    let inst_shader = device.create_shader_module(ShaderModuleDescriptor {
        label: Some("inst_shader"),
        source: ShaderSource::Wgsl(inst_wgsl.into()),
    });
    let inst_pipe = device.create_render_pipeline(&RenderPipelineDescriptor {
        label: Some("inst_pipe"),
        layout: None,
        vertex: VertexState { module: &inst_shader, entry_point: Some("vs_main"), compilation_options: Default::default(), buffers: &[] },
        primitive: Default::default(),
        depth_stencil: Some(DepthStencilState {
            format: TextureFormat::Depth32Float,
            depth_write_enabled: Some(true),
            depth_compare: Some(CompareFunction::Less),
            stencil: Default::default(),
            bias: Default::default(),
        }),
        multisample: Default::default(),
        fragment: Some(FragmentState {
            module: &inst_shader,
            entry_point: Some("fs_main"),
            compilation_options: Default::default(),
            targets: &[Some(ColorTargetState { format: TextureFormat::Rgba8Unorm, blend: None, write_mask: ColorWrites::ALL })],
        }),
        multiview_mask: None,
        cache: None,
    });
    let inst_bg = device.create_bind_group(&BindGroupDescriptor {
        label: Some("inst_bg"),
        layout: &inst_pipe.get_bind_group_layout(0),
        entries: &[BindGroupEntry { binding: 0, resource: inst_buf.as_entire_binding() }],
    });
    {
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
                label: Some("inst_pass"),
                color_attachments: &[Some(RenderPassColorAttachment {
                    view: &irt_view, depth_slice: None, resolve_target: None,
                    ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
                })],
                depth_stencil_attachment: Some(RenderPassDepthStencilAttachment {
                    view: &idepth_view,
                    depth_ops: Some(Operations { load: LoadOp::Clear(1.0), store: StoreOp::Store }),
                    stencil_ops: None,
                }),
                timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
            });
            rp.set_pipeline(&inst_pipe);
            rp.set_bind_group(0, &inst_bg, &[]);
            rp.draw(0..6, 0..QUADS);
        }
        enc.copy_texture_to_buffer(
            TexelCopyTextureInfo { texture: &irt, mip_level: 0, origin: wgpu::Origin3d::ZERO, aspect: TextureAspect::All },
            TexelCopyBufferInfo { buffer: &irb, layout: TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(ibpr), rows_per_image: Some(IH) } },
            Extent3d { width: IW, height: IH, depth_or_array_layers: 1 },
        );
        queue.submit([enc.finish()]);
        let (tx, rx) = std::sync::mpsc::channel();
        irb.slice(..).map_async(MapMode::Read, move |r| { let _ = tx.send(r); });
        let _ = device.poll(PollType::wait_indefinitely());
        rx.recv().map_err(|e| e.to_string())?.map_err(|e| format!("{e:?}"))?;
    }
    let (instanced_verified, instanced_fnv1a_hash) = {
        let mapped = irb.slice(..).get_mapped_range().map_err(|e| e.to_string())?;
        let lit = mapped.chunks_exact(4).filter(|px| px[0] > 0 || px[1] > 0 || px[2] > 0).count();
        (lit > 20_000, fnv1a64(&mapped))
    };
    irb.unmap();
    let mut inst_times = Vec::with_capacity(render_runs.max(1));
    for _ in 0..render_runs.max(1) {
        let t0 = Instant::now();
        let mut enc = device.create_command_encoder(&CommandEncoderDescriptor::default());
        {
            let mut rp = enc.begin_render_pass(&RenderPassDescriptor {
                label: Some("inst_b"),
                color_attachments: &[Some(RenderPassColorAttachment {
                    view: &irt_view, depth_slice: None, resolve_target: None,
                    ops: Operations { load: LoadOp::Clear(Color::BLACK), store: StoreOp::Store },
                })],
                depth_stencil_attachment: Some(RenderPassDepthStencilAttachment {
                    view: &idepth_view,
                    depth_ops: Some(Operations { load: LoadOp::Clear(1.0), store: StoreOp::Store }),
                    stencil_ops: None,
                }),
                timestamp_writes: None, occlusion_query_set: None, multiview_mask: None,
            });
            rp.set_pipeline(&inst_pipe);
            rp.set_bind_group(0, &inst_bg, &[]);
            rp.draw(0..6, 0..QUADS);
        }
        queue.submit([enc.finish()]);
        let _ = device.poll(PollType::wait_indefinitely());
        inst_times.push(t0.elapsed().as_secs_f64() * 1000.0);
    }
    inst_times.sort_by(|a, b| a.total_cmp(b));
    let instanced_median_ms = inst_times[inst_times.len() / 2];

    Ok(MetalGpuBenchResult {
        adapter_name: info.name,
        backend: format!("{:?}", info.backend),
        saxpy_1m_elements: N1M,
        saxpy_1m_verified: s1_ok,
        saxpy_1m_max_abs_err: s1_err,
        saxpy_1m_median_ms: s1_ms,
        saxpy_1m_effective_gb_s: s1_gbs,
        saxpy_1m_melems_per_sec: s1_me,
        saxpy_4m_elements: N4M,
        saxpy_4m_verified: s4_ok,
        saxpy_4m_max_abs_err: s4_err,
        saxpy_4m_median_ms: s4_ms,
        saxpy_4m_effective_gb_s: s4_gbs,
        saxpy_4m_melems_per_sec: s4_me,
        reduction_elements: RED_N,
        reduction_verified: gpu_sum == expected_sum,
        reduction_expected_sum: expected_sum,
        reduction_gpu_sum: gpu_sum,
        reduction_median_ms,
        triangle_width: W,
        triangle_height: H,
        triangle_verified,
        triangle_center_rgba,
        triangle_corner_rgba,
        triangle_fnv1a_hash,
        triangle_median_ms,
        triangle_fps: 1000.0 / triangle_median_ms,
        instanced_width: IW,
        instanced_height: IH,
        instanced_quads: QUADS,
        instanced_verified,
        instanced_fnv1a_hash,
        instanced_median_ms,
        instanced_fps: 1000.0 / instanced_median_ms,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn metal_gpu_5_workloads_golden() {
        let res = run_metal_gpu_oracle_and_bench(3, 3).expect("Metal GPU run must succeed");
        assert!(res.saxpy_1m_verified, "1M SAXPY err={}", res.saxpy_1m_max_abs_err);
        assert!(res.saxpy_4m_verified, "4M SAXPY err={}", res.saxpy_4m_max_abs_err);
        assert!(res.reduction_verified, "Reduction {} != {}", res.reduction_gpu_sum, res.reduction_expected_sum);
        assert!(res.triangle_verified);
        assert!(res.instanced_verified);
    }
}
