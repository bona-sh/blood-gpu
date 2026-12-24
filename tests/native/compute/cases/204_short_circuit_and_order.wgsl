@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

var<private> calls: u32;

fn note(n: u32, r: bool) -> bool {
    calls = calls * 10u + n;
    return r;
}

fn take(n: u32) -> u32 {
    calls = calls * 10u + n;
    return n;
}

@compute @workgroup_size(1)
fn main() {
    let yes = input[65] == 1u;
    put(select(0u, 1u, note(1u, !yes) && note(2u, yes)));
    put(calls);
    put(select(0u, 1u, note(3u, yes) || note(4u, yes)));
    put(calls);
    put(select(0u, 1u, (note(5u, yes) & note(6u, !yes)) | note(7u, yes)));
    put(calls);
    calls = 0u;
    var a = array<u32, 4>();
    a[take(1u)] = take(2u) + take(3u) * take(1u);
    put(a[1]);
    put(calls);
    a[take(2u)] += take(3u);
    put(a[2]);
    put(calls);
    while note(4u, calls < 100000u) && yes {}
    put(calls);
}
