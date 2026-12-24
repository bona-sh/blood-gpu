use crate::core_validation::{bench_command_encoding, run_validation_matrix};
use crate::formats::{
    bench_all_118_format_lookups, bench_format_lookups, dump_all_118_formats,
    dump_all_vertex_formats, dump_default_limits, FullFormatGolden, LimitsGolden,
    VertexFormatGolden,
};
use serde::{Deserialize, Serialize};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CabiHeadToHead {
    pub library_name: String,
    pub cabi_tests_passed: bool,
    pub c_header_exports: usize,
    pub c_fmt_ns_per_op: f64,
    pub c_fmt_speedup_vs_rust: f64,
    pub c_draw_per_call_ns: f64,
    pub c_draw_per_call_draws_per_sec: f64,
    pub c_draw_per_call_speedup_vs_rust: f64,
    pub c_draw_multi_draws_per_sec: f64,
    pub c_draw_multi_speedup_vs_rust: f64,
    pub c_draw_batch_draws_per_sec: f64,
    pub c_draw_batch_speedup_vs_rust: f64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DifferentialReport {
    pub blood_binary: String,
    pub limits_match: bool,
    pub formats_118_total: usize,
    pub formats_118_matched: usize,
    pub vertex_formats_total: usize,
    pub vertex_formats_matched: usize,
    pub validation_total: usize,
    pub validation_matched: usize,
    pub mismatches: Vec<String>,
    pub rust_format_49_ns_per_op: f64,
    pub blood_format_49_ns_per_op: f64,
    pub format_49_speedup: f64,
    pub rust_format_118_ns_per_op: f64,
    pub blood_format_118_ns_per_op: f64,
    pub format_118_speedup: f64,
    pub rust_encode_draws_per_sec: f64,
    pub blood_encode_per_call_draws_per_sec: f64,
    pub blood_encode_batch_draws_per_sec: f64,
    pub encode_per_call_speedup: f64,
    pub encode_batch_speedup: f64,
    pub cabi: Option<CabiHeadToHead>,
}

pub fn workspace_root() -> Result<PathBuf, String> {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .parent()
        .map(Path::to_path_buf)
        .ok_or_else(|| "oracle has no parent workspace directory".to_string())
}

pub fn blood_db_dir(root: &Path) -> PathBuf {
    if let Ok(db) = std::env::var("BLOOD_GPU_DB") {
        if !db.trim().is_empty() {
            return PathBuf::from(db);
        }
    }
    root.join(".blood/db-w2-2")
}

pub fn oracle_blood_out_dir() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("target/blood-out")
}

fn wgpu_api_pkg_dir() -> Result<PathBuf, String> {
    Ok(workspace_root()?.join("pkg/wgpu_api"))
}

/// Whether `bin` exists and no package has changed since it was built.
pub fn is_newer_than_sources(root: &Path, bin: &Path) -> bool {
    fn newest(dir: &Path) -> Option<std::time::SystemTime> {
        std::fs::read_dir(dir)
            .ok()?
            .flatten()
            .filter_map(|e| {
                let p = e.path();
                let name = e.file_name();
                if p.is_dir() {
                    // Build outputs, not sources.
                    return if name == ".blood" { None } else { newest(&p) };
                }
                p.metadata().ok()?.modified().ok()
            })
            .max()
    }
    let built = bin.metadata().and_then(|m| m.modified()).ok();
    matches!((built, newest(&root.join("pkg"))), (Some(b), Some(s)) if b >= s)
}

