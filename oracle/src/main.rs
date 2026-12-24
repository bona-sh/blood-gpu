use blood_gpu_oracle::backends::run_compile_backends_ndjson;
use blood_gpu_oracle::core_validation::{
    bench_command_encoding, run_validation_matrix, EncodeBenchResult,
};
use blood_gpu_oracle::differential::{run_differential_comparison, DifferentialReport};
use blood_gpu_oracle::e2e_metal_diff::{
    print_e2e_report, run_e2e_metal_diff, E2eMetalDiffReport,
};
use blood_gpu_oracle::formats::{
    bench_all_118_format_lookups, bench_format_lookups, dump_all_118_formats,
    dump_all_vertex_formats, dump_default_limits, FormatBenchResult,
};
use blood_gpu_oracle::metal_gpu::{run_metal_gpu_oracle_and_bench, MetalGpuBenchResult};
use blood_gpu_oracle::naga_suite::{
    bench_naga_throughput, compile_matrix, NagaBenchResult, ShaderMatrixEntry,
};
use serde::Serialize;
use std::path::PathBuf;

#[derive(Serialize)]
struct FullBenchReport {
    oracle: &'static str,
    rust_wgpu_version: &'static str,
    format_lookup_49: FormatBenchResult,
    format_lookup_118: FormatBenchResult,
    naga_matrix: Vec<ShaderMatrixEntry>,
    naga_bench: NagaBenchResult,
    validation_total: usize,
    command_encode: EncodeBenchResult,
    metal_gpu: MetalGpuBenchResult,
    differential: DifferentialReport,
    #[serde(skip_serializing_if = "Option::is_none")]
    e2e_metal_diff: Option<E2eMetalDiffReport>,
}

