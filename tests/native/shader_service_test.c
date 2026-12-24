/* Checks the shader compiler library without a GPU: reflection, overrides, errors, handles, threads,
 * and that every shader given compiles with Apple's compiler.
 *   clang -O2 tests/native/shader_service_test.c -o service_test
 *   ./service_test LIBRARY OUT_DIR SHADER.wgsl...
 * With --time, prints how long each shader takes instead. */
#include "common/bgn.h"
#include "../../pkg/wgpu_native/csrc/bgn_shader_stack.h"
#include <stdatomic.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int failures, checks;
#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc(n + 1);
    s[fread(s, 1, n, f)] = 0;
    fclose(f);
    return s;
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static const BgnGlobal *global(const BgnModule *m, const char *name) {
    for (uint32_t i = 0; i < m->global_count; i++)
        if (m->globals[i].name_len == strlen(name) && !memcmp(m->strings + m->globals[i].name_off, name, strlen(name))) return &m->globals[i];
    printf("FAIL no global %s\n", name);
    exit(1);
}

static const BgnEntry *entry(const BgnModule *m, const char *name) {
    for (uint32_t i = 0; i < m->entry_count; i++)
        if (m->entries[i].name_len == strlen(name) && !memcmp(m->strings + m->entries[i].name_off, name, strlen(name))) return &m->entries[i];
    printf("FAIL no entry point %s\n", name);
    exit(1);
}

static void check_global(const BgnModule *m, const char *name, BgnGlobal want) {
    BgnGlobal got = *global(m, name);
    want.name_off = got.name_off;
    want.name_len = got.name_len;
    const uint32_t *g = (const uint32_t *)&got, *w = (const uint32_t *)&want;
    for (uint32_t i = 2; i < sizeof got / 4; i++) CHECK(g[i] == w[i], "%s: word %u is %u, not %u", name, i, g[i], w[i]);
}

static bool uses(const BgnModule *m, const char *ep, const char *name) {
    const BgnEntry *e = entry(m, ep);
    for (uint32_t i = 0; i < e->use_count; i++) if (&m->globals[m->uses[e->first_use + i]] == global(m, name)) return true;
    return false;
}

