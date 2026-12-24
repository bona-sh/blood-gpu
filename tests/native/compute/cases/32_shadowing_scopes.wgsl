// Lexical name shadowing across module, parameter, function, nested block, and for-loop scopes
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const X: u32 = 10u;
var<private> g_val: u32 = 100u;

fn shadow_param(g_val: u32, X: u32) -> u32 {
    var acc = g_val + X;
    {
        let g_val = acc * 2u;
        let X = g_val + 5u;
        acc += X;
    }
    return acc + g_val;
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let seed = inp[67u]; // 3

    // Read module-scope before shadowing in block
    out[k] = X; k++;
    out[k] = g_val; k++;
    out[k] = shadow_param(seed, 7u); k++;

    var v: u32 = 1000u + seed;
    out[k] = v; k++;
    {
        // Reference outer v in initializer of inner shadowing v
        var v: u32 = v + 20u;
        out[k] = v; k++;
        {
            let v: u32 = v * 3u;
            out[k] = v; k++;
        }
        v += 1u;
        out[k] = v; k++;
    }
    // Outer v must be untouched by inner shadow
    out[k] = v; k++;

    // Shadowing inside for-loop initializer and body
    var i: u32 = 777u;
    var sum: u32 = 0u;
    for (var i: u32 = 0u; i < 4u; i++) {
        let outer_loop_i = i;
        {
            let i: u32 = outer_loop_i * 10u + 1u;
            sum += i;
        }
        sum += i;
    }
    out[k] = i; k++;
    out[k] = sum; k++;
    out[k] = g_val; k++;
}