fn main() {
    let raw_args: Vec<String> = std::env::args().skip(1).collect();
    let json_only = raw_args.iter().any(|a| a == "--json");
    let positional: Vec<&str> = raw_args
        .iter()
        .filter(|a| a.as_str() != "--json")
        .map(String::as_str)
        .collect();
    let cmd = positional.first().copied().unwrap_or("all");

    match cmd {
        "compile-backends" => {
            if let Err(e) = run_compile_backends_ndjson() {
                eprintln!("compile-backends failed: {e}");
                std::process::exit(1);
            }
        }
        "dump-golden" => {
            let out = serde_json::json!({
                "oracle": "blood-gpu-oracle",
                "wgpu_version": "31.0.1",
                "limits": dump_default_limits(),
                "formats_118": dump_all_118_formats(),
                "vertex_formats_46": dump_all_vertex_formats(),
            });
            println!("{}", serde_json::to_string_pretty(&out).unwrap());
        }
        "diff" => {
            let blood_bin = positional.get(1).map(PathBuf::from);
            match run_differential_comparison(blood_bin.as_deref(), 5_000_000, 200_000) {
                Ok(report) => {
                    if json_only {
                        println!("{}", serde_json::to_string_pretty(&report).unwrap());
                    } else {
                        print_diff(&report);
                    }
                    if !report.mismatches.is_empty() {
                        eprintln!("MISMATCHES:\n{}", report.mismatches.join("\n"));
                        std::process::exit(1);
                    }
                }
                Err(e) => {
                    eprintln!("Differential run failed: {e}");
                    std::process::exit(1);
                }
            }
        }
        "e2e" => {
            let blood_gpu_bin = positional.get(1).map(PathBuf::from);
            match run_e2e_metal_diff(blood_gpu_bin.as_deref(), None, true, false) {
                Ok(report) => {
                    if json_only {
                        println!("{}", serde_json::to_string_pretty(&report).unwrap());
                    } else {
                        println!("=================================================================================");
                        println!("  blood-gpu-oracle Suite (f): Live E2E WGSL -> Naga -> Metal Differential");
                        println!("=================================================================================");
                        print_e2e_report(&report);
                    }
                    if !report.available {
                        eprintln!(
                            "blood_gpu_cli not available: {}",
                            report
                                .skip_reason
                                .as_deref()
                                .unwrap_or("blood_gpu.main not built")
                        );
                        std::process::exit(1);
                    }
                    if !report.all_passed {
                        eprintln!("E2E MISMATCHES:\n{}", report.mismatches.join("\n"));
                        std::process::exit(1);
                    }
                }
                Err(e) => {
                    eprintln!("E2E Metal diff failed: {e}");
                    std::process::exit(1);
                }
            }
        }
        "bench" | "all" => {
            let format_lookup_49 = bench_format_lookups(5_000_000);
            let format_lookup_118 = bench_all_118_format_lookups(5_000_000);
            let naga_matrix = compile_matrix(true);
            let naga_bench = bench_naga_throughput(100);
            let validations = run_validation_matrix();
            let validation_total = validations.len();
            let command_encode = bench_command_encoding(200_000);
            let metal_gpu =
                run_metal_gpu_oracle_and_bench(15, 30).expect("Live Metal GPU benchmark failed");
            let differential = run_differential_comparison(None, 5_000_000, 200_000)
                .expect("Differential verification failed");
            let e2e_metal_diff = if cmd == "all" {
                match run_e2e_metal_diff(None, Some(&metal_gpu), true, false) {
                    Ok(rep) => Some(rep),
                    Err(e) => {
                        eprintln!("Suite (f) E2E Metal diff failed: {e}");
                        std::process::exit(1);
                    }
                }
            } else {
                None
            };

            let e2e_failed = e2e_metal_diff
                .as_ref()
                .map(|r| !r.all_passed)
                .unwrap_or(false);

            let report = FullBenchReport {
                oracle: "blood-gpu-oracle",
                rust_wgpu_version: "31.0.1",
                format_lookup_49,
                format_lookup_118,
                naga_matrix,
                naga_bench,
                validation_total,
                command_encode,
                metal_gpu,
                differential,
                e2e_metal_diff,
            };

            if json_only {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&serde_json::json!({
                        "oracle": report.oracle,
                        "rust_wgpu_version": report.rust_wgpu_version,
                        "format_lookup_49": report.format_lookup_49,
                        "format_lookup_118": report.format_lookup_118,
                        "naga_bench": report.naga_bench,
                        "validation_total": report.validation_total,
                        "command_encode": report.command_encode,
                        "metal_gpu": report.metal_gpu,
                        "differential": report.differential,
                        "e2e_metal_diff": report.e2e_metal_diff,
                    }))
                    .unwrap()
                );
            } else {
                println!("=================================================================================");
                println!("  blood-gpu-oracle — Rust wgpu 31.0.1 + naga 31.0.1 Differential & Benchmark Suite");
                println!("=================================================================================");
                println!(
                    "[a] wgpu-types Format Lookup (49 core, 5M) : {:.3} ns/op ({:.1}M ops/s)",
                    report.format_lookup_49.ns_per_op,
                    report.format_lookup_49.ops_per_sec / 1e6
                );
                println!(
                    "    wgpu-types Format Lookup (118 all, 5M) : {:.3} ns/op ({:.1}M ops/s)",
                    report.format_lookup_118.ns_per_op,
                    report.format_lookup_118.ops_per_sec / 1e6
                );
                let valid_naga = report
                    .naga_matrix
                    .iter()
                    .filter(|e| e.expected_valid)
                    .count();
                let metal_ok = report
                    .naga_matrix
                    .iter()
                    .filter(|e| e.xcrun_metal_ok == Some(true))
                    .count();
                let neg_ok = report
                    .naga_matrix
                    .iter()
                    .filter(|e| !e.expected_valid && !e.parsed_and_validated)
                    .count();
                println!(
                    "[b] naga 31.0.1 Matrix ({} shaders)       : {}/{} valid -> MSL+SPV+HLSL+GLSL+WGSL; xcrun metal {}/{}; neg rejected {}/{}; glsl-in {}/3",
                    report.naga_matrix.len(),
                    valid_naga,
                    valid_naga,
                    metal_ok,
                    valid_naga,
                    neg_ok,
                    report.naga_matrix.len() - valid_naga,
                    report.naga_bench.glsl_in_passed
                );
                println!(
                    "    naga Parse+Validate throughput         : {:.2} us/shader ({:.2} MB/s)",
                    report.naga_bench.parse_validate_us_per_shader,
                    report.naga_bench.parse_validate_mb_per_sec
                );
                println!(
                    "    naga Full 4-backend throughput         : {:.2} us/shader ({:.2} MB/s)",
                    report.naga_bench.full_msl_spv_hlsl_glsl_us_per_shader,
                    report.naga_bench.full_pipeline_mb_per_sec
                );
                println!(
                    "[c] wgpu-core Validation + Fuzz Matrix     : {} vectors across 11 subsystems (buffers, textures, samplers, BGL, BG, PL, RP, copy, clear, compute, render, error scopes)",
                    report.validation_total
                );
                println!(
                    "    wgpu-core Command Encode (200k draws)  : {:.2}M draws/s ({:.2} ns/draw)",
                    report.command_encode.draws_per_sec / 1e6,
                    report.command_encode.ns_per_draw
                );
                println!(
                    "[d] Live Apple Metal GPU                   : {} ({})",
                    report.metal_gpu.adapter_name, report.metal_gpu.backend
                );
                println!(
                    "    1M SAXPY Compute (N=1,048,576)         : ok={} err={:.1e} | {:.3} ms ({:.2} GB/s, {:.0} Melem/s)",
                    report.metal_gpu.saxpy_1m_verified,
                    report.metal_gpu.saxpy_1m_max_abs_err,
                    report.metal_gpu.saxpy_1m_median_ms,
                    report.metal_gpu.saxpy_1m_effective_gb_s,
                    report.metal_gpu.saxpy_1m_melems_per_sec
                );
                println!(
                    "    4M SAXPY Compute (N=4,194,304)         : ok={} err={:.1e} | {:.3} ms ({:.2} GB/s, {:.0} Melem/s)",
                    report.metal_gpu.saxpy_4m_verified,
                    report.metal_gpu.saxpy_4m_max_abs_err,
                    report.metal_gpu.saxpy_4m_median_ms,
                    report.metal_gpu.saxpy_4m_effective_gb_s,
                    report.metal_gpu.saxpy_4m_melems_per_sec
                );
                println!(
                    "    Workgroup Reduction (262,144 u32s)     : ok={} sum={} | {:.3} ms",
                    report.metal_gpu.reduction_verified,
                    report.metal_gpu.reduction_gpu_sum,
                    report.metal_gpu.reduction_median_ms
                );
                println!(
                    "    256x256 Triangle Render Readback       : ok={} hash={:#018x} | {:.3} ms ({:.0} fps)",
                    report.metal_gpu.triangle_verified,
                    report.metal_gpu.triangle_fnv1a_hash,
                    report.metal_gpu.triangle_median_ms,
                    report.metal_gpu.triangle_fps
                );
                println!(
                    "    512x512 Depth+100-Quad Instanced       : ok={} hash={:#018x} | {:.3} ms ({:.0} fps)",
                    report.metal_gpu.instanced_verified,
                    report.metal_gpu.instanced_fnv1a_hash,
                    report.metal_gpu.instanced_median_ms,
                    report.metal_gpu.instanced_fps
                );
                print_diff(&report.differential);
                if let Some(ref e2e) = report.e2e_metal_diff {
                    print_e2e_report(e2e);
                }

                println!("\n--- JSON SUMMARY ---");
                println!(
                    "{}",
                    serde_json::to_string_pretty(&serde_json::json!({
                        "oracle": report.oracle,
                        "rust_wgpu_version": report.rust_wgpu_version,
                        "format_lookup_49": report.format_lookup_49,
                        "format_lookup_118": report.format_lookup_118,
                        "naga_bench": report.naga_bench,
                        "validation_total": report.validation_total,
                        "command_encode": report.command_encode,
                        "metal_gpu": report.metal_gpu,
                        "differential": report.differential,
                        "e2e_metal_diff": report.e2e_metal_diff,
                    }))
                    .unwrap()
                );
            }

            if !report.differential.mismatches.is_empty() {
                eprintln!(
                    "DIFFERENTIAL MISMATCHES:\n{}",
                    report.differential.mismatches.join("\n")
                );
                std::process::exit(1);
            }
            if e2e_failed {
                if let Some(ref e2e) = report.e2e_metal_diff {
                    eprintln!("E2E MISMATCHES:\n{}", e2e.mismatches.join("\n"));
                }
                std::process::exit(1);
            }
        }
        other => {
            eprintln!(
                "Unknown subcommand `{other}`. Use: bench | diff | e2e | dump-golden | compile-backends | all [--json]"
            );
            std::process::exit(2);
        }
    }
}