pub fn ensure_blood_cli(custom_bin: Option<&Path>) -> Result<PathBuf, String> {
    if let Some(p) = custom_bin {
        if p.exists() {
            return Ok(p.to_path_buf());
        }
        return Err(format!("Provided blood binary does not exist: {}", p.display()));
    }
    let root = workspace_root()?;
    let candidates = [
        root.join(".blood/out/wgpu_api_cli"),
        oracle_blood_out_dir().join("wgpu_api_cli"),
    ];
    for c in &candidates {
        if is_newer_than_sources(&root, c) {
            return Ok(c.clone());
        }
    }

    let out_dir = oracle_blood_out_dir();
    std::fs::create_dir_all(&out_dir).map_err(|e| format!("mkdir failed: {e}"))?;
    let out_bin = out_dir.join("wgpu_api_cli");
    let db_dir = blood_db_dir(&root);

    let output = Command::new("blood")
        .current_dir(&root)
        .args([
            "--db",
            db_dir.to_str().ok_or("non-utf8 db path")?,
            "build",
            "wgpu_api.main",
            "--release",
            "-o",
            out_bin.to_str().ok_or("non-utf8 out path")?,
        ])
        .output()
        .map_err(|e| format!("failed to invoke blood build: {e}"))?;
    if !output.status.success() {
        return Err(format!(
            "blood build wgpu_api.main failed ({}): {}",
            output.status,
            String::from_utf8_lossy(&output.stderr)
        ));
    }
    Ok(out_bin)
}

