//! What official naga 29.0.3 says about each shader named on standard input:
//!   naga-verdict CAPABILITIES [OUT_DIR] < list
//! CAPABILITIES are `naga::valid::Capabilities` bits in hexadecimal. Prints `path<TAB>verdict<TAB>message`, where the
//! verdict is ok, parse, valid (refused by the validator) or panic, and with OUT_DIR one more line per entry point:
//! `path<TAB>entry:NAME<TAB>ok or the error`. Its Metal code goes to OUT_DIR/N.NAME.metal, N being the line of the list.
use naga::{back::msl, front, proc::BoundsCheckPolicy, valid};
use std::{fs, io, io::BufRead, io::Write, panic, path::Path};

fn first_lines(s: &str) -> String {
    let text = s.replace('\t', " ");
    text.lines().map(str::trim).filter(|l| !l.is_empty()).collect::<Vec<_>>().join(" | ")
}

fn glsl_stage(ext: &str) -> Option<naga::ShaderStage> {
    Some(match ext {
        "vert" => naga::ShaderStage::Vertex,
        "frag" => naga::ShaderStage::Fragment,
        "comp" => naga::ShaderStage::Compute,
        _ => return None,
    })
}

fn parse(path: &str, data: &[u8], caps: valid::Capabilities) -> Result<naga::Module, String> {
    let ext = Path::new(path).extension().and_then(|e| e.to_str()).unwrap_or("");
    if ext == "spv" {
        let options = front::spv::Options { adjust_coordinate_space: false, strict_capabilities: true, block_ctx_dump_prefix: None };
        // wgpu-native hands over whole words.
        return front::spv::parse_u8_slice(&data[..data.len() / 4 * 4], &options).map_err(|e| e.to_string());
    }
    let source = std::str::from_utf8(data).map_err(|_| "not UTF-8".to_string())?;
    if let Some(stage) = glsl_stage(ext) {
        let options = front::glsl::Options { stage, defines: Default::default() };
        return front::glsl::Frontend::default().parse(&options, source).map_err(|e| e.emit_to_string(source));
    }
    let mut options = front::wgsl::Options::new();
    options.capabilities = caps;
    front::wgsl::Frontend::new_with_options(options).parse(source).map_err(|e| e.emit_to_string(source))
}

fn cause(e: &dyn std::error::Error) -> String {
    let mut text = e.to_string();
    let mut at = e.source();
    while let Some(s) = at {
        text += " | ";
        text += &s.to_string();
        at = s.source();
    }
    text
}

fn entry_msl(module: &naga::Module, info: &valid::ModuleInfo, stage: naga::ShaderStage, name: &str) -> Result<String, String> {
    let at = (stage, name);
    let (module, info) = naga::back::pipeline_constants::process_overrides(module, info, Some(at), &Default::default()).map_err(|e| cause(&e))?;
    let policies = naga::proc::BoundsCheckPolicies {
        index: BoundsCheckPolicy::Restrict,
        buffer: BoundsCheckPolicy::Restrict,
        image_load: BoundsCheckPolicy::Restrict,
        binding_array: BoundsCheckPolicy::Unchecked,
    };
    let options = msl::Options { lang_version: (3, 2), bounds_check_policies: policies, zero_initialize_workgroup_memory: true, force_loop_bounding: true, ..Default::default() };
    let pipeline = msl::PipelineOptions { entry_point: Some((stage, name.to_string())), ..Default::default() };
    let (text, out) = msl::write_string(&module, &info, &options, &pipeline).map_err(|e| cause(&e))?;
    match out.entry_point_names.first() {
        Some(Err(e)) => Err(cause(e)),
        _ => Ok(text),
    }
}

fn verdict(n: usize, path: &str, caps: valid::Capabilities, out_dir: Option<&str>) -> String {
    let data = match fs::read(path) {
        Ok(d) => d,
        Err(e) => return format!("{path}\tunreadable\t{e}\n"),
    };
    let module = match parse(path, &data, caps) {
        Ok(m) => m,
        Err(e) => return format!("{path}\tparse\t{}\n", first_lines(&e)),
    };
    let info = match valid::Validator::new(valid::ValidationFlags::all(), caps).validate(&module) {
        Ok(i) => i,
        Err(e) => return format!("{path}\tvalid\t{}\n", first_lines(&cause(&e))),
    };
    let mut out = format!("{path}\tok\t\n");
    let Some(dir) = out_dir else { return out };
    for ep in &module.entry_points {
        let result = match panic::catch_unwind(panic::AssertUnwindSafe(|| entry_msl(&module, &info, ep.stage, &ep.name))) {
            Ok(Ok(text)) => {
                fs::write(format!("{dir}/{n}.{}.metal", ep.name), text).unwrap();
                "ok".to_string()
            }
            Ok(Err(e)) => first_lines(&e),
            Err(_) => "panic".to_string(),
        };
        out += &format!("{path}\tentry:{}\t{result}\n", ep.name);
    }
    out
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let caps = valid::Capabilities::from_bits_truncate(u64::from_str_radix(&args[1], 16).unwrap());
    let out_dir = args.get(2).cloned();
    panic::set_hook(Box::new(|_| {}));
    let run = move || {
        let mut stdout = io::stdout().lock();
        for (n, line) in io::stdin().lock().lines().enumerate() {
            let path = line.unwrap();
            let text = panic::catch_unwind(panic::AssertUnwindSafe(|| verdict(n + 1, &path, caps, out_dir.as_deref()))).unwrap_or_else(|e| {
                let why = e.downcast_ref::<String>().cloned().or(e.downcast_ref::<&str>().map(|s| s.to_string())).unwrap_or_default();
                format!("{path}\tpanic\t{}\n", first_lines(&why))
            });
            stdout.write_all(text.as_bytes()).unwrap();
        }
    };
    std::thread::Builder::new().stack_size(64 << 20).spawn(run).unwrap().join().unwrap();
}
