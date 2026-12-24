// naga 29 has no modf, frexp or determinant in constants.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: f32) {
    output[next] = bitcast<u32>(v);
    next++;
}

const whole = modf(3.75).whole;
const parts = frexp(vec2(-6.0, 0.375));

@compute @workgroup_size(1)
fn main() {
    let minus = number(43u);
    put(determinant(mat2x2(1.0, 0.5, -1.5, 1.0)));
    put(whole);
    put(parts.fract.x);
    put(f32(parts.exp.y));
    put(modf(-1.5).fract);
    put(modf(minus).fract);
    put(frexp(-1.5).fract);
    put(frexp(minus).fract);
    put(f32(frexp(-1.5).exp));
    put(f32(frexp(minus).exp));
    var r = modf(2.25);
    put(r.fract + r.whole);
    r = modf(minus);
    put(r.whole);
    r = modf(0.5);
    put(r.fract);
}
