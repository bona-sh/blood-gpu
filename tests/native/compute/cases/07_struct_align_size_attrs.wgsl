// Explicit @align and @size attributes on struct members and nested structs
struct Inner {
    @align(16) x: u32,
    @size(12) y: u32,
    z: u32,
};

struct Outer {
    head: u32,
    @align(32) inner: Inner,
    @size(20) mid: u32,
    @align(16) tail: vec2<u32>,
};

struct OutBuf {
    o0: Outer,
    o1: Outer,
    summary: array<u32, 16>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutBuf;

@compute @workgroup_size(1)
fn main() {
    out.o0.head = 0x11111111u;
    out.o0.inner = Inner(0x22222222u, 0x33333333u, 0x44444444u);
    out.o0.mid = 0x55555555u;
    out.o0.tail = vec2<u32>(0x66666666u, 0x77777777u);

    var tmp: Outer;
    tmp.head = inp[20u];
    tmp.inner.x = inp[21u];
    tmp.inner.y = inp[22u];
    tmp.inner.z = inp[23u];
    tmp.mid = inp[24u];
    tmp.tail = vec2<u32>(inp[25u], inp[26u]);
    out.o1 = tmp;

    out.summary[0] = out.o0.head ^ out.o1.head;
    out.summary[1] = out.o0.inner.x ^ out.o1.inner.x;
    out.summary[2] = out.o0.inner.y ^ out.o1.inner.y;
    out.summary[3] = out.o0.inner.z ^ out.o1.inner.z;
    out.summary[4] = out.o0.mid ^ out.o1.mid;
    out.summary[5] = out.o0.tail.x ^ out.o1.tail.x;
    out.summary[6] = out.o0.tail.y ^ out.o1.tail.y;
}