static void reflection(void) {
    BgnModule m = bgn_wgsl(
        "enable dual_source_blending;\n"
        "struct Light { position: vec3<f32>, radius: f32 }\n"
        "struct Lights { count: u32, items: array<Light> }\n"
        "@group(0) @binding(0) var<uniform> camera: mat4x4<f32>;\n"
        "@group(0) @binding(1) var<storage> lights: Lights;\n"
        "@group(0) @binding(2) var<storage, read_write> hits: array<atomic<u32>, 4>;\n"
        "@group(1) @binding(0) var color: texture_2d<f32>;\n"
        "@group(1) @binding(1) var loaded: texture_2d<f32>;\n"
        "@group(1) @binding(2) var shadow: texture_depth_cube_array;\n"
        "@group(1) @binding(3) var ms: texture_multisampled_2d<i32>;\n"
        "@group(1) @binding(4) var smooth_sampler: sampler;\n"
        "@group(1) @binding(5) var compare: sampler_comparison;\n"
        "@group(1) @binding(6) var image: texture_storage_3d<rgba16float, write>;\n"
        "@group(1) @binding(7) var counter: texture_storage_2d<r32uint, read_write>;\n"
        "@group(1) @binding(8) var source: texture_storage_2d_array<bgra8unorm, read>;\n"
        "struct Push { a: vec2<f32>, b: u32 }\n"
        "var<immediate> push: Push;\n"
        "@group(3) @binding(9) var<uniform> never: vec4<f32>;\n"
        "fn through(t: texture_2d<f32>, s: sampler, uv: vec2<f32>) -> vec4<f32> { return textureSample(t, s, uv); }\n"
        "fn deeper(uv: vec2<f32>) -> vec4<f32> { return through(color, smooth_sampler, uv); }\n"
        "struct V { @builtin(position) p: vec4<f32>, @location(1) uv: vec2<f32>, @location(4) @interpolate(flat) id: vec3<i32>, @location(2) @interpolate(linear, sample) l: f32 }\n"
        "@vertex fn vs(@location(3) q: vec3<f32>, @location(0) joints: vec4<u32>, @builtin(vertex_index) i: u32) -> V {\n"
        "  return V(camera * vec4<f32>(q, f32(joints.x + i)), q.xy, vec3<i32>(1), lights.items[i].radius);\n"
        "}\n"
        "struct F { @location(0) @blend_src(0) a: vec4<f32>, @location(0) @blend_src(1) b: vec4<f32>, @builtin(frag_depth) d: f32, @builtin(sample_mask) m: u32 }\n"
        "@fragment fn fs(v: V) -> F {\n"
        "  let c = deeper(v.uv) + textureLoad(loaded, vec2<i32>(v.uv), 0) + vec4<f32>(f32(push.b)) + f32(textureLoad(ms, vec2<i32>(0), 0).x);\n"
        "  let s = textureSampleCompare(shadow, compare, vec3<f32>(v.uv, 1.0), 0, 0.5);\n"
        "  return F(c, c, s, 1u);\n"
        "}\n"
        "@compute @workgroup_size(4, 2, 3) fn cs() {\n"
        "  atomicAdd(&hits[0], textureLoad(counter, vec2<i32>(0)).x);\n"
        "  textureStore(image, vec3<i32>(0), textureLoad(source, vec2<i32>(0), 0));\n"
        "}\n");
    CHECK(m.ok, "%s", m.error);
    if (!m.ok) return;
    check_global(&m, "camera", (BgnGlobal){.group = 0, .binding = 0, .kind = BGN_KIND_UNIFORM, .min_size = 64});
    check_global(&m, "lights", (BgnGlobal){.group = 0, .binding = 1, .kind = BGN_KIND_STORAGE_READ, .min_size = 32, .has_runtime_array = 1});
    check_global(&m, "hits", (BgnGlobal){.group = 0, .binding = 2, .kind = BGN_KIND_STORAGE_READ_WRITE, .min_size = 16});
    check_global(&m, "color", (BgnGlobal){.group = 1, .binding = 0, .kind = BGN_KIND_TEXTURE, .view_dimension = 2, .sample_type = 2, .flags = BGN_GLOBAL_SAMPLED_WITH_FILTERING});
    check_global(&m, "loaded", (BgnGlobal){.group = 1, .binding = 1, .kind = BGN_KIND_TEXTURE, .view_dimension = 2, .sample_type = 2});
    check_global(&m, "shadow", (BgnGlobal){.group = 1, .binding = 2, .kind = BGN_KIND_TEXTURE, .view_dimension = 5, .sample_type = 4, .flags = BGN_GLOBAL_SAMPLED_WITH_FILTERING});
    check_global(&m, "ms", (BgnGlobal){.group = 1, .binding = 3, .kind = BGN_KIND_TEXTURE, .view_dimension = 2, .sample_type = 5, .multisampled = 1});
    check_global(&m, "smooth_sampler", (BgnGlobal){.group = 1, .binding = 4, .kind = BGN_KIND_SAMPLER});
    check_global(&m, "compare", (BgnGlobal){.group = 1, .binding = 5, .kind = BGN_KIND_COMPARISON_SAMPLER});
    check_global(&m, "image", (BgnGlobal){.group = 1, .binding = 6, .kind = BGN_KIND_STORAGE_TEXTURE, .view_dimension = 6, .storage_format = 0x28, .storage_access = 2});
    check_global(&m, "counter", (BgnGlobal){.group = 1, .binding = 7, .kind = BGN_KIND_STORAGE_TEXTURE, .view_dimension = 2, .storage_format = 0x0f, .storage_access = 4});
    check_global(&m, "source", (BgnGlobal){.group = 1, .binding = 8, .kind = BGN_KIND_STORAGE_TEXTURE, .view_dimension = 3, .storage_format = 0x1b, .storage_access = 3});
    check_global(&m, "push", (BgnGlobal){.group = 0xffffffffu, .binding = 0xffffffffu, .kind = BGN_KIND_IMMEDIATES, .min_size = 16});
    CHECK(uses(&m, "fs", "color") && uses(&m, "fs", "smooth_sampler") && uses(&m, "fs", "push"), "fs misses a global it uses through a call");
    CHECK(!uses(&m, "vs", "color") && uses(&m, "vs", "lights") && !uses(&m, "fs", "never") && !uses(&m, "cs", "lights"), "an entry point lists a global it doesn't use");
    const BgnEntry *vs = entry(&m, "vs"), *fs = entry(&m, "fs"), *cs = entry(&m, "cs");
    CHECK(cs->workgroup[0] == 4 && cs->workgroup[1] == 2 && cs->workgroup[2] == 3 && cs->stage == BGN_STAGE_COMPUTE, "workgroup size");
    CHECK(fs->flags == (BGN_ENTRY_WRITES_DEPTH | BGN_ENTRY_WRITES_SAMPLE_MASK | BGN_ENTRY_USES_IMMEDIATES) && vs->flags == 0, "entry flags %u %u", fs->flags, vs->flags);
    const BgnIo want[] = {
        {0, 3, 3, 3, 0, 0, ~0u}, {0, 0, 2, 4, 2, 0, ~0u}, {1, 1, 3, 2, 0, 0, ~0u}, {1, 4, 1, 3, 2, 0, ~0u}, {1, 2, 3, 1, 1, 2, ~0u},
        {0, 1, 3, 2, 0, 0, ~0u}, {0, 4, 1, 3, 2, 0, ~0u}, {0, 2, 3, 1, 1, 2, ~0u}, {1, 0, 3, 4, 0, 0, 0}, {1, 0, 3, 4, 0, 0, 1},
    };
    CHECK(vs->first_io == 0 && vs->io_count == 5 && fs->first_io == 5 && fs->io_count == 5 && m.io_count == 10, "io ranges");
    for (uint32_t i = 0; i < 10 && i < m.io_count; i++) CHECK(!memcmp(&m.ios[i], &want[i], sizeof(BgnIo)), "io %u: %u loc %u scalar %u x%u interp %u sampling %u blend %u", i,
        m.ios[i].is_output, m.ios[i].location, m.ios[i].scalar, m.ios[i].components, m.ios[i].interpolation, m.ios[i].sampling, m.ios[i].blend_src);
    bgn_module_free(&m);
}

