//! The MSL naga 29 writes, in the format of `pkg/naga_text`.
//!
//! naga29-text LIST OUT_DIR [--pull]: line `k` of `LIST` is a WGSL path, whose text goes to `OUT_DIR/k.msl`. With `--pull`
//! vertex shaders read their inputs from buffers themselves, in some format.
//! naga29-text --one FILE [KEY=VALUE...]: the text of one shader with these override values.
//! naga29-text --ir FILE [KEY=VALUE...]: its modules too, on stderr.
use naga::{back::msl, proc::BoundsCheckPolicy as B, valid::*};
use std::fmt::Write as _;

fn slots(m: &naga::Module) -> msl::EntryPointResources {
    let mut e = msl::EntryPointResources { sizes_buffer: Some(30), immediates_buffer: Some(29), ..Default::default() };
    let (mut b, mut t, mut s) = (0u8, 0u8, 0u8);
    for (_, g) in m.global_variables.iter() {
        let Some(rb) = g.binding else { continue };
        if e.resources.contains_key(&rb) { continue }
        let mut inner = &m.types[g.ty].inner;
        if let naga::TypeInner::BindingArray { base, .. } = inner { inner = &m.types[*base].inner; }
        let mut bt = msl::BindTarget::default();
        match inner {
            naga::TypeInner::Image { class: naga::ImageClass::External, .. } => {
                bt.external_texture = Some(msl::BindExternalTextureTarget { planes: [t, t + 1, t + 2], params: b });
                t += 3; b += 1;
            }
            naga::TypeInner::Image { class, .. } => {
                bt.texture = Some(t); t += 1;
                if let naga::ImageClass::Storage { access, .. } = class { bt.mutable = access.contains(naga::StorageAccess::STORE); }
            }
            naga::TypeInner::Sampler { .. } => { bt.sampler = Some(msl::BindSamplerTarget::Resource(s)); s += 1; }
            _ => {
                bt.buffer = Some(b); b += 1;
                if let naga::AddressSpace::Storage { access } = g.space { bt.mutable = access.contains(naga::StorageAccess::STORE); }
            }
        }
        e.resources.insert(rb, bt);
    }
    e
}

/// Two buffers holding the vertex inputs in turn, in formats that go round with `k` and the location.
fn vertex_buffers(m: &naga::Module, ep: &naga::EntryPoint, k: u32) -> Vec<msl::VertexBufferMapping> {
    let mut buffers: Vec<_> = [(28, msl::VertexBufferStepMode::ByVertex), (27, msl::VertexBufferStepMode::ByInstance)]
        .into_iter().map(|(id, step_mode)| msl::VertexBufferMapping { id, stride: 0, step_mode, attributes: vec![] }).collect();
    let mut add = |binding: &Option<naga::Binding>, ty: naga::Handle<naga::Type>| {
        let Some(naga::Binding::Location { location, .. }) = *binding else { return };
        let formats: &[u32] = match m.types[ty].inner.scalar_kind() {
            Some(naga::ScalarKind::Uint) => &[0, 1, 2, 12, 13, 14, 31, 32, 33, 34],
            Some(naga::ScalarKind::Sint) => &[3, 4, 5, 15, 16, 17, 35, 36, 37, 38],
            _ => &[6, 7, 8, 9, 10, 11, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 43, 44],
        };
        let b = &mut buffers[(location % 2) as usize];
        // SAFETY: the numbers are the enum's own.
        let format = unsafe { std::mem::transmute::<u32, naga::back::msl::VertexFormat>(formats[((k + location) as usize) % formats.len()]) };
        b.attributes.push(msl::AttributeMapping { shader_location: location, offset: b.stride, format });
        b.stride += 16;
    };
    for a in &ep.function.arguments {
        match m.types[a.ty].inner {
            naga::TypeInner::Struct { ref members, .. } => members.iter().for_each(|f| add(&f.binding, f.ty)),
            _ => add(&a.binding, a.ty),
        }
    }
    buffers.retain(|b| b.stride > 0);
    buffers
}

