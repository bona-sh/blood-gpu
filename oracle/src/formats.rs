use serde::{Deserialize, Serialize};
use std::hint::black_box;
use std::time::Instant;
use wgpu_types::{AstcBlock, AstcChannel, Limits, TextureAspect, TextureFormat, VertexFormat};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FormatGolden {
    pub format: String,
    pub block_width: u32,
    pub block_height: u32,
    pub block_copy_size: Option<u32>,
    pub components: u8,
    pub is_srgb: bool,
    pub has_color: bool,
    pub has_depth: bool,
    pub has_stencil: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FullFormatGolden {
    pub format: String,
    pub block_width: u32,
    pub block_height: u32,
    pub block_copy_size: Option<u32>,
    pub components: u8,
    pub is_srgb: bool,
    pub has_color: bool,
    pub has_depth: bool,
    pub has_stencil: bool,
    pub is_compressed: bool,
    pub is_bcn: bool,
    pub is_astc: bool,
    pub is_multi_planar: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct VertexFormatGolden {
    pub format: String,
    pub size: u64,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LimitsGolden {
    pub max_texture_dimension_1d: u32,
    pub max_texture_dimension_2d: u32,
    pub max_texture_dimension_3d: u32,
    pub max_texture_array_layers: u32,
    pub max_bind_groups: u32,
    pub max_bindings_per_bind_group: u32,
    pub max_dynamic_uniform_buffers_per_pipeline_layout: u32,
    pub max_dynamic_storage_buffers_per_pipeline_layout: u32,
    pub max_sampled_textures_per_shader_stage: u32,
    pub max_samplers_per_shader_stage: u32,
    pub max_storage_buffers_per_shader_stage: u32,
    pub max_storage_textures_per_shader_stage: u32,
    pub max_uniform_buffers_per_shader_stage: u32,
    pub max_uniform_buffer_binding_size: u64,
    pub max_storage_buffer_binding_size: u64,
    pub max_buffer_size: u64,
    pub min_uniform_buffer_offset_alignment: u32,
    pub min_storage_buffer_offset_alignment: u32,
    pub max_vertex_buffers: u32,
    pub max_vertex_attributes: u32,
    pub max_vertex_buffer_array_stride: u32,
    pub max_color_attachments: u32,
    pub max_color_attachment_bytes_per_sample: u32,
    pub max_compute_workgroup_storage_size: u32,
    pub max_compute_invocations_per_workgroup: u32,
    pub max_compute_workgroup_size_x: u32,
    pub max_compute_workgroup_size_y: u32,
    pub max_compute_workgroup_size_z: u32,
    pub max_compute_workgroups_per_dimension: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FormatBenchResult {
    pub iterations: u64,
    pub elapsed_ns: u64,
    pub ns_per_op: f64,
    pub ops_per_sec: f64,
    pub checksum: u64,
}

pub const CORE_TEXTURE_FORMATS: &[(TextureFormat, &str)] = &[
    (TextureFormat::R8Unorm, "R8Unorm"),
    (TextureFormat::R8Snorm, "R8Snorm"),
    (TextureFormat::R8Uint, "R8Uint"),
    (TextureFormat::R8Sint, "R8Sint"),
    (TextureFormat::R16Uint, "R16Uint"),
    (TextureFormat::R16Sint, "R16Sint"),
    (TextureFormat::R16Unorm, "R16Unorm"),
    (TextureFormat::R16Snorm, "R16Snorm"),
    (TextureFormat::R16Float, "R16Float"),
    (TextureFormat::Rg8Unorm, "Rg8Unorm"),
    (TextureFormat::Rg8Snorm, "Rg8Snorm"),
    (TextureFormat::Rg8Uint, "Rg8Uint"),
    (TextureFormat::Rg8Sint, "Rg8Sint"),
    (TextureFormat::R32Uint, "R32Uint"),
    (TextureFormat::R32Sint, "R32Sint"),
    (TextureFormat::R32Float, "R32Float"),
    (TextureFormat::Rg16Uint, "Rg16Uint"),
    (TextureFormat::Rg16Sint, "Rg16Sint"),
    (TextureFormat::Rg16Unorm, "Rg16Unorm"),
    (TextureFormat::Rg16Snorm, "Rg16Snorm"),
    (TextureFormat::Rg16Float, "Rg16Float"),
    (TextureFormat::Rgba8Unorm, "Rgba8Unorm"),
    (TextureFormat::Rgba8UnormSrgb, "Rgba8UnormSrgb"),
    (TextureFormat::Rgba8Snorm, "Rgba8Snorm"),
    (TextureFormat::Rgba8Uint, "Rgba8Uint"),
    (TextureFormat::Rgba8Sint, "Rgba8Sint"),
    (TextureFormat::Bgra8Unorm, "Bgra8Unorm"),
    (TextureFormat::Bgra8UnormSrgb, "Bgra8UnormSrgb"),
    (TextureFormat::Rgb9e5Ufloat, "Rgb9e5Ufloat"),
    (TextureFormat::Rgb10a2Uint, "Rgb10a2Uint"),
    (TextureFormat::Rgb10a2Unorm, "Rgb10a2Unorm"),
    (TextureFormat::Rg11b10Ufloat, "Rg11b10Ufloat"),
    (TextureFormat::Rg32Uint, "Rg32Uint"),
    (TextureFormat::Rg32Sint, "Rg32Sint"),
    (TextureFormat::Rg32Float, "Rg32Float"),
    (TextureFormat::Rgba16Uint, "Rgba16Uint"),
    (TextureFormat::Rgba16Sint, "Rgba16Sint"),
    (TextureFormat::Rgba16Unorm, "Rgba16Unorm"),
    (TextureFormat::Rgba16Snorm, "Rgba16Snorm"),
    (TextureFormat::Rgba16Float, "Rgba16Float"),
    (TextureFormat::Rgba32Uint, "Rgba32Uint"),
    (TextureFormat::Rgba32Sint, "Rgba32Sint"),
    (TextureFormat::Rgba32Float, "Rgba32Float"),
    (TextureFormat::Stencil8, "Stencil8"),
    (TextureFormat::Depth16Unorm, "Depth16Unorm"),
    (TextureFormat::Depth24Plus, "Depth24Plus"),
    (TextureFormat::Depth24PlusStencil8, "Depth24PlusStencil8"),
    (TextureFormat::Depth32Float, "Depth32Float"),
    (TextureFormat::Depth32FloatStencil8, "Depth32FloatStencil8"),
];

pub fn all_118_texture_formats() -> Vec<(TextureFormat, String)> {
    let mut out: Vec<(TextureFormat, String)> = CORE_TEXTURE_FORMATS
        .iter()
        .map(|(f, n)| (*f, (*n).to_string()))
        .collect();
    let extras: &[(TextureFormat, &str)] = &[
        (TextureFormat::R64Uint, "R64Uint"),
        (TextureFormat::NV12, "NV12"),
        (TextureFormat::P010, "P010"),
        (TextureFormat::Bc1RgbaUnorm, "Bc1RgbaUnorm"),
        (TextureFormat::Bc1RgbaUnormSrgb, "Bc1RgbaUnormSrgb"),
        (TextureFormat::Bc2RgbaUnorm, "Bc2RgbaUnorm"),
        (TextureFormat::Bc2RgbaUnormSrgb, "Bc2RgbaUnormSrgb"),
        (TextureFormat::Bc3RgbaUnorm, "Bc3RgbaUnorm"),
        (TextureFormat::Bc3RgbaUnormSrgb, "Bc3RgbaUnormSrgb"),
        (TextureFormat::Bc4RUnorm, "Bc4RUnorm"),
        (TextureFormat::Bc4RSnorm, "Bc4RSnorm"),
        (TextureFormat::Bc5RgUnorm, "Bc5RgUnorm"),
        (TextureFormat::Bc5RgSnorm, "Bc5RgSnorm"),
        (TextureFormat::Bc6hRgbUfloat, "Bc6hRgbUfloat"),
        (TextureFormat::Bc6hRgbFloat, "Bc6hRgbFloat"),
        (TextureFormat::Bc7RgbaUnorm, "Bc7RgbaUnorm"),
        (TextureFormat::Bc7RgbaUnormSrgb, "Bc7RgbaUnormSrgb"),
        (TextureFormat::Etc2Rgb8Unorm, "Etc2Rgb8Unorm"),
        (TextureFormat::Etc2Rgb8UnormSrgb, "Etc2Rgb8UnormSrgb"),
        (TextureFormat::Etc2Rgb8A1Unorm, "Etc2Rgb8A1Unorm"),
        (TextureFormat::Etc2Rgb8A1UnormSrgb, "Etc2Rgb8A1UnormSrgb"),
        (TextureFormat::Etc2Rgba8Unorm, "Etc2Rgba8Unorm"),
        (TextureFormat::Etc2Rgba8UnormSrgb, "Etc2Rgba8UnormSrgb"),
        (TextureFormat::EacR11Unorm, "EacR11Unorm"),
        (TextureFormat::EacR11Snorm, "EacR11Snorm"),
        (TextureFormat::EacRg11Unorm, "EacRg11Unorm"),
        (TextureFormat::EacRg11Snorm, "EacRg11Snorm"),
    ];
    for (f, n) in extras {
        out.push((*f, (*n).to_string()));
    }
    let astc_blocks = [
        (AstcBlock::B4x4, "4x4"),
        (AstcBlock::B5x4, "5x4"),
        (AstcBlock::B5x5, "5x5"),
        (AstcBlock::B6x5, "6x5"),
        (AstcBlock::B6x6, "6x6"),
        (AstcBlock::B8x5, "8x5"),
        (AstcBlock::B8x6, "8x6"),
        (AstcBlock::B8x8, "8x8"),
        (AstcBlock::B10x5, "10x5"),
        (AstcBlock::B10x6, "10x6"),
        (AstcBlock::B10x8, "10x8"),
        (AstcBlock::B10x10, "10x10"),
        (AstcBlock::B12x10, "12x10"),
        (AstcBlock::B12x12, "12x12"),
    ];
    let astc_channels = [
        (AstcChannel::Unorm, "Unorm"),
        (AstcChannel::UnormSrgb, "UnormSrgb"),
        (AstcChannel::Hdr, "Hdr"),
    ];
    for (block, bname) in astc_blocks {
        for (channel, cname) in astc_channels {
            out.push((
                TextureFormat::Astc { block, channel },
                format!("Astc{bname}{cname}"),
            ));
        }
    }
    out
}

pub const ALL_VERTEX_FORMATS: &[(VertexFormat, &str)] = &[
    (VertexFormat::Uint8, "Uint8"),
    (VertexFormat::Uint8x2, "Uint8x2"),
    (VertexFormat::Uint8x4, "Uint8x4"),
    (VertexFormat::Sint8, "Sint8"),
    (VertexFormat::Sint8x2, "Sint8x2"),
    (VertexFormat::Sint8x4, "Sint8x4"),
    (VertexFormat::Unorm8, "Unorm8"),
    (VertexFormat::Unorm8x2, "Unorm8x2"),
    (VertexFormat::Unorm8x4, "Unorm8x4"),
    (VertexFormat::Snorm8, "Snorm8"),
    (VertexFormat::Snorm8x2, "Snorm8x2"),
    (VertexFormat::Snorm8x4, "Snorm8x4"),
    (VertexFormat::Uint16, "Uint16"),
    (VertexFormat::Uint16x2, "Uint16x2"),
    (VertexFormat::Uint16x4, "Uint16x4"),
    (VertexFormat::Sint16, "Sint16"),
    (VertexFormat::Sint16x2, "Sint16x2"),
    (VertexFormat::Sint16x4, "Sint16x4"),
    (VertexFormat::Unorm16, "Unorm16"),
    (VertexFormat::Unorm16x2, "Unorm16x2"),
    (VertexFormat::Unorm16x4, "Unorm16x4"),
    (VertexFormat::Snorm16, "Snorm16"),
    (VertexFormat::Snorm16x2, "Snorm16x2"),
    (VertexFormat::Snorm16x4, "Snorm16x4"),
    (VertexFormat::Float16, "Float16"),
    (VertexFormat::Float16x2, "Float16x2"),
    (VertexFormat::Float16x4, "Float16x4"),
    (VertexFormat::Float32, "Float32"),
    (VertexFormat::Float32x2, "Float32x2"),
    (VertexFormat::Float32x3, "Float32x3"),
    (VertexFormat::Float32x4, "Float32x4"),
    (VertexFormat::Uint32, "Uint32"),
    (VertexFormat::Uint32x2, "Uint32x2"),
    (VertexFormat::Uint32x3, "Uint32x3"),
    (VertexFormat::Uint32x4, "Uint32x4"),
    (VertexFormat::Sint32, "Sint32"),
    (VertexFormat::Sint32x2, "Sint32x2"),
    (VertexFormat::Sint32x3, "Sint32x3"),
    (VertexFormat::Sint32x4, "Sint32x4"),
    (VertexFormat::Float64, "Float64"),
    (VertexFormat::Float64x2, "Float64x2"),
    (VertexFormat::Float64x3, "Float64x3"),
    (VertexFormat::Float64x4, "Float64x4"),
    (VertexFormat::Unorm10_10_10_2, "Unorm10_10_10_2"),
    (VertexFormat::Unorm8x4Bgra, "Unorm8x4Bgra"),
    (VertexFormat::Snorm10_10_10_2, "Snorm10_10_10_2"),
];

pub fn format_golden(fmt: TextureFormat, name: &str) -> FormatGolden {
    let (bw, bh) = fmt.block_dimensions();
    FormatGolden {
        format: name.to_string(),
        block_width: bw,
        block_height: bh,
        block_copy_size: fmt.block_copy_size(None),
        components: fmt.components(),
        is_srgb: fmt.has_srgb_suffix(),
        has_color: fmt.has_color_aspect(),
        has_depth: fmt.has_depth_aspect(),
        has_stencil: fmt.has_stencil_aspect(),
    }
}

pub fn full_format_golden(fmt: TextureFormat, name: &str) -> FullFormatGolden {
    let (bw, bh) = fmt.block_dimensions();
    FullFormatGolden {
        format: name.to_string(),
        block_width: bw,
        block_height: bh,
        block_copy_size: fmt.block_copy_size(None),
        components: fmt.components(),
        is_srgb: fmt.has_srgb_suffix(),
        has_color: fmt.has_color_aspect(),
        has_depth: fmt.has_depth_aspect(),
        has_stencil: fmt.has_stencil_aspect(),
        is_compressed: fmt.is_compressed(),
        is_bcn: fmt.is_bcn(),
        is_astc: fmt.is_astc(),
        is_multi_planar: fmt.is_multi_planar_format(),
    }
}

pub fn dump_all_formats() -> Vec<FormatGolden> {
    CORE_TEXTURE_FORMATS
        .iter()
        .map(|(fmt, name)| format_golden(*fmt, name))
        .collect()
}

pub fn dump_all_118_formats() -> Vec<FullFormatGolden> {
    all_118_texture_formats()
        .into_iter()
        .map(|(fmt, name)| full_format_golden(fmt, &name))
        .collect()
}

pub fn dump_all_vertex_formats() -> Vec<VertexFormatGolden> {
    ALL_VERTEX_FORMATS
        .iter()
        .map(|(vf, name)| VertexFormatGolden {
            format: (*name).to_string(),
            size: vf.size(),
        })
        .collect()
}

pub fn dump_default_limits() -> LimitsGolden {
    let lim = Limits::default();
    LimitsGolden {
        max_texture_dimension_1d: lim.max_texture_dimension_1d,
        max_texture_dimension_2d: lim.max_texture_dimension_2d,
        max_texture_dimension_3d: lim.max_texture_dimension_3d,
        max_texture_array_layers: lim.max_texture_array_layers,
        max_bind_groups: lim.max_bind_groups,
        max_bindings_per_bind_group: lim.max_bindings_per_bind_group,
        max_dynamic_uniform_buffers_per_pipeline_layout: lim
            .max_dynamic_uniform_buffers_per_pipeline_layout,
        max_dynamic_storage_buffers_per_pipeline_layout: lim
            .max_dynamic_storage_buffers_per_pipeline_layout,
        max_sampled_textures_per_shader_stage: lim.max_sampled_textures_per_shader_stage,
        max_samplers_per_shader_stage: lim.max_samplers_per_shader_stage,
        max_storage_buffers_per_shader_stage: lim.max_storage_buffers_per_shader_stage,
        max_storage_textures_per_shader_stage: lim.max_storage_textures_per_shader_stage,
        max_uniform_buffers_per_shader_stage: lim.max_uniform_buffers_per_shader_stage,
        max_uniform_buffer_binding_size: lim.max_uniform_buffer_binding_size,
        max_storage_buffer_binding_size: lim.max_storage_buffer_binding_size,
        max_buffer_size: lim.max_buffer_size,
        min_uniform_buffer_offset_alignment: lim.min_uniform_buffer_offset_alignment,
        min_storage_buffer_offset_alignment: lim.min_storage_buffer_offset_alignment,
        max_vertex_buffers: lim.max_vertex_buffers,
        max_vertex_attributes: lim.max_vertex_attributes,
        max_vertex_buffer_array_stride: lim.max_vertex_buffer_array_stride,
        max_color_attachments: lim.max_color_attachments,
        max_color_attachment_bytes_per_sample: lim.max_color_attachment_bytes_per_sample,
        max_compute_workgroup_storage_size: lim.max_compute_workgroup_storage_size,
        max_compute_invocations_per_workgroup: lim.max_compute_invocations_per_workgroup,
        max_compute_workgroup_size_x: lim.max_compute_workgroup_size_x,
        max_compute_workgroup_size_y: lim.max_compute_workgroup_size_y,
        max_compute_workgroup_size_z: lim.max_compute_workgroup_size_z,
        max_compute_workgroups_per_dimension: lim.max_compute_workgroups_per_dimension,
    }
}

pub fn bench_format_lookups(iterations: u64) -> FormatBenchResult {
    let formats: Vec<TextureFormat> = CORE_TEXTURE_FORMATS.iter().map(|(f, _)| *f).collect();
    bench_format_slice(&formats, iterations)
}

pub fn bench_all_118_format_lookups(iterations: u64) -> FormatBenchResult {
    let formats: Vec<TextureFormat> = all_118_texture_formats().into_iter().map(|(f, _)| f).collect();
    bench_format_slice(&formats, iterations)
}

fn bench_format_slice(formats: &[TextureFormat], iterations: u64) -> FormatBenchResult {
    let n = formats.len();
    let start = Instant::now();
    let mut checksum: u64 = 0;
    for i in 0..iterations {
        let fmt = formats[(i as usize) % n];
        let bcs = fmt.block_copy_size(None).unwrap_or(0) as u64;
        let comps = fmt.components() as u64;
        let _ = black_box(fmt.block_dimensions());
        let _ = black_box(fmt.has_srgb_suffix());
        checksum = checksum.wrapping_add(bcs + comps);
    }
    let elapsed_ns = start.elapsed().as_nanos() as u64;
    let ns_per_op = elapsed_ns as f64 / iterations as f64;
    let ops_per_sec = if elapsed_ns > 0 {
        (iterations as f64) * 1e9 / (elapsed_ns as f64)
    } else {
        0.0
    };
    FormatBenchResult {
        iterations,
        elapsed_ns,
        ns_per_op,
        ops_per_sec,
        checksum: black_box(checksum),
    }
}

pub fn aspect_block_copy_size(fmt: TextureFormat, aspect: TextureAspect) -> Option<u32> {
    fmt.block_copy_size(Some(aspect))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn golden_118_formats_and_46_vertex_formats() {
        let all = dump_all_118_formats();
        assert_eq!(all.len(), 118);
        let bc1 = all.iter().find(|f| f.format == "Bc1RgbaUnorm").unwrap();
        assert!(bc1.is_compressed && bc1.is_bcn && bc1.block_width == 4 && bc1.block_copy_size == Some(8));
        let astc = all.iter().find(|f| f.format == "Astc12x12Hdr").unwrap();
        assert!(astc.is_compressed && astc.is_astc && astc.block_width == 12 && astc.block_height == 12);
        let nv12 = all.iter().find(|f| f.format == "NV12").unwrap();
        assert!(nv12.is_multi_planar && !nv12.has_color && nv12.block_copy_size.is_none());

        let vfs = dump_all_vertex_formats();
        assert_eq!(vfs.len(), 46);
        assert_eq!(vfs[30].size, 16);
        assert_eq!(vfs[42].size, 32);
        assert_eq!(
            aspect_block_copy_size(TextureFormat::Depth24PlusStencil8, TextureAspect::StencilOnly),
            Some(1)
        );
    }

    #[test]
    fn golden_limits_defaults() {
        let lim = dump_default_limits();
        assert_eq!(lim.max_bind_groups, 4);
        assert_eq!(lim.max_buffer_size, 268_435_456);
        assert_eq!(lim.max_texture_dimension_2d, 8192);
        assert_eq!(lim.max_compute_workgroups_per_dimension, 65535);
    }
}