static void expect_error(const char *wgsl, const char *part) {
    BgnModule m = bgn_wgsl(wgsl);
    CHECK(!m.ok && strstr(m.error, part), "expected an error with \"%s\", got: %s", part, m.ok ? "success" : m.error);
    CHECK(m.handle != 0, "an error must still have a handle");
    bgn_module_free(&m);
}

static void errors(void) {
    expect_error("fn main() {\n    let x = missing;\n}\n", "wgsl:2:13");
    expect_error("fn main() { let x: u32 = 1.5; }", "wgsl:1:");
    expect_error("this is not a shader", "Shader parsing error: ");
    expect_error("@vertex fn vs() -> @location(0) vec4<f32> {\n return vec4<f32>();\n}\n", "Vertex shaders must return a `@builtin(position)` output value");
    expect_error("override a: u32 = 1.5;\n@compute @workgroup_size(a) fn main() {}\n", "wgsl:1:");
    BgnModule m = bgn_module_from(BGN_SRC_SPIRV, 0, "junk", 4);
    CHECK(!m.ok, "junk SPIR-V compiled");
    bgn_module_free(&m);
    m = bgn_module_from(9, 0, "x", 1);
    CHECK(!m.ok, "unknown source kind compiled");
    bgn_module_free(&m);
    m = bgn_module_from(BGN_SRC_WGSL, 0, "\xff\xfe", 2);
    CHECK(!m.ok && strstr(m.error, "UTF-8"), "invalid UTF-8: %s", m.error);
    bgn_module_free(&m);
    m = bgn_wgsl("");
    CHECK(m.ok && m.entry_count == 0, "an empty module is valid");
    bgn_module_free(&m);
}

static void expect_translate_error(const BgnModule *m, const char *ep, const BgnConst *c, uint32_t n, const char *part) {
    BgnMsl r = bgn_msl(m, ep, BGN_STAGE_COMPUTE, 7, c, n);
    CHECK(!r.ok && strstr(r.text, part), "expected an error with \"%s\", got: %.200s", part, r.text);
    bgn_msl_free(&r);
}

