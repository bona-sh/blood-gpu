enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(bitcast<u32>(vec2<f16>(v, 0.0h))); }

@compute @workgroup_size(1)
fn main() {
    let h = f16(bitcast<f32>(input[42])); // 1.5h
    let h2 = vec2<f16>(h, -f16(bitcast<f32>(input[44]))); // (1.5h, -3.0h)
    let h3 = vec3<f16>(h, -2.25h, 0.5h);
    let h4 = vec4<f16>(h, -2.25h, 0.5h, -0.0h);

    let f1 = frexp(h); puth(f1.fract); puti(f1.exp);
    let f2 = frexp(h2); puth(f2.fract.x); puth(f2.fract.y); puti(f2.exp.x); puti(f2.exp.y);
    let f3 = frexp(h3); puth(f3.fract.x); puth(f3.fract.z); puti(f3.exp.x); puti(f3.exp.z);
    let f4 = frexp(h4); puth(f4.fract.x); puth(f4.fract.w); puti(f4.exp.x); puti(f4.exp.w);

    let m1 = modf(h); puth(m1.fract); puth(m1.whole);
    let m2 = modf(h2); puth(m2.fract.x); puth(m2.whole.y);
    let m3 = modf(h3); puth(m3.fract.y); puth(m3.whole.y);
    let m4 = modf(h4); puth(m4.fract.z); puth(m4.whole.z);
}
