// A vec3 that Metal has to pack, in a constant with padding and as an operand of what works on the bits of signed numbers.
struct Light { color: vec3<f32>, radius: f32, falloff: f32, at: vec4<f32> }
struct Step { by: vec3<i32>, times: i32 }

const AXIS = vec2<f32>(0.5, 0.25);
const LIGHTS = array<Light, 3>(
    Light(vec3<f32>(1.0, 2.0, 3.0), 4.0, 5.0, vec4<f32>(6.0)),
    Light(vec3<f32>(AXIS, 8.0), 9.0, 10.0, vec4<f32>(11.0)),
    Light(vec3<f32>(), 12.0, 13.0, vec4<f32>(14.0)),
);

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 3u; i++) {
        let light = LIGHTS[inp[64u + i]];
        out[i] = u32(light.color.y * 100.0 + light.radius) + u32(light.at.x);
    }
    let walk = Step(vec3<i32>(i32(inp[71]), 5, -6), 3);
    let there = walk.by * walk.times + walk.by - vec3<i32>(1);
    out[3] = u32(there.x);
    out[4] = u32(there.y);
    out[5] = u32(there.z);
    out[6] = bitcast<vec3<u32>>(walk.by).z;
}