static void overrides(void) {
    BgnModule m = bgn_wgsl(
        "@id(7) override size: u32 = 4;\n"
        "override ratio: f32;\n"
        "override on = true;\n"
        "override signed_value: i32 = -1;\n"
        "var<workgroup> cells: array<vec3<f32>, size>;\n"
        "@group(0) @binding(0) var<storage, read_write> out: array<f32>;\n"
        "@compute @workgroup_size(size, 2) fn main() { out[0] = ratio + cells[1].x; if on { out[1] = f32(signed_value); } }\n"
        "@compute @workgroup_size(1) fn simple() { out[0] = 1.0; }\n");
    CHECK(m.ok, "%s", m.error);
    if (!m.ok) return;
    CHECK(m.override_count == 4, "%u overrides", m.override_count);
    const uint32_t want[4][3] = {{7, 2, 1}, {~0u, 3, 0}, {~0u, 0, 1}, {~0u, 1, 1}};
    for (uint32_t i = 0; i < 4 && i < m.override_count; i++)
        CHECK(m.overrides[i].id == want[i][0] && m.overrides[i].type == want[i][1] && m.overrides[i].has_default == want[i][2], "override %u: id %u type %u default %u", i, m.overrides[i].id, m.overrides[i].type, m.overrides[i].has_default);
    CHECK(entry(&m, "main")->workgroup[0] == 0 && entry(&m, "main")->workgroup[1] == 2, "an overridden workgroup size is reported as 0");
    BgnMsl r = bgn_msl(&m, "simple", BGN_STAGE_COMPUTE, 7, NULL, 0);
    CHECK(r.ok, "an override the entry point doesn't use needs no value: %s", r.text);
    bgn_msl_free(&r);
    const BgnConst good[] = {{"ratio", 1}, {"7", 5}};
    r = bgn_msl(&m, "main", BGN_STAGE_COMPUTE, 7, good, 2);
    CHECK(r.ok, "%s", r.text);
    if (r.ok) {
        CHECK(r.workgroup[0] == 5 && r.workgroup[1] == 2 && r.workgroup[2] == 1, "workgroup size %u %u %u", r.workgroup[0], r.workgroup[1], r.workgroup[2]);
        CHECK(r.threadgroup_count == 1 && r.threadgroup[0] == 80, "threadgroup memory");
        CHECK(r.size_count == 1 && r.sizes[0] == 0 && r.sizes[1] == 0 && r.flags == BGN_OUT_NEEDS_SIZES, "sizes");
    }
    bgn_msl_free(&r);
    expect_translate_error(&m, "main", NULL, 0, "Missing value for pipeline-overridable constant with identifier string: 'ratio'");
    expect_translate_error(&m, "main", (BgnConst[]){{"ratio", 1}, {"nope", 1}}, 2, "pipeline-overridable constant 'nope' not found in the shader");
    expect_translate_error(&m, "main", (BgnConst[]){{"ratio", 1}, {"size", 1}}, 2, "pipeline-overridable constant 'size' not found in the shader");
    expect_translate_error(&m, "main", (BgnConst[]){{"ratio", 1}, {"7", -1}}, 2, "Source f64 value doesn't fit in destination");
    expect_translate_error(&m, "main", (BgnConst[]){{"ratio", 1.0 / 0.0}}, 1, "Source f64 value needs to be finite");
    expect_translate_error(&m, "main", (BgnConst[]){{"ratio", 1}, {"7", 0}}, 2, "");
    expect_translate_error(&m, "absent", NULL, 0, "Unable to find entry point 'absent'");
    bgn_module_free(&m);
}

static void handles(void) {
    BgnModule m = bgn_wgsl("@compute @workgroup_size(1) fn main() {}");
    uint64_t h = m.handle;
    bgn_module_free(&m);
    const uint64_t bad[] = {0, h, h + 1, 1, 0xdeadbeef, UINT64_MAX};
    for (uint32_t i = 0; i < sizeof bad / 8; i++) {
        uint32_t req[7] = {2};
        CHECK(bgn.ok(bad[i]) == 0 && bgn.text_len(bad[i]) == 0 && bgn.words_len(bad[i]) == 0, "stale handle %u looks alive", i);
        uint8_t c;
        CHECK(bgn.text_copy(bad[i], &c, 1) == 0, "stale handle copied text");
        bgn.release(bad[i]);
        uint64_t t = bgn.translate(bad[i], (const uint8_t *)"main", 4, req, 7, NULL, 0);
        CHECK(t && !bgn.ok(t) && bgn.text_len(t) > 0, "translating a stale module gave no message");
        bgn.release(t);
    }
    /* A malformed request is an error, not a crash. */
    m = bgn_wgsl("@compute @workgroup_size(1) fn main() {}");
    const uint32_t reqs[][8] = {{2, 7, 0x301, ~0u, ~0u, 1, 0}, {9, 7, 0x301, ~0u, ~0u, 0, 0}, {2, 7, 0x301, 999, ~0u, 0, 0}, {2, 7, 0x301, ~0u, ~0u, ~0u, ~0u}, {2, 32, 0x301, ~0u, ~0u, 0, 0}};
    for (uint32_t i = 0; i < 5; i++) for (size_t n = 0; n <= 7; n++) {
        uint64_t t = bgn.translate(m.handle, (const uint8_t *)"main", 4, reqs[i], n, NULL, 0);
        CHECK(t && !bgn.ok(t) && bgn.text_len(t) > 0, "bad request %u of %zu words", i, n);
        bgn.release(t);
    }
    bgn_module_free(&m);
}

