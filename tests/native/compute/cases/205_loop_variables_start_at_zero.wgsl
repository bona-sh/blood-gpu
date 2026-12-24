// naga 29 zeroes a loop variable without initializer once, not in every iteration.
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

struct Bag { n: u32, list: array<vec3<u32>, 2>, m: mat2x2<f32> }

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 4u; i++) {
        var a: u32;
        var b: Bag;
        var c: array<bool, 2>;
        a += i + 1u;
        b.n += a;
        b.list[i % 2u].y += 5u;
        b.m[1].x += 1.5;
        c[1] = !c[1];
        var k = 0u;
        while k < 3u {
            var inner: vec2<i32>;
            inner.y -= 1;
            a += bitcast<u32>(inner.y) & 0xfu;
            k++;
        }
        put(a);
        put(b.n);
        put(b.list[0].y + b.list[1].y);
        put(bitcast<u32>(b.m[1].x));
        put(select(0u, 1u, c[1]));
    }
}
