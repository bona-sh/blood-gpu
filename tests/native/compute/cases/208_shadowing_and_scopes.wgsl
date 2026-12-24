@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

const v = 3u;

fn f(v: u32) -> u32 {
    var total = v;
    {
        let v = total * 2u;
        total += v;
        {
            var v = array<u32, 2>(v, v + 1u);
            v[0] += 1u;
            total += v[0] * v[1];
        }
        total += v;
    }
    for (var v = 0u; v < 2u; v++) {
        let total2 = v;
        let v = total2 + 10u;
        total += v;
    }
    return total + v;
}

@compute @workgroup_size(1)
fn main() {
    put(f(1u));
    put(f(v));
    let min = min(4u, v);
    put(min);
    let u32_ = vec2(min).y;
    put(u32_);
}