/* Threads share one module, translate it with their own values, and make and drop modules of their own. */
enum { THREADS = 12, ROUNDS = 150 };
static BgnModule shared_module;
static char *expected[4];

static void *thread_main(void *arg) {
    uintptr_t id = (uintptr_t)arg, bad = 0;
    if (bgn.thread_enter() != 0) return (void *)1;
    for (uint32_t i = 0; i < ROUNDS; i++) {
        uint32_t which = (id + i) % 4;
        BgnConst c = {"n", which + 1};
        BgnMsl r = bgn_msl(&shared_module, "main", BGN_STAGE_COMPUTE, 7, &c, 1);
        bad += !r.ok || strcmp(r.text, expected[which]) || r.workgroup[0] != which + 1;
        bgn_msl_free(&r);
        char src[160];
        snprintf(src, sizeof src, "@group(0) @binding(%lu) var<storage, read_write> o: array<u32>;\n@compute @workgroup_size(%u) fn e() { o[0] = %uu; }", id, i % 7 + 1, i);
        BgnModule m = bgn_wgsl(src);
        bad += !m.ok || m.globals[0].binding != id || m.entries[0].workgroup[0] != i % 7 + 1;
        bgn_module_free(&m);
        m = bgn_wgsl("fn broken( {}");
        bad += m.ok || !strstr(m.error, "wgsl:1:");
        bgn_module_free(&m);
    }
    bgn.thread_leave();
    return (void *)bad;
}

static void threads(void) {
    shared_module = bgn_wgsl(
        "override n: u32;\n@group(0) @binding(0) var<storage, read_write> o: array<u32>;\nvar<workgroup> w: array<u32, n>;\n"
        "@compute @workgroup_size(n) fn main(@builtin(local_invocation_index) i: u32) { w[i] = i; workgroupBarrier(); o[i] = w[n - 1u - i]; }\n");
    CHECK(shared_module.ok, "%s", shared_module.error);
    for (uint32_t i = 0; i < 4; i++) {
        BgnConst c = {"n", i + 1};
        BgnMsl r = bgn_msl(&shared_module, "main", BGN_STAGE_COMPUTE, 7, &c, 1);
        CHECK(r.ok, "%s", r.text);
        expected[i] = strdup(r.text);
        bgn_msl_free(&r);
    }
    pthread_t t[THREADS];
    double start = now_ms();
    for (uintptr_t i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, thread_main, (void *)i);
    for (uint32_t i = 0; i < THREADS; i++) {
        void *bad;
        pthread_join(t[i], &bad);
        CHECK(bad == NULL, "thread %u had %lu wrong results", i, (unsigned long)bad);
    }
    printf("threads: %d x %d rounds in %.0f ms\n", THREADS, ROUNDS, now_ms() - start);
    for (uint32_t i = 0; i < 4; i++) free(expected[i]);
    bgn_module_free(&shared_module);
}

/* Threads use modules that others are releasing. Each call sees the whole module or a stale handle. */
static _Atomic uint64_t slots[4];

