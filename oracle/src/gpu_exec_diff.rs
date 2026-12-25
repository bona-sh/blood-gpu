//! Runs shaders on the GPU as compiled by Rust naga and by Blood, and compares the output words.
//! Accepting a shader and emitting code that compiles says nothing about whether it computes the
//! right values, so this is the check that does. The shaders are in `gpu/cases.txt`.

use naga::back::msl;
use naga::front::{glsl, spv, wgsl};
use naga::valid::{Capabilities, ValidationFlags, Validator};
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::process::Command;

const CASES: &str = include_str!("../gpu/cases.txt");
const RUNNER: &str = include_str!("../gpu/runner.swift");
const OUTPUT: &str = "@group(0) @binding(0) var<storage, read_write> o: array<u32, 64>;\n";
/// The runner binds textures and samplers in this order.
const TEXTURES: &str = "@group(0) @binding(1) var t: texture_2d<f32>;
@group(0) @binding(2) var s: sampler;
@group(0) @binding(3) var st: texture_storage_2d<rgba8unorm, write>;
@group(0) @binding(4) var d: texture_depth_2d;
@group(0) @binding(5) var cs: sampler_comparison;
@group(0) @binding(6) var ta: texture_2d_array<f32>;
";

pub struct GpuCase {
    pub name: String,
    pub unsupported: bool,
    /// Output words that hold struct padding, whose value WGSL leaves open.
    pub padding: Vec<usize>,
    /// Routes that can't give the right answer through no fault of Blood's; the header of `cases.txt` has the reasons.
    pub skipped: Vec<String>,
    pub wgsl: String,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct GpuExecSummary {
    pub cases: usize,
    /// Cases Blood has to reject, and does.
    pub unsupported: usize,
    pub msl_identical: usize,
    /// Blood's other outputs, read back by Rust naga. The rest were refused by the backend.
    pub spv_identical: usize,
    pub wgsl_identical: usize,
    pub glsl_identical: usize,
    /// GLSL that naga's GLSL front end can't read, so it wasn't run.
    pub glsl_unreadable: Vec<String>,
    /// SPIR-V and GLSL read by Blood: from its own writers, and from Rust naga's.
    pub own_spv_identical: usize,
    pub rust_spv_identical: usize,
    pub own_glsl_identical: usize,
    pub rust_glsl_identical: usize,
    /// Input that Blood refused, so it wasn't run.
    pub input_refused: Vec<String>,
    pub mismatches: Vec<String>,
}

pub fn gpu_cases() -> Vec<GpuCase> {
    CASES
        .split("\n### ")
        .skip(1)
        .map(|c| {
            let (head, body) = c.split_once('\n').expect("case body");
            let mut words = head.split_whitespace();
            let name = words.next().expect("case name").to_string();
            let flags: Vec<&str> = words.collect();
            // Directives have to come before the declarations added here.
            let is_directive = |l: &&str| l.starts_with("enable ") || l.starts_with("diagnostic(");
            let mut src: String = body.lines().filter(is_directive).map(|l| format!("{l}\n")).collect();
            let body: String = body.lines().filter(|l| !is_directive(l)).map(|l| format!("{l}\n")).collect();
            if !body.contains("@binding(0)") {
                src.push_str(OUTPUT);
            }
            if flags.contains(&"!tex") {
                src.push_str(TEXTURES);
            }
            if body.contains("fn main") {
                src.push_str(&body);
            } else {
                src.push_str(&format!("@compute @workgroup_size(1) fn main() {{\n{body}\n}}\n"));
            }
            let list = |prefix: &str| -> Vec<String> {
                flags.iter().filter_map(|f| f.strip_prefix(prefix)).flat_map(|l| l.split(',')).map(String::from).collect()
            };
            let padding = list("!padding=").iter().map(|w| w.parse().expect("word number")).collect();
            GpuCase { name, unsupported: flags.contains(&"!unsupported"), padding, skipped: list("!skip="), wgsl: src }
        })
        .collect()
}

type Slots = std::collections::BTreeMap<naga::ResourceBinding, msl::BindTarget>;

/// Metal slots of the shader's resources, numbered in declaration order as Blood does. A module read
/// back from GLSL can lack the unused ones, so it takes its numbers from the WGSL module.
fn slots(module: &naga::Module) -> Slots {
    let (mut buffers, mut textures, mut samplers) = (0u8, 0u8, 0u8);
    let next = |n: &mut u8| {
        *n += 1;
        Some(*n - 1)
    };
    let mut globals: Vec<_> = module.global_variables.iter().filter_map(|(_, g)| Some((g.binding?, g))).collect();
    globals.sort_by_key(|(b, _)| (b.group, b.binding));
    let mut slots = Slots::new();
    for (binding, g) in globals {
        let mut target = msl::BindTarget { mutable: true, ..Default::default() };
        match module.types[g.ty].inner {
            naga::TypeInner::Image { .. } => target.texture = next(&mut textures),
            naga::TypeInner::Sampler { .. } => {
                target.sampler = next(&mut samplers).map(msl::BindSamplerTarget::Resource)
            }
            _ => target.buffer = next(&mut buffers),
        }
        slots.insert(binding, target);
    }
    slots
}

/// MSL for the first entry point.
fn to_msl(module: &naga::Module, slots: &Slots) -> Result<(String, String), String> {
    let info = Validator::new(ValidationFlags::all(), Capabilities::all())
        .validate(module)
        .map_err(|e| format!("{:?}", e.into_inner()))?;
    let res = msl::EntryPointResources { resources: slots.clone(), sizes_buffer: Some(24), ..Default::default() };
    let options = msl::Options {
        lang_version: (3, 1),
        fake_missing_bindings: false,
        // Apple's compiler ends a loop after one pass when it has a `continue` and naga's
        // `uint2 loop_bound` guard, so naga's guarded output isn't a correct reference.
        force_loop_bounding: false,
        per_entry_point_map: [(module.entry_points[0].name.clone(), res)].into_iter().collect(),
        ..Default::default()
    };
    let (src, names) = msl::write_string(module, &info, &options, &Default::default()).map_err(|e| e.to_string())?;
    let entry = names.entry_point_names[0].clone().map_err(|e| e.to_string())?;
    Ok((src, entry))
}

fn to_spirv(wgsl: &str) -> Result<Vec<u32>, String> {
    let module = wgsl::parse_str(wgsl).map_err(|e| e.emit_to_string(wgsl))?;
    let info = Validator::new(ValidationFlags::all(), Capabilities::all())
        .validate(&module)
        .map_err(|e| format!("{:?}", e.into_inner()))?;
    // Clamped array indexes and loop guards aren't in the reference either.
    let options = naga::back::spv::Options { force_loop_bounding: false, ..Default::default() };
    // naga 31's SPIR-V and GLSL writers panic on some modules its validator accepts.
    std::panic::catch_unwind(|| naga::back::spv::write_vec(&module, &info, &options, None).map_err(|e| e.to_string()))
        .unwrap_or_else(|_| Err("Rust naga's SPIR-V writer panicked".into()))
}

fn to_glsl(wgsl: &str) -> Result<String, String> {
    use naga::back::glsl;
    let module = wgsl::parse_str(wgsl).map_err(|e| e.emit_to_string(wgsl))?;
    let info = Validator::new(ValidationFlags::all(), Capabilities::all())
        .validate(&module)
        .map_err(|e| format!("{:?}", e.into_inner()))?;
    let binding_map = module
        .global_variables
        .iter()
        .filter_map(|(_, g)| g.binding)
        .map(|b| (b, b.binding as u8))
        .collect();
    let options = glsl::Options { version: glsl::Version::Desktop(450), binding_map, ..Default::default() };
    let pipeline = glsl::PipelineOptions {
        shader_stage: module.entry_points[0].stage,
        entry_point: module.entry_points[0].name.clone(),
        multiview: None,
    };
    let mut out = String::new();
    glsl::Writer::new(&mut out, &module, &info, &options, &pipeline, Default::default())
        .and_then(|mut w| w.write())
        .map_err(|e| e.to_string())?;
    Ok(out)
}

struct Runner {
    dir: PathBuf,
    list: String,
    keys: Vec<(usize, &'static str)>,
}

impl Runner {
    fn add(&mut self, case: usize, kind: &'static str, src: &str, entry: &str) -> Result<(), String> {
        let path = self.dir.join(format!("{case}.{kind}.metal"));
        std::fs::write(&path, src).map_err(|e| e.to_string())?;
        self.list.push_str(&format!("{}\t{entry}\n", path.display()));
        self.keys.push((case, kind));
        Ok(())
    }