fn print_diff(d: &DifferentialReport) {
    println!(
        "[e] Differential blood-gpu vs Rust 31.0.1  : limits={} formats={}/{} vertex={}/{} validation={}/{} mismatches={}",
        d.limits_match,
        d.formats_118_matched,
        d.formats_118_total,
        d.vertex_formats_matched,
        d.vertex_formats_total,
        d.validation_matched,
        d.validation_total,
        d.mismatches.len()
    );
    println!(
        "    Head-to-Head Format Lookup (49 core)   : Rust {:.3} ns/op vs Blood {:.3} ns/op ({:.2}x)",
        d.rust_format_49_ns_per_op, d.blood_format_49_ns_per_op, d.format_49_speedup
    );
    println!(
        "    Head-to-Head Format Lookup (118 all)   : Rust {:.3} ns/op vs Blood {:.3} ns/op ({:.2}x)",
        d.rust_format_118_ns_per_op, d.blood_format_118_ns_per_op, d.format_118_speedup
    );
    println!(
        "    Head-to-Head Draw Encode (per-call)    : Rust {:.2}M/s vs Blood {:.2}M/s ({:.2}x)",
        d.rust_encode_draws_per_sec / 1e6,
        d.blood_encode_per_call_draws_per_sec / 1e6,
        d.encode_per_call_speedup
    );
    println!(
        "    Head-to-Head Draw Encode (batch)       : Rust {:.2}M/s vs Blood {:.2}M/s ({:.2}x)",
        d.rust_encode_draws_per_sec / 1e6,
        d.blood_encode_batch_draws_per_sec / 1e6,
        d.encode_batch_speedup
    );
    if let Some(ref c) = d.cabi {
        println!(
            "    Live C11 Consumer ({}) : passed={} exports={}",
            c.library_name, c.cabi_tests_passed, c.c_header_exports
        );
        println!(
            "      C11 Format Lookup (5M ops)           : {:.3} ns/op ({:.2}x vs Rust)",
            c.c_fmt_ns_per_op, c.c_fmt_speedup_vs_rust
        );
        println!(
            "      C11 Single-Call Draw FFI (200k)      : {:.2} ns/call | {:.1}M draws/s ({:.2}x vs Rust)",
            c.c_draw_per_call_ns,
            c.c_draw_per_call_draws_per_sec / 1e6,
            c.c_draw_per_call_speedup_vs_rust
        );
        println!(
            "      C11 MultiDraw FFI (200k)             : {:.1}M draws/s ({:.2}x vs Rust)",
            c.c_draw_multi_draws_per_sec / 1e6,
            c.c_draw_multi_speedup_vs_rust
        );
        println!(
            "      C11 BatchDraw FFI (200k)             : {:.1}M draws/s ({:.2}x vs Rust)",
            c.c_draw_batch_draws_per_sec / 1e6,
            c.c_draw_batch_speedup_vs_rust
        );
    }
}
