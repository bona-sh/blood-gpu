@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

struct L0 { v: array<vec2<u32>, 2> }
struct L1 { a: u32, l: array<L0, 2> }
struct L2 { l: array<L1, 2>, b: vec3<u32> }
struct L3 { c: u32, l: L2 }
struct L4 { l: array<L3, 2>, d: vec4<u32> }
struct L5 { l: array<L4, 2> }

fn make(seed: u32) -> L5 {
    var t: L5;
    var n = seed;
    for (var i = 0; i < 2; i++) {
        t.l[i].d = vec4(n);
        for (var j = 0; j < 2; j++) {
            t.l[i].l[j].c = n;
            t.l[i].l[j].l.b = vec3(n, n + 1u, n + 2u);
            for (var k = 0; k < 2; k++) {
                t.l[i].l[j].l.l[k].a = n;
                for (var m = 0; m < 2; m++) {
                    n = n * 5u + 1u;
                    t.l[i].l[j].l.l[k].l[m].v[m] = vec2(n, n ^ 0xffu);
                }
            }
        }
    }
    return t;
}

@compute @workgroup_size(1)
fn main() {
    var t = make(3u);
    let copy = t.l[1].l[0];
    t.l[0].l[1] = copy;
    t.l[0].l[1].l.l[1].l[0].v[1].y = 4242u;
    for (var i = 0; i < 2; i++) {
        for (var j = 0; j < 2; j++) {
            put(t.l[i].l[j].c);
            put(t.l[i].l[j].l.b.z);
            for (var k = 0; k < 2; k++) {
                for (var m = 0; m < 2; m++) {
                    put(t.l[i].l[j].l.l[k].l[m].v[0].x + t.l[i].l[j].l.l[k].l[m].v[1].y);
                }
            }
        }
    }
}
