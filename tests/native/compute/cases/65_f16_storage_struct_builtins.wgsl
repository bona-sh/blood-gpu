// f16 in storage structs, arrays, and built-ins (without frexp(f16), tested separately)
enable f16;

struct HalfPack {
    a: f16,             // offset 0
    b: vec2<f16>,       // offset 4
    c: vec3<f16>,       // offset 8 (align 8, size 6)
    d: f16,             // offset 14 (packs into vec3<f16> trailing padding!)
    arr: array<f16, 4>, // offset 16 (stride 2)
};

struct OutHalf {
    hp: HalfPack,
    words: array<u32, 64>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutHalf;

@compute @workgroup_size(1)
fn main() {
    out.hp.a = 1.5h;
    out.hp.b = vec2<f16>(-2.25h, 3.5h);
    out.hp.c = vec3<f16>(4.0h, -5.0h, 6.5h);
    out.hp.d = -7.25h;
    out.hp.arr = array<f16, 4>(0.5h, 1.0h, -1.5h, 2.0h);

    let x = out.hp.b.x; // -2.25h
    let y = out.hp.b.y; // 3.5h
    let v = out.hp.c;

    var k: u32 = 0u;
    out.words[k] = bitcast<u32>(i32(f32(abs(x)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(min(x, y)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(max(x, y)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(clamp(y, -1.0h, 2.0h)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(select(x, y, inp[1] != 0u)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(dot(v, vec3<f16>(1.0h, 2.0h, -1.0h))) * 16.0)); k++;
    let cr = cross(vec3<f16>(1.0h, 2.0h, 3.0h), vec3<f16>(4.0h, 5.0h, 6.0h));
    out.words[k] = bitcast<u32>(i32(f32(cr.x) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(cr.y) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(cr.z) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(fma(2.5h, 4.0h, -3.5h)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(floor(x))); k++;
    out.words[k] = bitcast<u32>(i32(ceil(x))); k++;
    out.words[k] = bitcast<u32>(i32(round(2.5h))); k++;
    out.words[k] = bitcast<u32>(i32(trunc(x))); k++;
    out.words[k] = bitcast<u32>(i32(f32(ldexp(1.5h, 3)) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(out.hp.arr[0] + out.hp.arr[1] + out.hp.arr[2] + out.hp.arr[3]) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(out.hp.a + out.hp.d) * 16.0)); k++;
}
