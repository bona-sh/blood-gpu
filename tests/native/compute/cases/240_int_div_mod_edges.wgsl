@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    let imin = bitcast<i32>(input[3]);
    let neg1 = bitcast<i32>(input[2]);
    let zero = bitcast<i32>(input[0]);
    let seven = bitcast<i32>(input[8]);
    let neg3 = bitcast<i32>(input[17]);
    puti(imin / neg1);
    puti(imin % neg1);
    puti(imin / zero);
    puti(imin % zero);
    puti(seven / zero);
    puti(seven % zero);
    puti(seven / neg3);
    puti(seven % neg3);
    puti((-seven) / neg3);
    puti((-seven) % neg3);
    let v = vec2<i32>(imin, seven) / vec2<i32>(neg1, zero);
    let w = vec2<i32>(imin, seven) % vec2<i32>(neg1, zero);
    puti(v.x); puti(v.y); puti(w.x); puti(w.y);
    put(input[20] / input[0]);
    put(input[20] % input[0]);
}
