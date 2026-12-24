//! Turns the WGSL files named on standard input into SPIR-V and GLSL with official naga 29.0.3, for more shaders to
//! compare the other two front ends with:
//!   naga-convert CAPABILITIES OUT_DIR < list
//! Writes NAME.spv, and NAME.ENTRY.vert, .frag or .comp for each entry point that GLSL 4.50 can hold.
use naga::{back, front, proc::BoundsCheckPolicies, valid, ShaderStage};
use std::{fs, io, io::BufRead, panic, path::Path};

fn convert(path: &str, caps: valid::Capabilities, out: &Path) -> Option<()> {
    let source = fs::read_to_string(path).ok()?;
    let mut options = front::wgsl::Options::new();
    options.capabilities = caps;
    let module = front::wgsl::Frontend::new_with_options(options).parse(&source).ok()?;
    let info = valid::Validator::new(valid::ValidationFlags::all(), caps).validate(&module).ok()?;
    let name = Path::new(path).file_stem()?.to_str()?;
    let spv = back::spv::Options { lang_version: (1, 3), ..Default::default() };
    if let Ok(words) = back::spv::write_vec(&module, &info, &spv, None) {
        let bytes: Vec<u8> = words.iter().flat_map(|w| w.to_le_bytes()).collect();
        fs::write(out.join(format!("{name}.spv")), bytes).ok()?;
    }
    for ep in &module.entry_points {
        let ext = match ep.stage {
            ShaderStage::Vertex => "vert",
            ShaderStage::Fragment => "frag",
            ShaderStage::Compute => "comp",
            _ => continue,
        };
        let options = back::glsl::Options { version: back::glsl::Version::Desktop(450), ..Default::default() };
        let pipeline = back::glsl::PipelineOptions { shader_stage: ep.stage, entry_point: ep.name.clone(), multiview: None };
        let mut text = String::new();
        let written = back::glsl::Writer::new(&mut text, &module, &info, &options, &pipeline, BoundsCheckPolicies::default())
            .is_ok_and(|mut w| w.write().is_ok());
        if written {
            fs::write(out.join(format!("{name}.{}.{ext}", ep.name)), text).ok()?;
        }
    }
    Some(())
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let caps = valid::Capabilities::from_bits_truncate(u64::from_str_radix(&args[1], 16).expect("capabilities"));
    panic::set_hook(Box::new(|_| {}));
    fs::create_dir_all(&args[2]).expect("output directory");
    for line in io::stdin().lock().lines() {
        let path = line.expect("list");
        // Its writers panic on a few modules.
        let _ = panic::catch_unwind(|| convert(&path, caps, Path::new(&args[2])));
    }
}
