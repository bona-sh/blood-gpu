// A struct is as strictly aligned as its strictest member, also when that has an @align, and so is what contains it.
struct Point { at: vec2<f32> }
struct Aligned { @align(32) point: Point }
struct Outer { head: u32, inner: Aligned, tail: u32, list: array<Aligned, 2>, last: u32 }
struct Whole { first: u32, outer: Outer, @align(64) end: u32, more: u32 }

@group(0) @binding(0) var<storage, read> inp: Whole;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Written { a: u32, b: Aligned, c: u32 }
var<workgroup> shared_copy: Written;

@compute @workgroup_size(1)
fn main() {
    out[0] = inp.first;
    out[1] = inp.outer.head;
    out[2] = bitcast<u32>(inp.outer.inner.point.at.x);
    out[3] = bitcast<u32>(inp.outer.inner.point.at.y);
    out[4] = inp.outer.tail;
    out[5] = bitcast<u32>(inp.outer.list[0].point.at.y);
    out[6] = bitcast<u32>(inp.outer.list[1].point.at.x);
    out[7] = inp.outer.last;
    out[8] = inp.end + inp.more;
    shared_copy = Written(7u, inp.outer.inner, 9u);
    let copy = shared_copy;
    out[9] = copy.a + copy.c;
    out[10] = bitcast<u32>(copy.b.point.at.y);
}
