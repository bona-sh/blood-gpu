@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

struct Item {
    id: u32,
    parts: array<vec2<u32>, 3>,
}

var<private> shared_items: array<Item, 3>;
var<workgroup> group_items: array<Item, 2>;

fn bump(p: ptr<function, u32>) -> u32 {
    *p += 5u;
    return *p;
}

fn fill(p: ptr<function, Item>, by: u32) {
    p.id = by;
    for (var i = 0u; i < 3u; i++) { p.parts[i] = vec2(by, i); }
}

fn total(p: ptr<private, Item>) -> u32 {
    return p.id + p.parts[0].x + p.parts[2].y;
}

@compute @workgroup_size(1)
fn main() {
    var numbers = array<u32, 4>(1u, 2u, 3u, 4u);
    for (var i = 0u; i < 4u; i++) { put(bump(&numbers[(i * 3u) % 4u])); }
    var items: array<Item, 3>;
    for (var i = 0u; i < 3u; i++) { fill(&items[2u - i], i + 10u); }
    for (var i = 0u; i < 3u; i++) {
        put(items[i].id);
        put(items[i].parts[2].x + items[i].parts[2].y);
    }
    shared_items = items;
    let second = &shared_items[1];
    second.parts[0] = vec2(77u, 78u);
    (*second).id++;
    put(total(second));
    put(total(&shared_items[2]));
    group_items[1] = shared_items[1];
    let part = &group_items[1].parts[0];
    (*part).y = 99u;
    put(group_items[1].parts[0].y);
}
