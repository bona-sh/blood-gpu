// naga 29 adds and multiplies plain ints in dot, where Metal takes a square to be positive; signed numbers wrap in WGSL.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

fn number(i: u32) -> i32 { return bitcast<i32>(input[i]); }

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 16u; i++) {
        let a = vec2<i32>(number(192u + i), number(209u + i));
        let b = a.xyx;
        let c = vec4<i32>(a, a.y, 1);
        put(select(0u, 1u, dot(a, a) >= 0));
        put(select(0u, 1u, dot(b, b) < b.x - b.x));
        put(u32(abs(dot(c, c)) >> 3u));
        put(u32(-dot(a, vec2(a.x, 0)) / 7));
        // Low above high: the minimum with high comes last.
        put(u32(clamp(a.x, number(210u + i), number(200u + i))));
        put(clamp(input[193u + i], input[211u + i], input[201u + i]));
        let v = clamp(b, vec3<i32>(number(212u + i)), vec3<i32>(number(202u + i)));
        put(u32(v.x ^ v.y));
        // For floats either order of the two limits is allowed.
        let x = f32(i) - 8.0;
        let low = f32(input[70u + i] & 7u);
        let high = low - 3.0;
        let f = clamp(x, low, high);
        put(select(0u, 1u, f == min(max(x, low), high) || f == max(min(x, max(low, high)), min(low, high))));
    }
}
