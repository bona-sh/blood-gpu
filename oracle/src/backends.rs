//! Compiles WGSL shaders from NDJSON stdin using official Rust `naga` 31.0.1
//! into SPIR-V, HLSL, and GLSL (per entry point), emitting one NDJSON result per line.
//! Used as the official naga control by `scripts/check-backends.sh`.

use naga::back::{glsl, hlsl, spv};
use naga::front::wgsl as wgsl_in;
use naga::valid::{Capabilities, ValidationFlags, Validator};
use serde::{Deserialize, Serialize};
use std::io::{self, BufRead, Write};
use std::panic::{catch_unwind, AssertUnwindSafe};

#[derive(Deserialize)]
struct CompileRequest {
    id: String,
    wgsl: String,
}

#[derive(Serialize)]
struct EntryPointMeta {
    name: String,
    stage: &'static str,
}

#[derive(Serialize)]
struct GlslEntryOutput {
    name: String,
    stage: &'static str,
    source: Option<String>,
    error: Option<String>,
}

#[derive(Serialize)]
struct CompileResponse {
    id: String,
    ok: bool,
    error: Option<String>,
    entry_points: Vec<EntryPointMeta>,
    spv: Option<Vec<u32>>,
    spv_error: Option<String>,
    hlsl: Option<String>,
    hlsl_shader_model: Option<&'static str>,
    hlsl_entry_points: Vec<Option<String>>,
    hlsl_error: Option<String>,
    glsl: Vec<GlslEntryOutput>,
}

fn stage_str(stage: naga::ShaderStage) -> &'static str {
    match stage {
        naga::ShaderStage::Vertex => "vertex",
        naga::ShaderStage::Fragment => "fragment",
        naga::ShaderStage::Compute => "compute",
        naga::ShaderStage::Task => "task",
        naga::ShaderStage::Mesh => "mesh",
        naga::ShaderStage::RayGeneration => "rgen",
        naga::ShaderStage::Miss => "rmiss",
        naga::ShaderStage::AnyHit => "rahit",
        naga::ShaderStage::ClosestHit => "rchit",
    }
}

fn hlsl_sm_str(sm: hlsl::ShaderModel) -> &'static str {
    match sm {
        hlsl::ShaderModel::V5_0 => "5_0",
        hlsl::ShaderModel::V5_1 => "5_1",
        hlsl::ShaderModel::V6_0 => "6_0",
        hlsl::ShaderModel::V6_1 => "6_1",
        hlsl::ShaderModel::V6_2 => "6_2",
        hlsl::ShaderModel::V6_3 => "6_3",
        hlsl::ShaderModel::V6_4 => "6_4",
        hlsl::ShaderModel::V6_5 => "6_5",
        hlsl::ShaderModel::V6_6 => "6_6",
        hlsl::ShaderModel::V6_7 => "6_7",
        hlsl::ShaderModel::V6_8 => "6_8",
        hlsl::ShaderModel::V6_9 => "6_9",
    }
}

fn compile_spv(module: &naga::Module, info: &naga::valid::ModuleInfo) -> Result<Vec<u32>, String> {
    let versions = [(1, 3), (1, 4), (1, 5), (1, 6)];
    let mut last_err = String::new();
    for ver in versions {
        let opts = spv::Options {
            lang_version: ver,
            ..Default::default()
        };
        let res = catch_unwind(AssertUnwindSafe(|| {
            spv::write_vec(module, info, &opts, None).map_err(|e| e.to_string())
        }));
        match res {
            Ok(Ok(words)) => return Ok(words),
            Ok(Err(e)) => last_err = e,
            Err(_) => return Err("Rust naga SPIR-V writer panicked".to_string()),
        }
    }
    Err(last_err)
}

fn compile_hlsl(
    module: &naga::Module,
    info: &naga::valid::ModuleInfo,
) -> Result<(String, &'static str, Vec<Option<String>>), String> {
    let models = [
        hlsl::ShaderModel::V5_1,
        hlsl::ShaderModel::V6_0,
        hlsl::ShaderModel::V6_2,
        hlsl::ShaderModel::V6_6,
        hlsl::ShaderModel::V6_7,
    ];
    let pipe = hlsl::PipelineOptions::default();
    let mut last_err = String::new();
    for sm in models {
        let opts = hlsl::Options {
            shader_model: sm,
            ..Default::default()
        };
        let res = catch_unwind(AssertUnwindSafe(|| {
            let mut out = String::new();
            let mut writer = hlsl::Writer::new(&mut out, &opts, &pipe);
            let refl = writer.write(module, info, None).map_err(|e| e.to_string())?;
            let names: Vec<Option<String>> = refl
                .entry_point_names
                .into_iter()
                .map(|r| r.ok())
                .collect();
            Ok::<_, String>((out, hlsl_sm_str(sm), names))
        }));
        match res {
            Ok(Ok(v)) => return Ok(v),
            Ok(Err(e)) => last_err = e,
            Err(_) => return Err("Rust naga HLSL writer panicked".to_string()),
        }
    }
    Err(last_err)
}

