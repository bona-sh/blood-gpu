// Switch edge cases: const-expr selectors, default-only, nested switch, side-effecting selector
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const BASE_U: u32 = 10u;
var<private> sel_calls: u32 = 0u;

fn pick_sel(v: u32) -> u32 {
    sel_calls += 1u;
    return v;
}

fn nested_switch(a: u32, b: u32) -> u32 {
    switch (pick_sel(a)) {
        case BASE_U + 0u: {
            switch (pick_sel(b)) {
                case 1u, 2u: { return 100u + b; }
                default: { return 199u; }
            }
        }
        case BASE_U + 1u, BASE_U + 2u: {
            switch (b) {
                default: { return 200u + a + b; }
            }
        }
        default: {
            return 900u + a;
        }
    }
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    out[k] = nested_switch(10u + inp[64u], inp[65u]); k++; // 10, 1
    out[k] = nested_switch(10u + inp[64u], inp[69u]); k++; // 10, 5
    out[k] = nested_switch(10u + inp[65u], inp[67u]); k++; // 11, 3
    out[k] = nested_switch(10u + inp[66u], inp[64u]); k++; // 12, 0
    out[k] = nested_switch(inp[67u], inp[65u]); k++;       // 3, 1
    out[k] = sel_calls; k++;

    // Default-only switch with side-effecting selector
    var r: u32 = 0u;
    switch (pick_sel(inp[68u])) {
        default: {
            r = 555u;
        }
    }
    out[k] = r; k++;
    out[k] = sel_calls; k++;
}