fn one(src: &str, ir: bool, constants: &naga::back::PipelineConstants, pull: Option<u32>) -> String {
    let mut out = String::new();
    let m = match naga::front::wgsl::parse_str(src) { Ok(m) => m, Err(e) => return format!("//ERR parse {}\n", e.message()) };
    if ir { eprintln!("{:#?}", m); }
    let i = match Validator::new(ValidationFlags::all(), Capabilities::all()).validate(&m) {
        Ok(i) => i,
        Err(e) => return format!("//ERR valid {}\n", format!("{:?}", e.into_inner()).replace('\n', " ")),
    };
    for ep in &m.entry_points {
        let _ = writeln!(out, "//EP {:?} {}", ep.stage, ep.name);
        if !matches!(ep.stage, naga::ShaderStage::Vertex | naga::ShaderStage::Fragment | naga::ShaderStage::Compute) { let _ = writeln!(out, "//ERR stage"); continue }
        let (m2, i2) = match naga::back::pipeline_constants::process_overrides(&m, &i, Some((ep.stage, &ep.name)), constants) {
            Ok(r) => r, Err(e) => { let _ = writeln!(out, "//ERR override {}", e); continue }
        };
        if ir { eprintln!("==== {}\n{:#?}", ep.name, m2); }
        let o = msl::Options {
            lang_version: (3, 2), fake_missing_bindings: false,
            per_entry_point_map: [(ep.name.clone(), slots(&m))].into_iter().collect(),
            bounds_check_policies: naga::proc::BoundsCheckPolicies { index: B::Restrict, buffer: B::Restrict, image_load: B::Restrict, binding_array: B::Unchecked },
            zero_initialize_workgroup_memory: true, force_loop_bounding: true, ..Default::default()
        };
        let p = msl::PipelineOptions { entry_point: Some((ep.stage, ep.name.clone())), allow_and_force_point_size: false,
            vertex_pulling_transform: pull.is_some(),
            vertex_buffer_mappings: match pull { Some(k) if ep.stage == naga::ShaderStage::Vertex => vertex_buffers(&m2, m2.entry_points.iter().find(|e| e.name == ep.name && e.stage == ep.stage).unwrap(), k), _ => vec![] },
        };
        match msl::write_string(&m2, &i2, &o, &p) {
            Ok((t, inf)) => match &inf.entry_point_names[0] {
                Ok(n) => { let _ = write!(out, "//FN {}\n{}", n, t); }
                Err(e) => { let _ = writeln!(out, "//ERR ep {}", e); }
            },
            Err(e) => { let _ = writeln!(out, "//ERR write {}", e); }
        }
    }
    out
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a[1] == "--ir" || a[1] == "--one" {
        let constants = a[3..].iter().filter_map(|c| c.split_once('=')).map(|(k, v)| (k.into(), v.parse().unwrap())).collect();
        print!("{}", one(&std::fs::read_to_string(&a[2]).unwrap(), a[1] == "--ir", &constants, None));
        return
    }
    let pull = a.get(3).is_some_and(|a| a == "--pull");
    std::panic::set_hook(Box::new(|_| {}));
    let list: Vec<String> = std::fs::read_to_string(&a[1]).unwrap().lines().map(String::from).collect();
    let next = std::sync::atomic::AtomicUsize::new(0);
    std::thread::scope(|s| {
        for _ in 0..4 {
            std::thread::Builder::new().stack_size(64 << 20).spawn_scoped(s, || loop {
                let k = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                if k >= list.len() { break }
                let r = match std::fs::read_to_string(&list[k]) {
                    Ok(src) => std::panic::catch_unwind(|| one(&src, false, &Default::default(), pull.then_some(k as u32))).unwrap_or_else(|_| "//ERR panic\n".into()),
                    Err(_) => "//ERR read\n".into(),
                };
                std::fs::write(format!("{}/{}.msl", a[2], k), r).unwrap();
            }).unwrap();
        }
    });
}