static void *race_main(void *arg) {
    uint32_t seed = (uint32_t)(uintptr_t)arg + 1;
    uintptr_t bad = bgn.thread_enter() < 0;
    const char *src = "@compute @workgroup_size(9) fn e() {}";
    for (uint32_t i = 0; i < 2000; i++) {
        seed = seed * 1664525 + 1013904223;
        _Atomic uint64_t *slot = &slots[seed >> 30];
        if (seed & 0x10000) {
            uint64_t old = atomic_exchange(slot, bgn.module_create(BGN_SRC_WGSL, 0, ~0ull, (const uint8_t *)src, strlen(src)));
            bgn.release(old);
            bgn.release(old);
            bad += bgn.ok(old);
            continue;
        }
        uint64_t h = atomic_load(slot);
        const uint32_t req[7] = {2, 7, 0x301, ~0u, ~0u, 0, 0};
        uint64_t t = bgn.translate(h, (const uint8_t *)"e", 1, req, 7, NULL, 0);
        char *text = bgn_text(t);
        uint32_t words[8] = {0};
        bgn.words_copy(t, words, 8);
        if (bgn.ok(t)) bad += !strstr(text, "kernel void e_(") && !strstr(text, "kernel void e(") ? 1 : words[1] != 9;
        else bad += strcmp(text, "The shader module handle is invalid or was released") != 0;
        free(text);
        bgn.release(t);
    }
    bgn.thread_leave();
    return (void *)bad;
}

static void racing_handles(void) {
    pthread_t t[THREADS];
    for (uintptr_t i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, race_main, (void *)i);
    for (uint32_t i = 0; i < THREADS; i++) {
        void *bad;
        pthread_join(t[i], &bad);
        CHECK(bad == NULL, "racing thread %u had %lu wrong results", i, (unsigned long)bad);
    }
    for (uint32_t i = 0; i < 4; i++) bgn.release(slots[i]);
}

/* bgn_shader_stack.h calls the library directly; here it was opened by name. */
uint64_t bgn_module_create(uint32_t kind, uint32_t stage, uint64_t caps, const uint8_t *src, size_t n) { return bgn.module_create(kind, stage, caps, src, n); }
uint64_t bgn_translate(uint64_t m, const uint8_t *e, size_t en, const uint32_t *r, size_t rn, const uint8_t *s, size_t sn) { return bgn.translate(m, e, en, r, rn, s, sn); }
int32_t blood_thread_enter(void) { return bgn.thread_enter(); }
void blood_thread_leave(void) { bgn.thread_leave(); }

/* Returns the number of failures: a deep shader compiles on this thread's 512 KB, a deeper one is refused. */
static void *deep_thread(void *arg) {
    (void)arg;
    uintptr_t bad = bgn.thread_enter() < 0;
    for (uint32_t levels = 900; levels < 200000; levels *= 200) {
        const char *head = "@compute @workgroup_size(1) fn main() { var a = 1.0; a = a", *tail = "; }";
        char *src = malloc(strlen(head) + 2 * levels + strlen(tail) + 1), *p = stpcpy(src, head);
        for (uint32_t i = 0; i < levels; i++) p = stpcpy(p, "+a");
        strcpy(p, tail);
        uint64_t m = bgn_module_create_deep(BGN_SRC_WGSL, 0, ~0ull, (const uint8_t *)src, strlen(src));
        const uint32_t req[7] = {2, 7, 0x301, ~0u, ~0u, 0, 0};
        uint64_t t = bgn_translate_deep(m, (const uint8_t *)"main", 4, req, 7, NULL, 0);
        bad += bgn.ok(m) != (levels == 900);
        bad += bgn.ok(t) != (levels == 900);
        bgn.release(t);
        bgn.release(m);
        free(src);
    }
    bgn.thread_leave();
    return (void *)bad;
}

static void deep_shaders(void) {
    pthread_t t;
    void *bad;
    pthread_create(&t, NULL, deep_thread, NULL);
    pthread_join(t, &bad);
    CHECK(bad == NULL, "deep shaders on a small stack: %lu wrong results", (unsigned long)bad);
}

/* Give overrides without a default the value 1. */
static uint32_t default_constants(const BgnModule *m, BgnConst *c, char (*names)[64]) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < m->override_count && n < 32; i++) {
        const BgnOverride *o = &m->overrides[i];
        if (o->has_default) continue;
        if (o->id != ~0u) snprintf(names[n], 64, "%u", o->id);
        else snprintf(names[n], 64, "%.*s", (int)o->name_len, m->strings + o->name_off);
        c[n] = (BgnConst){names[n], 1};
        n++;
    }
    return n;
}

