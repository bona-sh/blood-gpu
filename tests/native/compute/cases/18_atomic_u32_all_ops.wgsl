// All u32 atomic operations on storage buffer
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<atomic<u32>>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    // Use slot 500 as target atomic cell
    atomicStore(&out[500], 100u);
    atomicStore(&out[k], atomicLoad(&out[500])); k++;

    // atomicAdd, atomicSub (including wraparound)
    atomicStore(&out[k], atomicAdd(&out[500], 25u)); k++;
    atomicStore(&out[k], atomicLoad(&out[500])); k++;
    atomicStore(&out[k], atomicSub(&out[500], 200u)); k++;
    atomicStore(&out[k], atomicLoad(&out[500])); k++;

    // atomicMax, atomicMin (unsigned!)
    atomicStore(&out[501], 0x7fffffffu);
    atomicStore(&out[k], atomicMax(&out[501], inp[3])); k++; // 0x80000000 > 0x7fffffff unsigned!
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMin(&out[501], inp[2])); k++; // 0xffffffff > 0x80000000
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMin(&out[501], 50u)); k++;
    atomicStore(&out[k], atomicLoad(&out[501])); k++;

    // atomicAnd, atomicOr, atomicXor, atomicExchange
    atomicStore(&out[502], 0x12345678u);
    atomicStore(&out[k], atomicAnd(&out[502], 0x0f0f0f0fu)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicOr(&out[502], 0xa000000au)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicXor(&out[502], 0xffffffffu)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicExchange(&out[502], 0xdeadbeefu)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;

    // atomicCompareExchangeWeak: fail then succeed
    let r_fail = atomicCompareExchangeWeak(&out[502], 0x11111111u, 0x22222222u);
    atomicStore(&out[k], r_fail.old_value); k++;
    atomicStore(&out[k], select(0u, 1u, r_fail.exchanged)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;

    let r_ok = atomicCompareExchangeWeak(&out[502], 0xdeadbeefu, 0xcafebabeu);
    atomicStore(&out[k], r_ok.old_value); k++;
    atomicStore(&out[k], select(0u, 1u, r_ok.exchanged)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
}