    fn run(self) -> Result<HashMap<(usize, &'static str), String>, String> {
        let source = self.dir.join("runner.swift");
        let bin = self.dir.join("runner");
        let list = self.dir.join("list.txt");
        std::fs::write(&source, RUNNER).map_err(|e| e.to_string())?;
        std::fs::write(&list, &self.list).map_err(|e| e.to_string())?;
        let build = Command::new("xcrun")
            .args(["swiftc", "-O", "-o"])
            .arg(&bin)
            .arg(&source)
            .output()
            .map_err(|e| format!("xcrun swiftc: {e}"))?;
        if !build.status.success() {
            return Err(format!("runner.swift didn't build: {}", String::from_utf8_lossy(&build.stderr)));
        }
        let out = Command::new(&bin).arg(&list).output().map_err(|e| e.to_string())?;
        let text = String::from_utf8_lossy(&out.stdout).to_string();
        let lines: Vec<&str> = text.lines().collect();
        if lines.len() != self.keys.len() {
            return Err(format!(
                "the GPU runner stopped after {} of {} shaders: {}",
                lines.len(),
                self.keys.len(),
                String::from_utf8_lossy(&out.stderr)
            ));
        }
        Ok(self.keys.into_iter().zip(lines.into_iter().map(String::from)).collect())
    }
}

/// The words of `output` without those in `skip`.
fn compared(output: &str, skip: &[usize]) -> String {
    if skip.is_empty() || output.starts_with("ERROR") {
        return output.to_string();
    }
    let word = |(i, w)| if skip.contains(&i) { "-" } else { w };
    output.split(' ').enumerate().map(word).collect::<Vec<_>>().join(" ")
}

fn first_difference(want: &str, got: &str) -> String {
    if got.starts_with("ERROR") {
        return got.to_string();
    }
    want.split(' ')
        .zip(got.split(' '))
        .enumerate()
        .find(|(_, (a, b))| a != b)
        .map(|(i, (a, b))| format!("word {i}: Rust {a}, Blood {b}"))
        .unwrap_or_else(|| "different length".into())
}

pub fn run_gpu_exec_diff(blood_cli: &Path) -> Result<GpuExecSummary, String> {
    let cases = gpu_cases();
    let responses = crate::e2e_metal_diff::blood_wgsl_responses(
        blood_cli,
        &cases.iter().map(|c| (c.name.as_str(), c.wgsl.as_str())).collect::<Vec<_>>(),
    )?;
    let dir = std::env::temp_dir().join(format!("blood_gpu_exec_{}", std::process::id()));
    std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
    let mut runner = Runner { dir: dir.clone(), list: String::new(), keys: Vec::new() };
    let mut sum = GpuExecSummary { cases: cases.len(), ..Default::default() };

    for (i, (case, resp)) in cases.iter().zip(&responses).enumerate() {
        let name = &case.name;
        let reference = wgsl::parse_str(&case.wgsl)
            .map_err(|e| e.emit_to_string(&case.wgsl))
            .and_then(|m| {
                let slots = slots(&m);
                to_msl(&m, &slots).map(|r| (r, slots))
            })
            .map_err(|e| format!("Rust naga can't compile `{name}`: {e}"))?;
        let (reference, slots) = reference;
        let accepted = resp["ok"].as_bool() == Some(true);
        if case.unsupported {
            if accepted {
                sum.mismatches.push(format!("`{name}` is marked unsupported, but Blood accepted it"));
            } else {
                sum.unsupported += 1;
            }
            continue;
        }
        if !accepted {
            sum.mismatches.push(format!("Blood rejected `{name}`: {}", resp["error"]));
            continue;
        }
        runner.add(i, "rust", &reference.0, &reference.1)?;
        runner.add(i, "msl", resp["msl"].as_str().unwrap_or(""), "main_")?;

        let mut read_back = |kind: &'static str, module: Result<naga::Module, String>| match module.and_then(|m| to_msl(&m, &slots)) {
            _ if case.skipped.iter().any(|s| s == kind) => Ok(()),
            Ok((src, entry)) => runner.add(i, kind, &src, &entry),
            Err(e) if kind == "glsl" => {
                sum.glsl_unreadable.push(format!("{name}: {}", e.chars().take(160).collect::<String>()));
                Ok(())
            }
            Err(e) => {
                sum.mismatches.push(format!("Rust naga can't read Blood's {kind} for `{name}`: {e}"));
                Ok(())
            }
        };
        let words: Vec<u32> = resp["spv"].as_array().into_iter().flatten().filter_map(|w| w.as_u64()).map(|w| w as u32).collect();
        if !words.is_empty() {
            read_back("spv", spv::parse_u8_slice(bytemuck::cast_slice(&words), &Default::default()).map_err(|e| format!("{e:?}")))?;
        }
        if let Some(src) = resp["wgsl"].as_str().filter(|s| !s.is_empty()) {
            read_back("wgsl", wgsl::parse_str(src).map_err(|e| e.message().to_string()))?;
        }
        if let Some(src) = resp["glsl"].as_str().filter(|s| !s.is_empty()) {
            let stage = if case.wgsl.contains("@fragment") { naga::ShaderStage::Fragment } else { naga::ShaderStage::Compute };
            let parsed = glsl::Frontend::default().parse(&glsl::Options { stage, defines: Default::default() }, src);
            read_back("glsl", parsed.map_err(|e| format!("{:?}", e.errors)))?;
        }
    }