static int compile_metal(char *const *paths, int count) {
    int bad = 0, running = 0;
    pid_t pids[count];
    for (int i = 0; i < count; i++) {
        while (running >= 4) { int s; wait(&s); running--; bad += s != 0; }
        if (!(pids[i] = fork())) {
            execlp("xcrun", "xcrun", "metal", "-std=metal3.1", "-w", "-c", paths[i], "-o", "/dev/null", NULL);
            _exit(127);
        }
        running++;
    }
    while (running-- > 0) { int s; wait(&s); bad += s != 0; }
    return bad;
}

static void shaders(const char *out_dir, char **paths, int count) {
    char *metal[4096];
    int n = 0;
    for (int i = 0; i < count; i++) {
        char *src = read_file(paths[i]);
        const char *base = strrchr(paths[i], '/') ? strrchr(paths[i], '/') + 1 : paths[i];
        BgnModule m = bgn_wgsl(src);
        CHECK(m.ok, "%s: %s", paths[i], m.error);
        BgnConst constants[32];
        char names[32][64];
        uint32_t constant_count = m.ok ? default_constants(&m, constants, names) : 0;
        for (uint32_t e = 0; e < m.entry_count; e++) for (uint32_t flags = 0; flags <= 7; flags += 7) {
            char ep[128], path[1024];
            snprintf(ep, sizeof ep, "%.*s", (int)m.entries[e].name_len, m.strings + m.entries[e].name_off);
            uint32_t f = flags | (m.entries[e].stage == BGN_STAGE_VERTEX && flags ? BGN_TRANSLATE_POINT_SIZE : 0);
            BgnMsl r = bgn_msl(&m, ep, m.entries[e].stage, f, constants, constant_count);
            CHECK(r.ok, "%s %s: %s", paths[i], ep, r.text);
            if (r.ok && n < 4096) {
                snprintf(path, sizeof path, "%s/%s.%s.%u.metal", out_dir, base, ep, flags);
                FILE *o = fopen(path, "wb");
                if (!o) { perror(path); exit(2); }
                fputs(r.text, o);
                fclose(o);
                metal[n++] = strdup(path);
            }
            bgn_msl_free(&r);
        }
        bgn_module_free(&m);
        free(src);
    }
    int bad = compile_metal(metal, n);
    CHECK(bad == 0, "%d of %d Metal files don't compile", bad, n);
    printf("shaders: %d files, %d Metal translations compiled by xcrun metal\n", count, n);
    for (int i = 0; i < n; i++) free(metal[i]);
}

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void timing(char **paths, int count) {
    enum { N = 41 };
    for (int i = 0; i < count; i++) {
        char *src = read_file(paths[i]);
        int lines = 0;
        for (const char *p = src; *p; p++) lines += *p == '\n';
        double create[N], translate[N];
        uint32_t entries = 0;
        for (int k = 0; k < N; k++) {
            double t0 = now_ms();
            BgnModule m = bgn_wgsl(src);
            double t1 = now_ms();
            BgnConst constants[32];
            char names[32][64];
            uint32_t constant_count = m.ok ? default_constants(&m, constants, names) : 0;
            entries = m.entry_count;
            double t2 = now_ms();
            for (uint32_t e = 0; e < m.entry_count; e++) {
                char ep[128];
                snprintf(ep, sizeof ep, "%.*s", (int)m.entries[e].name_len, m.strings + m.entries[e].name_off);
                BgnMsl r = bgn_msl(&m, ep, m.entries[e].stage, 7, constants, constant_count);
                bgn_msl_free(&r);
            }
            create[k] = t1 - t0;
            translate[k] = now_ms() - t2;
            bgn_module_free(&m);
        }
        qsort(create, N, sizeof(double), compare_double);
        qsort(translate, N, sizeof(double), compare_double);
        printf("%s: %d lines, module %.3f ms, translate %.3f ms for %u entry points (medians of %d)\n", paths[i], lines, create[N / 2], translate[N / 2], entries, N);
        free(src);
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s LIBRARY OUT_DIR|--time SHADER.wgsl...\n", argv[0]); return 2; }
    bgn_load(argv[1]);
    if (!strcmp(argv[2], "--time")) { timing(argv + 3, argc - 3); return 0; }
    reflection();
    errors();
    overrides();
    handles();
    threads();
    racing_handles();
    deep_shaders();
    shaders(argv[2], argv + 3, argc - 3);
    printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "ok", checks, failures);
    return failures != 0;
}
