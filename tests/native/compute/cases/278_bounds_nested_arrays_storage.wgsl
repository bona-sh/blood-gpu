@group(0) @binding(0) var<storage, read> input: array<array<u32, 4>>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> priv_a: array<array<u32, 3>, 2> = array(array(10u, 20u, 30u), array(40u, 50u, 60u));

@compute @workgroup_size(1)
fn main() {
    let neg = bitcast<i32>(input[0][2]); // -1
    let big = input[0][2]; // 0xffffffffu
    let oob = input[0][0] + 999u;
    output[0] = input[0][0];
    output[1] = input[oob][0];
    output[2] = input[0][oob];
    output[3] = input[neg][neg];
    output[4] = input[big][big];
    output[5] = priv_a[oob][oob];
    output[6] = priv_a[neg][neg];
    var loc = array<array<array<u32, 2>, 2>, 2>(
        array(array(1u, 2u), array(3u, 4u)),
        array(array(5u, 6u), array(7u, 8u)),
    );
    output[7] = loc[oob][oob][oob];
    output[8] = loc[neg][0][neg];
}
