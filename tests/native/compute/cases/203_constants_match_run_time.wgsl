// naga 29 has none of mix, smoothstep, reflect and others for constants of abstract type.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: f32) {
    output[next] = bitcast<u32>(v);
    next++;
}

fn both(a: f32, b: f32) {
    put(a);
    put(b);
}

@compute @workgroup_size(1)
fn main() {
    let one = number(34u);
    let half = number(38u);
    let minus = number(43u);
    both(mix(1.0, 3.0, 0.5), mix(one, 3.0 * one, half));
    both(step(0.5, 0.5), step(half, half));
    both(sign(-1.5), sign(minus));
    both(trunc(-1.5), trunc(minus));
    both(round(2.5), round(half * 5.0));
    both(round(-1.5), round(minus));
    both(fract(-1.5), fract(minus));
    both(saturate(1.5), saturate(-minus));
    both(smoothstep(0.0, 2.0, 0.5), smoothstep(0.0, one * 2.0, half));
    both(fma(1.0, 0.5, -1.5), fma(one, half, minus));
    both(-1.5 % 1.0, minus % one);
    both(ldexp(0.5, 5), ldexp(half, i32(input[69])));
    both(faceForward(vec2(1.0, 0.5), vec2(1.0), vec2(1.0)).x, faceForward(vec2(one, half), vec2(one), vec2(one)).x);
    both(reflect(vec2(1.0, 0.5), vec2(0.0, 1.0)).y, reflect(vec2(one, half), vec2(0.0, one)).y);
    both(cross(vec3(1.0, 0.5, -1.5), vec3(0.5, 1.0, 1.0)).z, cross(vec3(one, half, minus), vec3(half, one, one)).z);
    both(quantizeToF16(0.1), quantizeToF16(number(34u) * 0.1));
    both(unpack2x16float(0x3c00b800u).x, unpack2x16float(input[65] * 0x3c00b800u).x);
    both(unpack4x8snorm(0x80ff7f01u).w, unpack4x8snorm(input[65] * 0x80ff7f01u).w);
}
