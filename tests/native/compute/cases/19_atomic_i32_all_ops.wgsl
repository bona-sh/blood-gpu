// All i32 atomic operations on storage buffer, including signed min/max and wraparound
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<atomic<i32>>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    atomicStore(&out[500], -50);
    atomicStore(&out[k], atomicLoad(&out[500])); k++;

    atomicStore(&out[k], atomicAdd(&out[500], 20)); k++;
    atomicStore(&out[k], atomicLoad(&out[500])); k++;
    atomicStore(&out[k], atomicSub(&out[500], -100)); k++;
    atomicStore(&out[k], atomicLoad(&out[500])); k++;

    // Signed atomicMin / atomicMax with negative numbers and INT_MIN / INT_MAX
    atomicStore(&out[501], -10);
    atomicStore(&out[k], atomicMax(&out[501], 5)); k++;
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMax(&out[501], bitcast<i32>(inp[3]))); k++; // INT_MIN < 5
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMin(&out[501], -1000)); k++;
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMin(&out[501], bitcast<i32>(inp[3]))); k++; // INT_MIN
    atomicStore(&out[k], atomicLoad(&out[501])); k++;
    atomicStore(&out[k], atomicMax(&out[501], bitcast<i32>(inp[4]))); k++; // INT_MAX
    atomicStore(&out[k], atomicLoad(&out[501])); k++;

    // Signed bitwise atomics and exchange
    atomicStore(&out[502], -1);
    atomicStore(&out[k], atomicAnd(&out[502], 0x00ff00ff)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicOr(&out[502], bitcast<i32>(0x80000000u))); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicXor(&out[502], -1)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
    atomicStore(&out[k], atomicExchange(&out[502], -12345)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;

    // Signed CAS
    let f = atomicCompareExchangeWeak(&out[502], 12345, 7);
    atomicStore(&out[k], f.old_value); k++;
    atomicStore(&out[k], select(0, 1, f.exchanged)); k++;

    let s = atomicCompareExchangeWeak(&out[502], -12345, -777);
    atomicStore(&out[k], s.old_value); k++;
    atomicStore(&out[k], select(0, 1, s.exchanged)); k++;
    atomicStore(&out[k], atomicLoad(&out[502])); k++;
}