    let mut inputs: Vec<(usize, &'static str, serde_json::Value)> = Vec::new();
    for (i, (case, resp)) in cases.iter().zip(&responses).enumerate().filter(|(_, (c, _))| !c.unsupported) {
        let stage = if case.wgsl.contains("@fragment") { "fragment" } else { "compute" };
        if resp["spv"].as_array().is_some_and(|w| !w.is_empty()) {
            inputs.push((i, "own_spv", serde_json::json!({ "spv": resp["spv"] })));
        }
        if resp["glsl"].as_str().is_some_and(|g| !g.is_empty()) {
            inputs.push((i, "own_glsl", serde_json::json!({ "glsl": resp["glsl"], "stage": stage })));
        }
        match to_spirv(&case.wgsl) {
            Ok(spv) => inputs.push((i, "rust_spv", serde_json::json!({ "spv": spv }))),
            Err(e) => sum.input_refused.push(format!("{} (rust_spv): {e}", case.name)),
        }
        // Rust's GLSL writer has limits of its own.
        let glsl = std::panic::catch_unwind(|| to_glsl(&case.wgsl)).unwrap_or_else(|_| Err(String::new()));
        if let Ok(glsl) = glsl {
            inputs.push((i, "rust_glsl", serde_json::json!({ "glsl": glsl, "stage": stage })));
        }
    }
    inputs.retain(|(i, kind, _)| !cases[*i].skipped.iter().any(|s| s == kind));
    let requests: Vec<_> = inputs.iter().map(|(_, _, r)| r.clone()).collect();
    for ((i, kind, _), resp) in inputs.iter().zip(crate::e2e_metal_diff::blood_to_msl_responses(blood_cli, &requests)?) {
        if resp["ok"].as_bool() == Some(true) {
            runner.add(*i, kind, resp["msl"].as_str().unwrap_or(""), "main_")?;
        } else {
            sum.input_refused.push(format!("{} ({kind}): {}", cases[*i].name, resp["error"]));
        }
    }

    let keys = runner.keys.clone();
    let outputs = runner.run()?;
    for (i, kind) in keys {
        let output = |kind| compared(&outputs[&(i, kind)], &cases[i].padding);
        let (want, got, name) = (&output("rust"), &output(kind), &cases[i].name);
        if kind == "rust" {
            if want.starts_with("ERROR") {
                sum.mismatches.push(format!("the Rust reference for `{name}` didn't run: {want}"));
            }
            continue;
        }
        if want.starts_with("ERROR") {
            continue;
        }
        if want != got {
            sum.mismatches.push(format!("`{name}` ({kind}) gives a different result: {}", first_difference(want, got)));
            continue;
        }
        match kind {
            "msl" => sum.msl_identical += 1,
            "spv" => sum.spv_identical += 1,
            "wgsl" => sum.wgsl_identical += 1,
            "own_spv" => sum.own_spv_identical += 1,
            "rust_spv" => sum.rust_spv_identical += 1,
            "own_glsl" => sum.own_glsl_identical += 1,
            "rust_glsl" => sum.rust_glsl_identical += 1,
            _ => sum.glsl_identical += 1,
        }
    }
    if sum.mismatches.is_empty() {
        let _ = std::fs::remove_dir_all(&dir);
    }
    Ok(sum)
}