fn compile_glsl_ep(
    module: &naga::Module,
    info: &naga::valid::ModuleInfo,
    ep: &naga::EntryPoint,
) -> Result<String, String> {
    let opts = glsl::Options {
        version: glsl::Version::Desktop(450),
        ..Default::default()
    };
    let pipe = glsl::PipelineOptions {
        shader_stage: ep.stage,
        entry_point: ep.name.clone(),
        multiview: None,
    };
    let res = catch_unwind(AssertUnwindSafe(|| {
        let mut out = String::new();
        let mut writer = glsl::Writer::new(
            &mut out,
            module,
            info,
            &opts,
            &pipe,
            naga::proc::BoundsCheckPolicies::default(),
        )
        .map_err(|e| e.to_string())?;
        writer.write().map_err(|e| e.to_string())?;
        Ok::<_, String>(out)
    }));
    match res {
        Ok(r) => r,
        Err(_) => Err("Rust naga GLSL writer panicked".to_string()),
    }
}

fn process_request(req: CompileRequest) -> CompileResponse {
    let parsed = catch_unwind(AssertUnwindSafe(|| wgsl_in::parse_str(&req.wgsl)));
    let module = match parsed {
        Ok(Ok(m)) => m,
        Ok(Err(e)) => {
            return CompileResponse {
                id: req.id,
                ok: false,
                error: Some(format!("wgsl parse: {}", e.emit_to_string(&req.wgsl))),
                entry_points: Vec::new(),
                spv: None,
                spv_error: None,
                hlsl: None,
                hlsl_shader_model: None,
                hlsl_entry_points: Vec::new(),
                hlsl_error: None,
                glsl: Vec::new(),
            };
        }
        Err(_) => {
            return CompileResponse {
                id: req.id,
                ok: false,
                error: Some("Rust naga WGSL parser panicked".to_string()),
                entry_points: Vec::new(),
                spv: None,
                spv_error: None,
                hlsl: None,
                hlsl_shader_model: None,
                hlsl_entry_points: Vec::new(),
                hlsl_error: None,
                glsl: Vec::new(),
            };
        }
    };

    let validated = catch_unwind(AssertUnwindSafe(|| {
        Validator::new(ValidationFlags::all(), Capabilities::all()).validate(&module)
    }));
    let info = match validated {
        Ok(Ok(info)) => info,
        Ok(Err(e)) => {
            return CompileResponse {
                id: req.id,
                ok: false,
                error: Some(format!("validate: {:?}", e.into_inner())),
                entry_points: Vec::new(),
                spv: None,
                spv_error: None,
                hlsl: None,
                hlsl_shader_model: None,
                hlsl_entry_points: Vec::new(),
                hlsl_error: None,
                glsl: Vec::new(),
            };
        }
        Err(_) => {
            return CompileResponse {
                id: req.id,
                ok: false,
                error: Some("Rust naga validator panicked".to_string()),
                entry_points: Vec::new(),
                spv: None,
                spv_error: None,
                hlsl: None,
                hlsl_shader_model: None,
                hlsl_entry_points: Vec::new(),
                hlsl_error: None,
                glsl: Vec::new(),
            };
        }
    };

    let entry_points: Vec<EntryPointMeta> = module
        .entry_points
        .iter()
        .map(|ep| EntryPointMeta {
            name: ep.name.clone(),
            stage: stage_str(ep.stage),
        })
        .collect();

    let (spv, spv_error) = match compile_spv(&module, &info) {
        Ok(w) => (Some(w), None),
        Err(e) => (None, Some(e)),
    };

    let (hlsl, hlsl_shader_model, hlsl_entry_points, hlsl_error) =
        match compile_hlsl(&module, &info) {
            Ok((src, sm, names)) => (Some(src), Some(sm), names, None),
            Err(e) => (None, None, Vec::new(), Some(e)),
        };

    let mut glsl = Vec::with_capacity(module.entry_points.len());
    for ep in &module.entry_points {
        match compile_glsl_ep(&module, &info, ep) {
            Ok(src) => glsl.push(GlslEntryOutput {
                name: ep.name.clone(),
                stage: stage_str(ep.stage),
                source: Some(src),
                error: None,
            }),
            Err(e) => glsl.push(GlslEntryOutput {
                name: ep.name.clone(),
                stage: stage_str(ep.stage),
                source: None,
                error: Some(e),
            }),
        }
    }

    CompileResponse {
        id: req.id,
        ok: true,
        error: None,
        entry_points,
        spv,
        spv_error,
        hlsl,
        hlsl_shader_model,
        hlsl_entry_points,
        hlsl_error,
        glsl,
    }
}

pub fn run_compile_backends_ndjson() -> Result<(), String> {
    let stdin = io::stdin();
    let stdout = io::stdout();
    let mut out = io::BufWriter::new(stdout.lock());
    for line in stdin.lock().lines() {
        let line = line.map_err(|e| e.to_string())?;
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let req: CompileRequest =
            serde_json::from_str(trimmed).map_err(|e| format!("bad input JSON: {e}"))?;
        let resp = process_request(req);
        serde_json::to_writer(&mut out, &resp).map_err(|e| e.to_string())?;
        out.write_all(b"\n").map_err(|e| e.to_string())?;
        out.flush().map_err(|e| e.to_string())?;
    }
    Ok(())
}
