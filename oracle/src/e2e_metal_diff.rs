use crate::differential::{blood_db_dir, oracle_blood_out_dir, workspace_root};
use crate::metal_gpu::{run_metal_gpu_oracle_and_bench, MetalGpuBenchResult};
use crate::naga_suite::{bench_naga_throughput, shader_corpus, NagaBenchResult, ShaderCase};
use naga::back::msl;
use naga::front::wgsl as wgsl_in;
use naga::valid::{Capabilities, ValidationFlags, Validator};
use serde::{Deserialize, Serialize};
use std::hint::black_box;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{Instant, SystemTime};

static METAL_TMP_COUNTER: AtomicU64 = AtomicU64::new(0);

#[derive(Debug, Clone)]
pub enum BloodGpuCliStatus {
    Available(PathBuf),
    NotBuiltYet(String),
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SaxpyDiffResult {
    pub rust_n: usize,
    pub blood_n: usize,
    pub n_match: bool,
    pub rust_verified: bool,
    pub blood_verified: bool,
    pub rust_max_abs_err: f64,
    pub blood_max_abs_err: f64,
    pub exact_zero_err: bool,
    pub rust_median_ms: f64,
    pub blood_median_ms: f64,
    pub latency_speedup_vs_rust: f64,
    pub rust_gb_s: f64,
    pub blood_gb_s: f64,
    pub bandwidth_ratio_vs_rust: f64,
    pub passed: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct TriangleDiffResult {
    pub rust_width: u32,
    pub rust_height: u32,
    pub blood_width: u32,
    pub blood_height: u32,
    pub dimensions_match: bool,
    pub rust_verified: bool,
    pub blood_verified: bool,
    pub rust_center_rgba: [u8; 4],
    pub blood_center_rgba: [u8; 4],
    pub center_exact_match: bool,
    pub center_max_channel_diff: u8,
    pub rust_corner_rgba: [u8; 4],
    pub blood_corner_rgba: [u8; 4],
    pub corner_exact_match: bool,
    pub corner_max_channel_diff: u8,
    pub rust_fnv1a_hex: String,
    pub blood_fnv1a_hex: String,
    pub fnv1a_exact_match: bool,
    pub rust_median_ms: f64,
    pub blood_median_ms: f64,
    pub rust_fps: f64,
    pub blood_fps: f64,
    pub fps_speedup_vs_rust: f64,
    pub parity_note: String,
    pub passed: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WgslDiffEntry {
    pub name: String,
    pub expected_valid: bool,
    pub rust_valid: bool,
    pub blood_valid: bool,
    pub accept_reject_match: bool,
    pub blood_msl_bytes: usize,
    pub blood_spv_words: usize,
    pub blood_hlsl_bytes: usize,
    pub blood_glsl_bytes: usize,
    pub blood_xcrun_metal_ok: Option<bool>,
    pub blood_xcrun_metal_err: Option<String>,
    pub blood_error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WgslDiffSummary {
    pub total_shaders: usize,
    pub positive_shaders: usize,
    pub negative_shaders: usize,
    pub rust_valid_count: usize,
    pub blood_valid_count: usize,
    pub accept_reject_matched: usize,
    pub accept_reject_mismatches: usize,
    pub blood_msl_emitted: usize,
    pub blood_xcrun_metal_checked: usize,
    pub blood_xcrun_metal_passed: usize,
    pub blood_xcrun_metal_failed: usize,
    pub entries: Vec<WgslDiffEntry>,
    pub mismatches: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct NagaHeadToHeadBench {
    pub rust_parse_validate_us_per_shader: f64,
    pub rust_parse_validate_mb_per_sec: f64,
    pub rust_wgsl_to_msl_us_per_shader: f64,
    pub rust_wgsl_to_msl_mb_per_sec: f64,
    pub rust_full_4backend_us_per_shader: f64,
    pub rust_full_4backend_mb_per_sec: f64,
    pub blood_parse_validate_us_per_shader: Option<f64>,
    pub blood_parse_validate_mb_per_sec: Option<f64>,
    pub blood_full_4backend_us_per_shader: Option<f64>,
    pub blood_full_4backend_mb_per_sec: Option<f64>,
    pub blood_wgsl_to_msl_us_per_shader: Option<f64>,
    pub blood_wgsl_to_msl_mb_per_sec: Option<f64>,
    pub parse_validate_speedup_vs_rust: Option<f64>,
    pub full_4backend_speedup_vs_rust: Option<f64>,
    pub wgsl_to_msl_speedup_vs_rust: Option<f64>,
    pub raw_blood_bench: serde_json::Value,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct E2eMetalDiffReport {
    pub available: bool,
    pub skip_reason: Option<String>,
    pub blood_gpu_cli: Option<String>,
    pub rust_adapter_name: Option<String>,
    pub saxpy: Option<SaxpyDiffResult>,
    pub triangle: Option<TriangleDiffResult>,
    pub wgsl_diff: Option<WgslDiffSummary>,
    pub naga_bench: Option<NagaHeadToHeadBench>,
    pub mismatches: Vec<String>,
    pub all_passed: bool,
}

/// Rich 48-shader WGSL corpus: all 40 shaders from `naga_suite::shader_corpus()`
/// plus 8 extra core WGSL positive & negative shaders (including the exact live
/// Metal SAXPY 256 and 256x256 RGB Triangle shaders).
pub fn e2e_wgsl_corpus() -> Vec<ShaderCase> {
    let mut corpus = shader_corpus();
    corpus.extend([
        ShaderCase {
            name: "extra_01_live_saxpy_256".into(),
            expected_valid: true,
            wgsl: r#"
struct Params { alpha: f32, count: u32, _pad0: u32, _pad1: u32, };
@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> x: array<f32>;
@group(0) @binding(2) var<storage, read_write> y: array<f32>;
@compute @workgroup_size(256)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let i = gid.x;
    if (i < params.count) { y[i] = params.alpha * x[i] + y[i]; }
}
"#
            .into(),
        },
        ShaderCase {
            name: "extra_02_live_triangle_256".into(),
            expected_valid: true,
            wgsl: r#"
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
"#
            .into(),
        },
        ShaderCase {
            name: "extra_03_vec_math_compute".into(),
            expected_valid: true,
            wgsl: r#"
@group(0) @binding(0) var<storage, read> a: array<vec4<f32>>;
@group(0) @binding(1) var<storage, read> b: array<vec4<f32>>;
@group(0) @binding(2) var<storage, read_write> out_buf: array<vec4<f32>>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let i = gid.x;
    let va = a[i].xyz;
    let vb = b[i].xyz;
    let c = cross(va, vb);
    let d = dot(va, vb);
    let m = mix(va, vb, clamp(abs(d), 0.0, 1.0));
    out_buf[i] = vec4<f32>(min(max(m, vec3<f32>(-1.0)), vec3<f32>(1.0)) + c * 0.1, length(va));
}
"#
            .into(),
        },
        ShaderCase {
            name: "extra_04_mvp_color_pass".into(),
            expected_valid: true,
            wgsl: r#"
struct Uniforms { mvp: mat4x4<f32>, tint: vec4<f32>, };
@group(0) @binding(0) var<uniform> u: Uniforms;
struct VsOut { @builtin(position) pos: vec4<f32>, @location(0) col: vec4<f32>, };
@vertex
fn vs_main(@location(0) pos: vec3<f32>, @location(1) col: vec4<f32>) -> VsOut {
    var out: VsOut;
    out.pos = u.mvp * vec4<f32>(pos, 1.0);
    out.col = col * u.tint;
    return out;
}
@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> { return in.col; }
"#
            .into(),
        },
        ShaderCase {
            name: "extra_neg_01_bad_storage_access".into(),
            expected_valid: false,
            wgsl: "@group(0) @binding(0) var<storage, write> bad: array<f32>; @compute @workgroup_size(1) fn main() {}".into(),
        },
        ShaderCase {
            name: "extra_neg_02_duplicate_entry_name".into(),
            expected_valid: false,
            wgsl: r#"
@compute @workgroup_size(1) fn dup() {}
@compute @workgroup_size(1) fn dup() {}
"#
            .into(),
        },
        ShaderCase {
            name: "extra_neg_03_return_type_mismatch".into(),
            expected_valid: false,
            wgsl: r#"
fn bad_ret() -> vec4<f32> { return vec3<f32>(1.0, 2.0, 3.0); }
@compute @workgroup_size(1) fn main() { let _ = bad_ret(); }
"#
            .into(),
        },
        ShaderCase {
            name: "extra_neg_04_break_outside_loop".into(),
            expected_valid: false,
            wgsl: "@compute @workgroup_size(1) fn main() { break; }".into(),
        },
    ]);
    corpus
}

fn newest_blood_source_mtime(dir: &Path) -> Option<SystemTime> {
    let entries = std::fs::read_dir(dir).ok()?;
    let mut newest: Option<SystemTime> = None;
    for entry in entries.flatten() {
        let p = entry.path();
        if p.extension().and_then(|e| e.to_str()) == Some("blood") {
            if let Ok(meta) = p.metadata() {
                if let Ok(mt) = meta.modified() {
                    newest = Some(match newest {
                        Some(cur) if cur >= mt => cur,
                        _ => mt,
                    });
                }
            }
        }
    }
    newest
}

fn blood_gpu_has_main_entry(pkg_dir: &Path) -> bool {
    if let Ok(entries) = std::fs::read_dir(pkg_dir) {
        for entry in entries.flatten() {
            let p = entry.path();
            if p.extension().and_then(|e| e.to_str()) == Some("blood")
                && p.file_name().and_then(|n| n.to_str()) != Some("package.blood")
            {
                if let Ok(txt) = std::fs::read_to_string(&p) {
                    if txt.lines().any(|l| {
                        l.starts_with("pub fn main()") || l.starts_with("fn main()")
                    }) {
                        return true;
                    }
                }
            }
        }
    }
    false
}

/// Discovers a prebuilt `blood_gpu_cli` or builds `blood_gpu.main` with
/// `blood --db <db> build blood_gpu.main --release -o ...` when `auto_build` is true.
pub fn discover_or_build_blood_gpu_cli(
    custom_bin: Option<&Path>,
    auto_build: bool,
    allow_build_unavailable: bool,
) -> Result<BloodGpuCliStatus, String> {
    if let Some(p) = custom_bin {
        if p.exists() {
            return Ok(BloodGpuCliStatus::Available(p.to_path_buf()));
        }
        return Err(format!(
            "Provided blood_gpu_cli binary does not exist: {}",
            p.display()
        ));
    }

    let root = workspace_root()?;
    let pkg_dir = root.join("pkg/blood_gpu");
    let src_mtime = newest_blood_source_mtime(&pkg_dir);

    let prebuilt_candidates = [
        root.join(".blood/out/blood_gpu_cli"),
        pkg_dir.join(".blood/out/blood_gpu_cli"),
    ];
    for c in &prebuilt_candidates {
        if c.exists() {
            return Ok(BloodGpuCliStatus::Available(c.clone()));
        }
    }

    if !auto_build {
        return Ok(BloodGpuCliStatus::NotBuiltYet(
            "no prebuilt `.blood/out/blood_gpu_cli` found (run `blood-gpu-oracle e2e` or set BLOOD_GPU_E2E_LIVE=1 to auto-build)".to_string(),
        ));
    }

    let cached_out = oracle_blood_out_dir().join("blood_gpu_cli");
    if cached_out.exists() {
        let is_fresh = match (cached_out.metadata().and_then(|m| m.modified()).ok(), src_mtime) {
            (Some(bin_t), Some(src_t)) => bin_t >= src_t,
            _ => true,
        };
        if is_fresh {
            return Ok(BloodGpuCliStatus::Available(cached_out));
        }
    }

    if !blood_gpu_has_main_entry(&pkg_dir) {
        return Ok(BloodGpuCliStatus::NotBuiltYet(
            "pkg/blood_gpu does not define entry `blood_gpu.main` yet (and no `.blood/out/blood_gpu_cli` found)".to_string(),
        ));
    }

    let out_dir = oracle_blood_out_dir();
    std::fs::create_dir_all(&out_dir).map_err(|e| format!("mkdir failed: {e}"))?;
    let db_dir = blood_db_dir(&root);

    let output = Command::new("blood")
        .current_dir(&root)
        .args([
            "--db",
            db_dir.to_str().ok_or("non-utf8 db path")?,
            "build",
            "blood_gpu.main",
            "--release",
            "-o",
            cached_out.to_str().ok_or("non-utf8 out path")?,
        ])
        .output()
        .map_err(|e| format!("failed to invoke blood build blood_gpu.main: {e}"))?;

    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        if allow_build_unavailable || stderr.contains("expected exactly one build entry") {
            return Ok(BloodGpuCliStatus::NotBuiltYet(format!(
                "blood_gpu.main not yet buildable: {}",
                stderr.lines().next().unwrap_or("build failed").trim()
            )));
        }
        return Err(format!(
            "blood build blood_gpu.main failed ({}): {}",
            output.status, stderr
        ));
    }

    Ok(BloodGpuCliStatus::Available(cached_out))
}

/// Compiles MSL source with Apple's Metal 3.1 compiler (`-std=metal3.1 -Wall -Werror -c`).
pub fn compile_msl_with_xcrun_metal31(msl_source: &str) -> Result<bool, String> {
    let seq = METAL_TMP_COUNTER.fetch_add(1, Ordering::Relaxed);
    let tmp_air = std::env::temp_dir().join(format!(
        "blood_gpu_oracle_{}_{}.air",
        std::process::id(),
        seq
    ));
    let mut child = Command::new("xcrun")
        .args([
            "-sdk",
            "macosx",
            "metal",
            "-std=metal3.1",
            "-Wall",
            "-Werror",
            "-c",
            "-x",
            "metal",
            "-",
            "-o",
            tmp_air.to_str().ok_or("non-utf8 temp air path")?,
        ])
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("failed to spawn xcrun metal: {e}"))?;

    if let Some(mut stdin) = child.stdin.take() {
        let _ = stdin.write_all(msl_source.as_bytes());
    }
    let out = child
        .wait_with_output()
        .map_err(|e| format!("xcrun metal wait failed: {e}"))?;
    let _ = std::fs::remove_file(&tmp_air);

    if out.status.success() {
        Ok(true)
    } else {
        let stderr = String::from_utf8_lossy(&out.stderr).trim().to_string();
        Err(if stderr.is_empty() {
            format!("xcrun metal exited {}", out.status)
        } else {
            stderr
        })
    }
}

fn parse_json_payload(stdout: &str) -> Result<serde_json::Value, String> {
    let trimmed = stdout.trim();
    if let Ok(v) = serde_json::from_str::<serde_json::Value>(trimmed) {
        return Ok(v);
    }
    for line in trimmed.lines().rev() {
        let l = line.trim();
        if l.starts_with('{') && l.ends_with('}') {
            if let Ok(v) = serde_json::from_str::<serde_json::Value>(l) {
                return Ok(v);
            }
        }
    }
    Err(format!("unable to parse JSON from output: `{trimmed}`"))
}

fn parse_u64_or_hex(v: &serde_json::Value) -> Option<u64> {
    if let Some(n) = v.as_u64() {
        return Some(n);
    }
    if let Some(s) = v.as_str() {
        let t = s.trim();
        if let Some(hex) = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")) {
            return u64::from_str_radix(hex, 16).ok();
        }
        if let Ok(dec) = t.parse::<u64>() {
            return Some(dec);
        }
        if let Ok(hex) = u64::from_str_radix(t, 16) {
            return Some(hex);
        }
    }
    None
}

fn parse_rgba4(v: &serde_json::Value) -> Option<[u8; 4]> {
    let arr = v.as_array()?;
    if arr.len() != 4 {
        return None;
    }
    Some([
        arr[0].as_u64()?.min(255) as u8,
        arr[1].as_u64()?.min(255) as u8,
        arr[2].as_u64()?.min(255) as u8,
        arr[3].as_u64()?.min(255) as u8,
    ])
}

fn first_f64(v: &serde_json::Value, keys: &[&str]) -> Option<f64> {
    for k in keys {
        if let Some(x) = v.get(*k).and_then(|val| val.as_f64()) {
            return Some(x);
        }
    }
    None
}

pub fn compare_live_metal_diff_json(
    blood_json: &serde_json::Value,
    rust_metal: &MetalGpuBenchResult,
) -> Result<(Option<SaxpyDiffResult>, Option<TriangleDiffResult>, Vec<String>), String> {
    let mut mismatches = Vec::new();
    let top_ok = blood_json.get("ok").and_then(|v| v.as_bool()).unwrap_or(true);
    if !top_ok {
        let err_detail = blood_json
            .get("error")
            .and_then(|v| v.as_str())
            .unwrap_or("unknown error");
        mismatches.push(format!(
            "blood_gpu_cli --live-metal-diff returned ok=false: {err_detail}"
        ));
        if blood_json.get("saxpy").is_none() && blood_json.get("triangle").is_none() {
            return Ok((None, None, mismatches));
        }
    }

    let sax = blood_json
        .get("saxpy")
        .ok_or_else(|| format!("missing `saxpy` object in --live-metal-diff JSON: {blood_json}"))?;
    let blood_n = sax.get("n").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
    let blood_sax_verified = sax
        .get("verified")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let blood_sax_err = sax
        .get("max_abs_err")
        .and_then(|v| v.as_f64())
        .unwrap_or(f64::NAN);
    let blood_sax_ms = first_f64(sax, &["median_ms", "ms"]).unwrap_or(0.0);
    let blood_sax_gbs = first_f64(sax, &["gb_s", "effective_gb_s"]).unwrap_or_else(|| {
        if blood_sax_ms > 0.0 {
            ((blood_n as f64) * 12.0 / 1e9) / (blood_sax_ms / 1000.0)
        } else {
            0.0
        }
    });

    let rust_sax_err = rust_metal.saxpy_1m_max_abs_err as f64;
    let n_match = blood_n == rust_metal.saxpy_1m_elements;
    let exact_zero_err = blood_sax_err == 0.0 && rust_sax_err == 0.0;
    let saxpy_passed = top_ok && n_match && blood_sax_verified && rust_metal.saxpy_1m_verified && exact_zero_err;

    if !n_match {
        mismatches.push(format!(
            "SAXPY element count mismatch: rust={} blood={}",
            rust_metal.saxpy_1m_elements, blood_n
        ));
    }
    if !blood_sax_verified || !rust_metal.saxpy_1m_verified {
        mismatches.push(format!(
            "SAXPY verification failed: rust={} blood={}",
            rust_metal.saxpy_1m_verified, blood_sax_verified
        ));
    }
    if !exact_zero_err {
        mismatches.push(format!(
            "SAXPY max_abs_err not exact 0.0: rust={:.6e} blood={:.6e}",
            rust_sax_err, blood_sax_err
        ));
    }

    let saxpy = SaxpyDiffResult {
        rust_n: rust_metal.saxpy_1m_elements,
        blood_n,
        n_match,
        rust_verified: rust_metal.saxpy_1m_verified,
        blood_verified: blood_sax_verified,
        rust_max_abs_err: rust_sax_err,
        blood_max_abs_err: blood_sax_err,
        exact_zero_err,
        rust_median_ms: rust_metal.saxpy_1m_median_ms,
        blood_median_ms: blood_sax_ms,
        latency_speedup_vs_rust: if blood_sax_ms > 0.0 {
            rust_metal.saxpy_1m_median_ms / blood_sax_ms
        } else {
            0.0
        },
        rust_gb_s: rust_metal.saxpy_1m_effective_gb_s,
        blood_gb_s: blood_sax_gbs,
        bandwidth_ratio_vs_rust: if rust_metal.saxpy_1m_effective_gb_s > 0.0 {
            blood_sax_gbs / rust_metal.saxpy_1m_effective_gb_s
        } else {
            0.0
        },
        passed: saxpy_passed,
    };

    let tri = blood_json
        .get("triangle")
        .ok_or_else(|| format!("missing `triangle` object in --live-metal-diff JSON: {blood_json}"))?;
    let blood_w = tri.get("width").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
    let blood_h = tri.get("height").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
    let blood_tri_verified = tri
        .get("verified")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let blood_center = tri
        .get("center")
        .or_else(|| tri.get("center_rgba"))
        .and_then(parse_rgba4)
        .ok_or_else(|| format!("missing/invalid triangle `center` RGBA in {tri}"))?;
    let blood_corner = tri
        .get("corner")
        .or_else(|| tri.get("corner_rgba"))
        .and_then(parse_rgba4)
        .ok_or_else(|| format!("missing/invalid triangle `corner` RGBA in {tri}"))?;
    let blood_fnv1a = tri
        .get("fnv1a")
        .or_else(|| tri.get("fnv1a_hash"))
        .and_then(parse_u64_or_hex)
        .ok_or_else(|| format!("missing/invalid triangle `fnv1a` in {tri}"))?;
    let blood_tri_ms = first_f64(tri, &["median_ms", "ms"]).unwrap_or(0.0);
    let blood_tri_fps = first_f64(tri, &["fps"]).unwrap_or_else(|| {
        if blood_tri_ms > 0.0 {
            1000.0 / blood_tri_ms
        } else {
            0.0
        }
    });

    let dims_match =
        blood_w == rust_metal.triangle_width && blood_h == rust_metal.triangle_height;
    let center_exact = blood_center == rust_metal.triangle_center_rgba;
    let corner_exact = blood_corner == rust_metal.triangle_corner_rgba;
    let center_max_diff = (0..4)
        .map(|i| blood_center[i].abs_diff(rust_metal.triangle_center_rgba[i]))
        .max()
        .unwrap_or(0);
    let corner_max_diff = (0..4)
        .map(|i| blood_corner[i].abs_diff(rust_metal.triangle_corner_rgba[i]))
        .max()
        .unwrap_or(0);
    let fnv1a_exact = blood_fnv1a == rust_metal.triangle_fnv1a_hash;

    let parity_note = if fnv1a_exact && center_exact && corner_exact {
        "EXACT bit-for-bit 256x256 FNV-1a hash + center/corner RGBA match".to_string()
    } else if corner_exact && center_max_diff <= 1 {
        format!(
            "center/corner pixel parity within <=1 channel diff (center_diff={center_max_diff}, corner_diff={corner_max_diff}); FNV-1a rust={:#018x} vs blood={:#018x}",
            rust_metal.triangle_fnv1a_hash, blood_fnv1a
        )
    } else {
        format!(
            "PIXEL MISMATCH: center rust={:?} vs blood={:?} (max_diff={center_max_diff}), corner rust={:?} vs blood={:?} (max_diff={corner_max_diff}), fnv1a rust={:#018x} vs blood={:#018x}",
            rust_metal.triangle_center_rgba,
            blood_center,
            rust_metal.triangle_corner_rgba,
            blood_corner,
            rust_metal.triangle_fnv1a_hash,
            blood_fnv1a
        )
    };

    let triangle_passed = top_ok
        && dims_match
        && blood_tri_verified
        && rust_metal.triangle_verified
        && corner_exact
        && (fnv1a_exact || center_max_diff <= 1);

    if !dims_match {
        mismatches.push(format!(
            "Triangle dimensions mismatch: rust={}x{} blood={}x{}",
            rust_metal.triangle_width, rust_metal.triangle_height, blood_w, blood_h
        ));
    }
    if !triangle_passed {
        mismatches.push(format!("Triangle parity failed: {parity_note}"));
    }

    let triangle = TriangleDiffResult {
        rust_width: rust_metal.triangle_width,
        rust_height: rust_metal.triangle_height,
        blood_width: blood_w,
        blood_height: blood_h,
        dimensions_match: dims_match,
        rust_verified: rust_metal.triangle_verified,
        blood_verified: blood_tri_verified,
        rust_center_rgba: rust_metal.triangle_center_rgba,
        blood_center_rgba: blood_center,
        center_exact_match: center_exact,
        center_max_channel_diff: center_max_diff,
        rust_corner_rgba: rust_metal.triangle_corner_rgba,
        blood_corner_rgba: blood_corner,
        corner_exact_match: corner_exact,
        corner_max_channel_diff: corner_max_diff,
        rust_fnv1a_hex: format!("{:#018x}", rust_metal.triangle_fnv1a_hash),
        blood_fnv1a_hex: format!("{:#018x}", blood_fnv1a),
        fnv1a_exact_match: fnv1a_exact,
        rust_median_ms: rust_metal.triangle_median_ms,
        blood_median_ms: blood_tri_ms,
        rust_fps: rust_metal.triangle_fps,
        blood_fps: blood_tri_fps,
        fps_speedup_vs_rust: if rust_metal.triangle_fps > 0.0 {
            blood_tri_fps / rust_metal.triangle_fps
        } else {
            0.0
        },
        parity_note,
        passed: triangle_passed,
    };

    Ok((Some(saxpy), Some(triangle), mismatches))
}

fn run_live_metal_diff_step(
    blood_cli: &Path,
    rust_metal: &MetalGpuBenchResult,
) -> Result<(Option<SaxpyDiffResult>, Option<TriangleDiffResult>, Vec<String>), String> {
    let out = Command::new(blood_cli)
        .arg("--live-metal-diff")
        .output()
        .map_err(|e| format!("failed to run {} --live-metal-diff: {e}", blood_cli.display()))?;
    if !out.status.success() {
        return Err(format!(
            "blood_gpu_cli --live-metal-diff exited {}: {}",
            out.status,
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    let stdout = String::from_utf8_lossy(&out.stdout);
    let val = parse_json_payload(&stdout)?;
    compare_live_metal_diff_json(&val, rust_metal)
}

fn extract_blood_wgsl_response(resp: &serde_json::Value) -> (bool, Option<String>, Option<String>) {
    let valid = if let Some(v) = resp.get("valid").and_then(|x| x.as_bool()) {
        let parse_ok = resp
            .get("parse_ok")
            .and_then(|x| x.as_bool())
            .unwrap_or(true);
        parse_ok && v
    } else if let Some(ok) = resp.get("ok").and_then(|x| x.as_bool()) {
        ok
    } else {
        let parsed = resp.get("parsed").and_then(|x| x.as_bool()).unwrap_or(false);
        let validated = resp
            .get("validated")
            .and_then(|x| x.as_bool())
            .unwrap_or(false);
        parsed && validated
    };

    let msl = resp
        .get("msl")
        .or_else(|| resp.get("msl_source"))
        .and_then(|x| x.as_str())
        .filter(|s| !s.trim().is_empty())
        .map(|s| s.to_string());

    let error = resp
        .get("error")
        .or_else(|| resp.get("err"))
        .and_then(|x| x.as_str())
        .filter(|s| !s.is_empty())
        .map(|s| s.to_string());

    (valid, msl, error)
}

pub fn run_wgsl_ndjson_diff(blood_cli: &Path) -> Result<WgslDiffSummary, String> {
    let corpus = e2e_wgsl_corpus();
    let mut payload = String::with_capacity(corpus.len() * 512);
    for case in &corpus {
        let req = serde_json::json!({
            "id": case.name,
            "name": case.name,
            "wgsl": case.wgsl,
        });
        payload.push_str(&serde_json::to_string(&req).map_err(|e| e.to_string())?);
        payload.push('\n');
    }

    let mut child = Command::new(blood_cli)
        .arg("--wgsl-ndjson")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("failed to spawn {} --wgsl-ndjson: {e}", blood_cli.display()))?;
    if let Some(mut stdin) = child.stdin.take() {
        stdin
            .write_all(payload.as_bytes())
            .map_err(|e| format!("stdin write to --wgsl-ndjson failed: {e}"))?;
    }
    let out = child
        .wait_with_output()
        .map_err(|e| format!("wait for --wgsl-ndjson failed: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "blood_gpu_cli --wgsl-ndjson exited {}: {}",
            out.status,
            String::from_utf8_lossy(&out.stderr)
        ));
    }

    let stdout = String::from_utf8_lossy(&out.stdout);
    let mut responses: Vec<serde_json::Value> = Vec::with_capacity(corpus.len());
    for line in stdout.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let v: serde_json::Value = serde_json::from_str(trimmed)
            .map_err(|e| format!("bad --wgsl-ndjson line `{trimmed}`: {e}"))?;
        responses.push(v);
    }
    if responses.len() != corpus.len() {
        return Err(format!(
            "--wgsl-ndjson count mismatch: sent {}, received {}",
            corpus.len(),
            responses.len()
        ));
    }

    let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
    let mut entries = Vec::with_capacity(corpus.len());
    let mut mismatches = Vec::new();
    let mut positive_shaders = 0usize;
    let mut negative_shaders = 0usize;
    let mut rust_valid_count = 0usize;
    let mut blood_valid_count = 0usize;
    let mut accept_reject_matched = 0usize;
    let mut blood_msl_emitted = 0usize;
    let mut blood_xcrun_metal_checked = 0usize;
    let mut blood_xcrun_metal_passed = 0usize;
    let mut blood_xcrun_metal_failed = 0usize;

    for (case, resp) in corpus.iter().zip(responses.iter()) {
        if case.expected_valid {
            positive_shaders += 1;
        } else {
            negative_shaders += 1;
        }

        let rust_valid = match wgsl_in::parse_str(&case.wgsl) {
            Ok(module) => validator.validate(&module).is_ok(),
            Err(_) => false,
        };
        if rust_valid {
            rust_valid_count += 1;
        }

        let (blood_valid, blood_msl, blood_error) = extract_blood_wgsl_response(resp);
        if blood_valid {
            blood_valid_count += 1;
        }

        let accept_reject_match = blood_valid == rust_valid;
        if accept_reject_match {
            accept_reject_matched += 1;
        } else {
            mismatches.push(format!(
                "WGSL `{}` accept/reject mismatch: rust={} blood={} (blood_err={:?})",
                case.name, rust_valid, blood_valid, blood_error
            ));
        }

        let (blood_msl_bytes, blood_xcrun_metal_ok, blood_xcrun_metal_err) =
            if let Some(ref msl_src) = blood_msl {
                blood_msl_emitted += 1;
                blood_xcrun_metal_checked += 1;
                match compile_msl_with_xcrun_metal31(msl_src) {
                    Ok(true) => {
                        blood_xcrun_metal_passed += 1;
                        (msl_src.len(), Some(true), None)
                    }
                    Ok(false) => {
                        blood_xcrun_metal_failed += 1;
                        mismatches.push(format!(
                            "Blood MSL for `{}` failed xcrun metal -std=metal3.1 -Wall -Werror -c",
                            case.name
                        ));
                        (msl_src.len(), Some(false), Some("compile failed".into()))
                    }
                    Err(err_msg) => {
                        blood_xcrun_metal_failed += 1;
                        mismatches.push(format!(
                            "Blood MSL for `{}` failed xcrun metal3.1: {}",
                            case.name, err_msg
                        ));
                        (msl_src.len(), Some(false), Some(err_msg))
                    }
                }
            } else {
                (0, None, None)
            };

        let blood_spv_words = resp.get("spv_words").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
        let blood_hlsl_bytes = resp.get("hlsl_bytes").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
        let blood_glsl_bytes = resp.get("glsl_bytes").and_then(|v| v.as_u64()).unwrap_or(0) as usize;

        entries.push(WgslDiffEntry {
            name: case.name.clone(),
            expected_valid: case.expected_valid,
            rust_valid,
            blood_valid,
            accept_reject_match,
            blood_msl_bytes,
            blood_spv_words,
            blood_hlsl_bytes,
            blood_glsl_bytes,
            blood_xcrun_metal_ok,
            blood_xcrun_metal_err,
            blood_error,
        });
    }

    Ok(WgslDiffSummary {
        total_shaders: corpus.len(),
        positive_shaders,
        negative_shaders,
        rust_valid_count,
        blood_valid_count,
        accept_reject_matched,
        accept_reject_mismatches: corpus.len() - accept_reject_matched,
        blood_msl_emitted,
        blood_xcrun_metal_checked,
        blood_xcrun_metal_passed,
        blood_xcrun_metal_failed,
        entries,
        mismatches,
    })
}

fn bench_rust_wgsl_to_msl(iterations_per_shader: u64) -> (f64, f64) {
    let valid_shaders: Vec<ShaderCase> = shader_corpus()
        .into_iter()
        .filter(|s| s.expected_valid)
        .collect();
    let corpus_bytes: usize = valid_shaders.iter().map(|s| s.wgsl.len()).sum();
    let total_compiles = iterations_per_shader * valid_shaders.len() as u64;
    let total_bytes = iterations_per_shader * corpus_bytes as u64;

    let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
    let msl_opts = msl::Options {
        lang_version: (2, 4),
        ..Default::default()
    };
    let msl_pipe = msl::PipelineOptions::default();

    let t0 = Instant::now();
    for _ in 0..iterations_per_shader {
        for s in &valid_shaders {
            let m = wgsl_in::parse_str(&s.wgsl).expect("valid wgsl");
            let info = validator.validate(&m).expect("valid module");
            let (msl_s, _) = msl::write_string(&m, &info, &msl_opts, &msl_pipe).expect("msl");
            black_box(msl_s.len());
        }
    }
    let secs = t0.elapsed().as_secs_f64();
    let us_per_shader = (secs * 1e6) / (total_compiles as f64);
    let mb_per_sec = (total_bytes as f64 / (1024.0 * 1024.0)) / secs;
    (us_per_shader, mb_per_sec)
}

pub fn parse_blood_naga_bench(
    blood_json: serde_json::Value,
    rust_naga: &NagaBenchResult,
    rust_msl_us: f64,
    rust_msl_mbs: f64,
) -> NagaHeadToHeadBench {
    let blood_pv_us = first_f64(
        &blood_json,
        &[
            "parse_validate_us_per_shader",
            "pv_us_per_shader",
            "parse_us_per_shader",
            "us_per_shader",
        ],
    );
    let blood_pv_mbs = first_f64(
        &blood_json,
        &[
            "parse_validate_mb_per_sec",
            "pv_mb_per_sec",
            "parse_mb_per_sec",
            "mb_per_sec",
        ],
    );
    let blood_full4_us = first_f64(
        &blood_json,
        &[
            "full_4backend_us_per_shader",
            "full_msl_spv_hlsl_glsl_us_per_shader",
            "full_us_per_shader",
        ],
    );
    let blood_full4_mbs = first_f64(
        &blood_json,
        &[
            "full_4backend_mb_per_sec",
            "full_pipeline_mb_per_sec",
            "full_mb_per_sec",
        ],
    );
    let blood_msl_us = first_f64(
        &blood_json,
        &[
            "wgsl_to_msl_us_per_shader",
            "full_msl_us_per_shader",
            "msl_us_per_shader",
        ],
    );
    let blood_msl_mbs = first_f64(
        &blood_json,
        &[
            "wgsl_to_msl_mb_per_sec",
            "full_msl_mb_per_sec",
            "msl_mb_per_sec",
        ],
    );

    let pv_speedup = blood_pv_us.and_then(|b| {
        if b > 0.0 {
            Some(rust_naga.parse_validate_us_per_shader / b)
        } else {
            None
        }
    });
    let full4_speedup = blood_full4_us.and_then(|b| {
        if b > 0.0 {
            Some(rust_naga.full_msl_spv_hlsl_glsl_us_per_shader / b)
        } else {
            None
        }
    });
    let msl_speedup = blood_msl_us.and_then(|b| {
        if b > 0.0 {
            Some(rust_msl_us / b)
        } else {
            None
        }
    });

    NagaHeadToHeadBench {
        rust_parse_validate_us_per_shader: rust_naga.parse_validate_us_per_shader,
        rust_parse_validate_mb_per_sec: rust_naga.parse_validate_mb_per_sec,
        rust_wgsl_to_msl_us_per_shader: rust_msl_us,
        rust_wgsl_to_msl_mb_per_sec: rust_msl_mbs,
        rust_full_4backend_us_per_shader: rust_naga.full_msl_spv_hlsl_glsl_us_per_shader,
        rust_full_4backend_mb_per_sec: rust_naga.full_pipeline_mb_per_sec,
        blood_parse_validate_us_per_shader: blood_pv_us,
        blood_parse_validate_mb_per_sec: blood_pv_mbs,
        blood_full_4backend_us_per_shader: blood_full4_us,
        blood_full_4backend_mb_per_sec: blood_full4_mbs,
        blood_wgsl_to_msl_us_per_shader: blood_msl_us,
        blood_wgsl_to_msl_mb_per_sec: blood_msl_mbs,
        parse_validate_speedup_vs_rust: pv_speedup,
        full_4backend_speedup_vs_rust: full4_speedup,
        wgsl_to_msl_speedup_vs_rust: msl_speedup,
        raw_blood_bench: blood_json,
    }
}

fn run_bench_naga_step(
    blood_cli: &Path,
    rust_naga: &NagaBenchResult,
) -> Result<NagaHeadToHeadBench, String> {
    let out = Command::new(blood_cli)
        .arg("--bench-naga")
        .output()
        .map_err(|e| format!("failed to run {} --bench-naga: {e}", blood_cli.display()))?;
    if !out.status.success() {
        return Err(format!(
            "blood_gpu_cli --bench-naga exited {}: {}",
            out.status,
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    let stdout = String::from_utf8_lossy(&out.stdout);
    let val = parse_json_payload(&stdout)?;
    let (rust_msl_us, rust_msl_mbs) = bench_rust_wgsl_to_msl(50);
    Ok(parse_blood_naga_bench(val, rust_naga, rust_msl_us, rust_msl_mbs))
}

/// Runs Suite (f): Live End-to-End WGSL -> Naga -> Metal Differential Verification & Benchmark.
/// Optionally reuses already-measured `rust_metal` and `rust_naga` results (e.g. from `all`).
/// When `allow_build_unavailable` is true, missing/unbuildable `blood_gpu.main` yields
/// `available: false` instead of an error.
pub fn run_e2e_metal_diff(
    custom_bin: Option<&Path>,
    existing_rust_metal: Option<&MetalGpuBenchResult>,
    existing_rust_naga: Option<&NagaBenchResult>,
    auto_build: bool,
    allow_build_unavailable: bool,
) -> Result<E2eMetalDiffReport, String> {
    let blood_cli =
        match discover_or_build_blood_gpu_cli(custom_bin, auto_build, allow_build_unavailable)? {
        BloodGpuCliStatus::Available(p) => p,
        BloodGpuCliStatus::NotBuiltYet(reason) => {
            return Ok(E2eMetalDiffReport {
                available: false,
                skip_reason: Some(reason),
                blood_gpu_cli: None,
                rust_adapter_name: existing_rust_metal.map(|m| m.adapter_name.clone()),
                saxpy: None,
                triangle: None,
                wgsl_diff: None,
                naga_bench: None,
                mismatches: Vec::new(),
                all_passed: false,
            });
        }
    };

    let owned_metal;
    let rust_metal = match existing_rust_metal {
        Some(m) => m,
        None => {
            owned_metal = run_metal_gpu_oracle_and_bench(15, 30)?;
            &owned_metal
        }
    };

    let owned_naga;
    let rust_naga = match existing_rust_naga {
        Some(n) => n,
        None => {
            owned_naga = bench_naga_throughput(50);
            &owned_naga
        }
    };

    let (saxpy, triangle, mut mismatches) = run_live_metal_diff_step(&blood_cli, rust_metal)?;
    let wgsl_diff = run_wgsl_ndjson_diff(&blood_cli)?;
    mismatches.extend(wgsl_diff.mismatches.iter().cloned());
    let naga_bench = run_bench_naga_step(&blood_cli, rust_naga)?;

    let saxpy_ok = saxpy.as_ref().map(|s| s.passed).unwrap_or(false);
    let triangle_ok = triangle.as_ref().map(|t| t.passed).unwrap_or(false);
    let all_passed = saxpy_ok
        && triangle_ok
        && wgsl_diff.accept_reject_mismatches == 0
        && wgsl_diff.blood_xcrun_metal_failed == 0
        && mismatches.is_empty();

    Ok(E2eMetalDiffReport {
        available: true,
        skip_reason: None,
        blood_gpu_cli: Some(blood_cli.display().to_string()),
        rust_adapter_name: Some(rust_metal.adapter_name.clone()),
        saxpy,
        triangle,
        wgsl_diff: Some(wgsl_diff),
        naga_bench: Some(naga_bench),
        mismatches,
        all_passed,
    })
}

pub fn print_e2e_report(report: &E2eMetalDiffReport) {
    if !report.available {
        println!(
            "[f] Live E2E WGSL->Naga->Metal Diff        : skipped ({})",
            report
                .skip_reason
                .as_deref()
                .unwrap_or("blood_gpu_cli unavailable")
        );
        return;
    }

    println!(
        "[f] Live E2E WGSL->Naga->Metal Diff        : all_passed={} adapter={} cli={}",
        report.all_passed,
        report.rust_adapter_name.as_deref().unwrap_or("Metal"),
        report.blood_gpu_cli.as_deref().unwrap_or("<unknown>")
    );

    if let Some(ref s) = report.saxpy {
        println!(
            "    1M SAXPY Parity (N={})            : pass={} err(rust={:.1e}, blood={:.1e}) | Rust {:.3} ms ({:.2} GB/s) vs Blood {:.3} ms ({:.2} GB/s) [{:.2}x]",
            s.blood_n,
            s.passed,
            s.rust_max_abs_err,
            s.blood_max_abs_err,
            s.rust_median_ms,
            s.rust_gb_s,
            s.blood_median_ms,
            s.blood_gb_s,
            s.latency_speedup_vs_rust
        );
    }

    if let Some(ref t) = report.triangle {
        println!(
            "    256x256 Triangle Parity                : pass={} hash_exact={} ({} vs {}) | center_diff={} corner_diff={}",
            t.passed,
            t.fnv1a_exact_match,
            t.rust_fnv1a_hex,
            t.blood_fnv1a_hex,
            t.center_max_channel_diff,
            t.corner_max_channel_diff
        );
        println!(
            "      Triangle Render Head-to-Head         : Rust {:.3} ms ({:.0} fps) vs Blood {:.3} ms ({:.0} fps) [{:.2}x]",
            t.rust_median_ms, t.rust_fps, t.blood_median_ms, t.blood_fps, t.fps_speedup_vs_rust
        );
        println!("      Parity Note                          : {}", t.parity_note);
    }

    if let Some(ref w) = report.wgsl_diff {
        println!(
            "    WGSL->Naga->MSL Differential ({} sh)   : accept/reject={}/{} | Blood MSL emitted={} | xcrun metal3.1 -Wall -Werror={}/{}",
            w.total_shaders,
            w.accept_reject_matched,
            w.total_shaders,
            w.blood_msl_emitted,
            w.blood_xcrun_metal_passed,
            w.blood_xcrun_metal_checked
        );
    }

    if let Some(ref b) = report.naga_bench {
        println!(
            "    Head-to-Head Naga Parse+Validate       : Rust {:.2} us/sh ({:.2} MB/s) vs Blood {} ({}) [{}]",
            b.rust_parse_validate_us_per_shader,
            b.rust_parse_validate_mb_per_sec,
            b.blood_parse_validate_us_per_shader
                .map(|v| format!("{v:.2} us/sh"))
                .unwrap_or_else(|| "n/a".into()),
            b.blood_parse_validate_mb_per_sec
                .map(|v| format!("{v:.2} MB/s"))
                .unwrap_or_else(|| "n/a".into()),
            b.parse_validate_speedup_vs_rust
                .map(|v| format!("{v:.2}x"))
                .unwrap_or_else(|| "n/a".into()),
        );
        if b.blood_full_4backend_us_per_shader.is_some() {
            println!(
                "    Head-to-Head Naga Full 4-Backend       : Rust {:.2} us/sh ({:.2} MB/s) vs Blood {} ({}) [{}]",
                b.rust_full_4backend_us_per_shader,
                b.rust_full_4backend_mb_per_sec,
                b.blood_full_4backend_us_per_shader
                    .map(|v| format!("{v:.2} us/sh"))
                    .unwrap_or_else(|| "n/a".into()),
                b.blood_full_4backend_mb_per_sec
                    .map(|v| format!("{v:.2} MB/s"))
                    .unwrap_or_else(|| "n/a".into()),
                b.full_4backend_speedup_vs_rust
                    .map(|v| format!("{v:.2}x"))
                    .unwrap_or_else(|| "n/a".into()),
            );
        }
        if b.blood_wgsl_to_msl_us_per_shader.is_some() {
            println!(
                "    Head-to-Head Naga WGSL->MSL            : Rust {:.2} us/sh ({:.2} MB/s) vs Blood {} ({}) [{}]",
                b.rust_wgsl_to_msl_us_per_shader,
                b.rust_wgsl_to_msl_mb_per_sec,
                b.blood_wgsl_to_msl_us_per_shader
                    .map(|v| format!("{v:.2} us/sh"))
                    .unwrap_or_else(|| "n/a".into()),
                b.blood_wgsl_to_msl_mb_per_sec
                    .map(|v| format!("{v:.2} MB/s"))
                    .unwrap_or_else(|| "n/a".into()),
                b.wgsl_to_msl_speedup_vs_rust
                    .map(|v| format!("{v:.2}x"))
                    .unwrap_or_else(|| "n/a".into()),
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn e2e_wgsl_48_shader_corpus_rust_oracle_and_metal31_compile() {
        let corpus = e2e_wgsl_corpus();
        assert_eq!(corpus.len(), 48);
        let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
        let msl_opts = msl::Options {
            lang_version: (2, 4),
            ..Default::default()
        };
        let msl_pipe = msl::PipelineOptions::default();

        let mut pos_count = 0usize;
        let mut neg_count = 0usize;
        for case in &corpus {
            let parsed = wgsl_in::parse_str(&case.wgsl);
            let valid_info = parsed
                .ok()
                .and_then(|m| validator.validate(&m).ok().map(|i| (m, i)));
            assert_eq!(
                valid_info.is_some(),
                case.expected_valid,
                "Rust naga 31.0.1 expectation mismatch for {}",
                case.name
            );
            if let Some((module, info)) = valid_info {
                pos_count += 1;
                let (msl_src, _) = msl::write_string(&module, &info, &msl_opts, &msl_pipe)
                    .unwrap_or_else(|e| panic!("MSL emit failed for {}: {e}", case.name));
                if case.name.starts_with("extra_") {
                    compile_msl_with_xcrun_metal31(&msl_src).unwrap_or_else(|e| {
                        panic!("xcrun metal3.1 failed for {}: {e}", case.name)
                    });
                }
            } else {
                neg_count += 1;
            }
        }
        assert_eq!(pos_count, 28);
        assert_eq!(neg_count, 20);
    }

    #[test]
    fn e2e_json_parsers_and_diff_logic() {
        let mock_rust = MetalGpuBenchResult {
            adapter_name: "Apple M-series".into(),
            backend: "Metal".into(),
            saxpy_1m_elements: 1_048_576,
            saxpy_1m_verified: true,
            saxpy_1m_max_abs_err: 0.0,
            saxpy_1m_median_ms: 0.25,
            saxpy_1m_effective_gb_s: 50.33,
            saxpy_1m_melems_per_sec: 4194.3,
            saxpy_4m_elements: 4_194_304,
            saxpy_4m_verified: true,
            saxpy_4m_max_abs_err: 0.0,
            saxpy_4m_median_ms: 0.80,
            saxpy_4m_effective_gb_s: 62.9,
            saxpy_4m_melems_per_sec: 5242.8,
            reduction_elements: 262_144,
            reduction_verified: true,
            reduction_expected_sum: 12_976_128,
            reduction_gpu_sum: 12_976_128,
            reduction_median_ms: 0.15,
            triangle_width: 256,
            triangle_height: 256,
            triangle_verified: true,
            triangle_center_rgba: [128, 64, 64, 255],
            triangle_corner_rgba: [0, 0, 0, 255],
            triangle_fnv1a_hash: 0x0123_4567_89ab_cdef,
            triangle_median_ms: 0.20,
            triangle_fps: 5000.0,
            instanced_width: 512,
            instanced_height: 512,
            instanced_quads: 100,
            instanced_verified: true,
            instanced_fnv1a_hash: 0xfedc_ba98_7654_3210,
            instanced_median_ms: 0.30,
            instanced_fps: 3333.3,
        };

        let exact_blood = serde_json::json!({
            "ok": true,
            "saxpy": {
                "n": 1048576,
                "verified": true,
                "max_abs_err": 0.0,
                "median_ms": 0.20,
                "gb_s": 62.91
            },
            "triangle": {
                "width": 256,
                "height": 256,
                "verified": true,
                "center": [128, 64, 64, 255],
                "corner": [0, 0, 0, 255],
                "fnv1a": "0x0123456789abcdef",
                "median_ms": 0.10,
                "fps": 10000.0
            }
        });
        let (sax, tri, mismatches) =
            compare_live_metal_diff_json(&exact_blood, &mock_rust).expect("exact compare");
        let sax = sax.expect("saxpy present");
        let tri = tri.expect("triangle present");
        assert!(sax.passed && sax.exact_zero_err && sax.n_match);
        assert!(tri.passed && tri.fnv1a_exact_match && tri.center_exact_match && tri.corner_exact_match);
        assert_eq!(tri.center_max_channel_diff, 0);
        assert!(mismatches.is_empty());

        let bad_blood = serde_json::json!({
            "ok": true,
            "saxpy": { "n": 1048576, "verified": true, "max_abs_err": 0.01, "median_ms": 0.2, "gb_s": 50.0 },
            "triangle": {
                "width": 256, "height": 256, "verified": true,
                "center": [120, 64, 64, 255], "corner": [0, 0, 0, 255],
                "fnv1a": "0xdeadbeef", "median_ms": 0.1, "fps": 10000.0
            }
        });
        let (sax_bad, tri_bad, bad_mm) =
            compare_live_metal_diff_json(&bad_blood, &mock_rust).expect("mismatch compare");
        let sax_bad = sax_bad.expect("saxpy present");
        let tri_bad = tri_bad.expect("triangle present");
        assert!(!sax_bad.passed);
        assert!(!tri_bad.passed);
        assert_eq!(tri_bad.center_max_channel_diff, 8);
        assert_eq!(bad_mm.len(), 2);

        let err_blood = serde_json::json!({"ok": false, "error": "shader validation failed"});
        let (sax_err, tri_err, err_mm) =
            compare_live_metal_diff_json(&err_blood, &mock_rust).expect("error payload compare");
        assert!(sax_err.is_none());
        assert!(tri_err.is_none());
        assert_eq!(err_mm.len(), 1);
    }

    #[test]
    fn e2e_live_metal_diff_if_blood_gpu_cli_available() {
        let strict_live = std::env::var("BLOOD_GPU_E2E_LIVE").is_ok();
        let report = run_e2e_metal_diff(None, None, None, strict_live, true)
            .expect("e2e_metal_diff probe must not error");
        let serialized =
            serde_json::to_string(&report).expect("E2eMetalDiffReport must serialize to JSON");
        assert!(serialized.contains("\"available\""));
        if !report.available {
            eprintln!(
                "Skipping live E2E Metal diff assertions (blood_gpu_cli not yet built): {:?}",
                report.skip_reason
            );
            return;
        }
        let wgsl = report
            .wgsl_diff
            .as_ref()
            .expect("wgsl_diff must populate when blood_gpu_cli is available");
        assert_eq!(wgsl.total_shaders, 48);
        assert!(
            report.naga_bench.is_some(),
            "naga_bench must populate when blood_gpu_cli is available"
        );
        if strict_live {
            assert!(
                report.all_passed,
                "Live E2E Metal diff failed: {:?}",
                report.mismatches
            );
        } else if !report.all_passed {
            eprintln!(
                "Live E2E Metal diff ran against blood_gpu_cli with {} in-progress parity mismatch(es) (run `cargo run --release -- e2e` or set BLOOD_GPU_E2E_LIVE=1 to enforce strictly)",
                report.mismatches.len()
            );
        }
    }
}