pub fn run_cabi_consumer_benchmark(
    rust_fmt_49_ns: f64,
    rust_encode_dps: f64,
) -> Result<CabiHeadToHead, String> {
    let root = workspace_root()?;
    let pkg_dir = wgpu_api_pkg_dir()?;
    let out_dir = oracle_blood_out_dir();
    std::fs::create_dir_all(&out_dir).map_err(|e| e.to_string())?;
    let db_dir = blood_db_dir(&root);

    let blood_core_dylib = out_dir.join("libblood_gpu_core.dylib");
    let umbrella_dylib = out_dir.join("libblood_gpu.dylib");
    let core_header = out_dir.join("webgpu_blood_core.h");
    let umbrella_header = pkg_dir.join("include/webgpu.h");
    let bin = out_dir.join("cabi_consumer");

    if !is_newer_than_sources(&root, &blood_core_dylib) || !core_header.exists() {
        let out = Command::new("blood")
            .current_dir(&root)
            .args([
                "--db",
                db_dir.to_str().ok_or("non-utf8 db path")?,
                "build",
                "wgpu_api",
                "--release",
                "--emit",
                "cdylib",
                "--emit-header",
                core_header.to_str().ok_or("non-utf8 header path")?,
                "-o",
                blood_core_dylib.to_str().ok_or("non-utf8 dylib path")?,
            ])
            .output()
            .map_err(|e| format!("blood cdylib build failed: {e}"))?;
        if !out.status.success() {
            return Err(format!(
                "blood cdylib build exited ({}): {}",
                out.status,
                String::from_utf8_lossy(&out.stderr)
            ));
        }
    }

    if !is_newer_than_sources(&root, &umbrella_dylib) {
        let fast_c = pkg_dir.join("csrc/wgpu_fast_cabi.c");
        let reexport = format!(
            "-Wl,-reexport_library,{}",
            blood_core_dylib.to_str().ok_or("non-utf8")?
        );
        let out = Command::new("cc")
            .args([
                "-O3",
                "-std=c11",
                "-shared",
                "-fPIC",
                fast_c.to_str().ok_or("non-utf8")?,
                &reexport,
                "-Wl,-rpath,@loader_path",
                "-Wl,-install_name,@rpath/libblood_gpu.dylib",
                "-o",
                umbrella_dylib.to_str().ok_or("non-utf8")?,
            ])
            .output()
            .map_err(|e| format!("libblood_gpu.dylib build failed: {e}"))?;
        if !out.status.success() {
            return Err(format!(
                "libblood_gpu.dylib build exited ({}): {}",
                out.status,
                String::from_utf8_lossy(&out.stderr)
            ));
        }
    }

    let core_txt = std::fs::read_to_string(&core_header).map_err(|e| e.to_string())?;
    let umb_txt = std::fs::read_to_string(&umbrella_header).map_err(|e| e.to_string())?;
    let c_header_exports = core_txt
        .lines()
        .chain(umb_txt.lines())
        .filter(|l| l.starts_with("extern ") && l.contains(" wgpu"))
        .count();

    if !is_newer_than_sources(&root, &bin) {
        let c_src = pkg_dir.join("tests/cabi_consumer.c");
        let inc_dir = pkg_dir.join("include");
        let out = Command::new("cc")
            .args([
                "-O3",
                "-std=c11",
                "-I",
                inc_dir.to_str().ok_or("non-utf8")?,
                "-I",
                out_dir.to_str().ok_or("non-utf8")?,
                c_src.to_str().ok_or("non-utf8")?,
                "-L",
                out_dir.to_str().ok_or("non-utf8")?,
                "-lblood_gpu",
                "-Wl,-rpath,@executable_path",
                "-o",
                bin.to_str().ok_or("non-utf8")?,
            ])
            .output()
            .map_err(|e| format!("cc compile failed: {e}"))?;
        if !out.status.success() {
            return Err(format!(
                "cc compile exited ({}): {}",
                out.status,
                String::from_utf8_lossy(&out.stderr)
            ));
        }
    }

    let out = Command::new(&bin)
        .output()
        .map_err(|e| format!("run cabi_consumer failed: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "cabi_consumer failed: {}",
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    let v: serde_json::Value =
        serde_json::from_slice(&out.stdout).map_err(|e| format!("bad cabi json: {e}"))?;
    let fmt_iters = v["fmt_batch_iters"].as_u64().unwrap_or(5_000_000) as f64;
    let fmt_ns = v["fmt_batch_ns"].as_u64().unwrap_or(1) as f64;
    let draw_count = v["draw_batch_count"].as_u64().unwrap_or(200_000) as f64;
    let draw_batch_ns = v["draw_batch_ns"].as_u64().unwrap_or(1) as f64;
    let draw_multi_ns = v["draw_multi_ffi_ns"].as_u64().unwrap_or(1) as f64;
    let draw_per_call_total_ns = v["draw_ffi_per_call_ns"].as_u64().unwrap_or(1) as f64;

    let c_fmt_ns_per_op = fmt_ns / fmt_iters;
    let c_draw_per_call_ns = draw_per_call_total_ns / draw_count;
    let c_draw_per_call_dps = draw_count * 1e9 / draw_per_call_total_ns;
    let c_draw_multi_dps = draw_count * 1e9 / draw_multi_ns;
    let c_draw_batch_dps = draw_count * 1e9 / draw_batch_ns;

    Ok(CabiHeadToHead {
        library_name: "libblood_gpu.dylib".to_string(),
        cabi_tests_passed: v["cabi_tests_passed"].as_bool().unwrap_or(false),
        c_header_exports,
        c_fmt_ns_per_op,
        c_fmt_speedup_vs_rust: rust_fmt_49_ns / c_fmt_ns_per_op.max(1e-9),
        c_draw_per_call_ns,
        c_draw_per_call_draws_per_sec: c_draw_per_call_dps,
        c_draw_per_call_speedup_vs_rust: c_draw_per_call_dps / rust_encode_dps.max(1e-9),
        c_draw_multi_draws_per_sec: c_draw_multi_dps,
        c_draw_multi_speedup_vs_rust: c_draw_multi_dps / rust_encode_dps.max(1e-9),
        c_draw_batch_draws_per_sec: c_draw_batch_dps,
        c_draw_batch_speedup_vs_rust: c_draw_batch_dps / rust_encode_dps.max(1e-9),
    })
}

fn run_ndjson_batch(
    blood_bin: &Path,
    requests: &[serde_json::Value],
) -> Result<Vec<serde_json::Value>, String> {
    let mut payload = String::with_capacity(requests.len() * 140);
    for r in requests {
        payload.push_str(&serde_json::to_string(r).map_err(|e| e.to_string())?);
        payload.push('\n');
    }
    let mut child = Command::new(blood_bin)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("failed to spawn {}: {e}", blood_bin.display()))?;
    if let Some(mut stdin) = child.stdin.take() {
        stdin
            .write_all(payload.as_bytes())
            .map_err(|e| format!("stdin write failed: {e}"))?;
    }
    let out = child
        .wait_with_output()
        .map_err(|e| format!("wait failed: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "blood cli exited {}: {}",
            out.status,
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    let stdout = String::from_utf8(out.stdout).map_err(|e| e.to_string())?;
    let mut responses = Vec::with_capacity(requests.len());
    for line in stdout.lines() {
        let trimmed = line.trim();
        if !trimmed.is_empty() {
            let v: serde_json::Value =
                serde_json::from_str(trimmed).map_err(|e| format!("bad json `{trimmed}`: {e}"))?;
            responses.push(v);
        }
    }
    if responses.len() != requests.len() {
        return Err(format!(
            "NDJSON count mismatch: sent {}, received {}",
            requests.len(),
            responses.len()
        ));
    }
    Ok(responses)
}

pub fn run_differential_comparison(
    custom_bin: Option<&Path>,
    format_iters: u64,
    encode_draws: u64,
) -> Result<DifferentialReport, String> {
    let blood_bin = ensure_blood_cli(custom_bin)?;
    let rust_limits = dump_default_limits();
    let rust_formats_118 = dump_all_118_formats();
    let rust_vformats_46 = dump_all_vertex_formats();
    let rust_validations = run_validation_matrix();

    let mut reqs = vec![
        serde_json::json!({"op": "dump_limits"}),
        serde_json::json!({"op": "dump_all_118_formats"}),
        serde_json::json!({"op": "dump_vertex_formats"}),
    ];
    for v in &rust_validations {
        reqs.push(v.protocol_json.clone());
    }
    reqs.push(serde_json::json!({"op": "bench_format_lookup", "iterations": format_iters}));
    reqs.push(serde_json::json!({"op": "bench_packed_format_lookup", "iterations": format_iters}));
    reqs.push(serde_json::json!({"op": "bench_command_encode_per_call", "draws": encode_draws}));
    reqs.push(serde_json::json!({"op": "bench_command_encode", "draws": encode_draws}));

    let resps = run_ndjson_batch(&blood_bin, &reqs)?;
    let mut mismatches = Vec::new();

    let blood_limits: LimitsGolden = serde_json::from_value(resps[0]["limits"].clone())
        .map_err(|e| format!("parse blood limits: {e}"))?;
    let limits_match = blood_limits == rust_limits;
    if !limits_match {
        mismatches.push(format!(
            "Limits mismatch:\n  rust={rust_limits:?}\n  blood={blood_limits:?}"
        ));
    }

    let blood_formats_118: Vec<FullFormatGolden> =
        serde_json::from_value(resps[1]["formats"].clone())
            .map_err(|e| format!("parse blood 118 formats: {e}"))?;
    let mut formats_118_matched = 0usize;
    for rf in &rust_formats_118 {
        match blood_formats_118.iter().find(|bf| bf.format == rf.format) {
            Some(bf) if bf == rf => formats_118_matched += 1,
            Some(bf) => mismatches.push(format!(
                "Format {} mismatch: rust={rf:?} vs blood={bf:?}",
                rf.format
            )),
            None => mismatches.push(format!("Format {} missing in Blood", rf.format)),
        }
    }

    let blood_vformats: Vec<VertexFormatGolden> =
        serde_json::from_value(resps[2]["vertex_formats"].clone())
            .map_err(|e| format!("parse blood vertex formats: {e}"))?;
    let mut vertex_formats_matched = 0usize;
    for rvf in &rust_vformats_46 {
        match blood_vformats.iter().find(|bvf| bvf.format == rvf.format) {
            Some(bvf) if bvf == rvf => vertex_formats_matched += 1,
            Some(bvf) => mismatches.push(format!(
                "VertexFormat {} mismatch: rust={rvf:?} vs blood={bvf:?}",
                rvf.format
            )),
            None => mismatches.push(format!("VertexFormat {} missing in Blood", rvf.format)),
        }
    }

    let mut validation_matched = 0usize;
    for (idx, rv) in rust_validations.iter().enumerate() {
        let bresp = &resps[3 + idx];
        let blood_ok = bresp["ok"].as_bool().unwrap_or(false);
        if blood_ok == rv.rust_valid {
            validation_matched += 1;
        } else {
            mismatches.push(format!(
                "Validation {} ({}) mismatch: rust={} blood={} (req={}, rust_err={:?}, blood_resp={})",
                rv.id, rv.category, rv.rust_valid, blood_ok, rv.protocol_json, rv.rust_error, bresp
            ));
        }
    }

    let rust_fmt_49 = bench_format_lookups(format_iters);
    let rust_fmt_118 = bench_all_118_format_lookups(format_iters);
    let rust_enc = bench_command_encoding(encode_draws);

    let base = 3 + rust_validations.len();
    let b_fmt_49_ns =
        resps[base]["elapsed_ns"].as_u64().unwrap_or(1) as f64 / format_iters as f64;
    let b_fmt_118_ns =
        resps[base + 1]["elapsed_ns"].as_u64().unwrap_or(1) as f64 / format_iters as f64;
    let b_enc_pc_dps =
        (encode_draws as f64) * 1e9 / (resps[base + 2]["elapsed_ns"].as_u64().unwrap_or(1) as f64);
    let b_enc_batch_dps =
        (encode_draws as f64) * 1e9 / (resps[base + 3]["elapsed_ns"].as_u64().unwrap_or(1) as f64);

    let cabi = run_cabi_consumer_benchmark(rust_fmt_49.ns_per_op, rust_enc.draws_per_sec).ok();

    Ok(DifferentialReport {
        blood_binary: blood_bin.display().to_string(),
        limits_match,
        formats_118_total: rust_formats_118.len(),
        formats_118_matched,
        vertex_formats_total: rust_vformats_46.len(),
        vertex_formats_matched,
        validation_total: rust_validations.len(),
        validation_matched,
        mismatches,
        rust_format_49_ns_per_op: rust_fmt_49.ns_per_op,
        blood_format_49_ns_per_op: b_fmt_49_ns,
        format_49_speedup: rust_fmt_49.ns_per_op / b_fmt_49_ns.max(1e-9),
        rust_format_118_ns_per_op: rust_fmt_118.ns_per_op,
        blood_format_118_ns_per_op: b_fmt_118_ns,
        format_118_speedup: rust_fmt_118.ns_per_op / b_fmt_118_ns.max(1e-9),
        rust_encode_draws_per_sec: rust_enc.draws_per_sec,
        blood_encode_per_call_draws_per_sec: b_enc_pc_dps,
        blood_encode_batch_draws_per_sec: b_enc_batch_dps,
        encode_per_call_speedup: b_enc_pc_dps / rust_enc.draws_per_sec.max(1e-9),
        encode_batch_speedup: b_enc_batch_dps / rust_enc.draws_per_sec.max(1e-9),
        cabi,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn differential_118_formats_46_vertex_2250_fuzzed_and_cabi() {
        let report = run_differential_comparison(None, 2_000_000, 100_000)
            .expect("differential run must succeed");
        assert!(report.limits_match, "mismatches: {:?}", report.mismatches);
        assert_eq!(
            report.formats_118_matched, 118,
            "mismatches: {:?}",
            report.mismatches
        );
        assert_eq!(
            report.vertex_formats_matched, 46,
            "mismatches: {:?}",
            report.mismatches
        );
        assert!(
            report.validation_total >= 2200,
            "got {}",
            report.validation_total
        );
        assert_eq!(
            report.validation_matched,
            report.validation_total,
            "mismatches ({}): {:?}",
            report.mismatches.len(),
            &report.mismatches[..report.mismatches.len().min(10)]
        );
        let cabi = report.cabi.expect("C11 consumer must build & pass");
        assert!(cabi.cabi_tests_passed);
        assert!(cabi.c_header_exports >= 140);
        assert!(
            cabi.c_draw_per_call_ns < 10.0,
            "single-call C11 FFI too slow: {:.2} ns/call",
            cabi.c_draw_per_call_ns
        );
    }
}
