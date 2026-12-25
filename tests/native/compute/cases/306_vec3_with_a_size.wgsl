// What follows a vec3 may start inside the room that Metal's own vec3 takes, not only right behind the numbers.
enable f16;

struct Sized { @size(14) a: vec3<f32>, b: f16, @size(28) c: vec3<u64>, d: u32, e: vec3<u32> }

@group(0) @binding(0) var<storage, read> inp: Sized;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var copy = inp;
    out[0] = bitcast<u32>(copy.a.y);
    out[1] = bitcast<u32>(vec2(copy.b, 1h));
    out[2] = u32(copy.c.z);
    out[3] = u32(copy.c.x >> 32u);
    out[4] = copy.d;
    out[5] = copy.e.x;
    out[6] = copy.e.z;
    copy.a.z = 1.5;
    copy.c.y = 77lu;
    out[7] = bitcast<u32>(copy.a.z) + u32(copy.c.y) + inp.d;
}
