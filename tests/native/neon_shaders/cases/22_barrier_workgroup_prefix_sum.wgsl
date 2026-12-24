// Hillis-Steele inclusive prefix sum across 64 threads using workgroupBarrier
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> buf_a: array<u32, 64>;
var<workgroup> buf_b: array<u32, 64>;

@compute @workgroup_size(64)
fn main(@builtin(local_invocation_index) lid: u32) {
    buf_a[lid] = inp[64u + lid] + 1u;
    workgroupBarrier();

    var use_a = true;
    var offset: u32 = 1u;
    while (offset < 64u) {
        if (use_a) {
            var v = buf_a[lid];
            if (lid >= offset) {
                v += buf_a[lid - offset];
            }
            buf_b[lid] = v;
        } else {
            var v = buf_b[lid];
            if (lid >= offset) {
                v += buf_b[lid - offset];
            }
            buf_a[lid] = v;
        }
        workgroupBarrier();
        use_a = !use_a;
        offset <<= 1u;
    }

    out[lid] = select(buf_b[lid], buf_a[lid], use_a);
}
