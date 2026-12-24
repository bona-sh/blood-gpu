/* What this repository's shader compiler says about each shader named on standard input, in the format of
 * naga-verdict (src/main.rs):
 *   blood-verdict CAPABILITIES [OUT_DIR] < list
 * Each shader has LIMIT_S seconds of processor time and LIMIT_MB of memory. A crash, a trap or a broken limit is a verdict of its own
 * (crash, trap, timeout, memory), and the run goes on with the next shader. */
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../../../pkg/wgpu_native/csrc/bgn_shader_stack.h"

enum { LIMIT_S = 10, LIMIT_MB = 2048 };

const char *blood_last_trap_msg(void);

static uint64_t capabilities;
static const char *out_dir;

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc((size_t)n + 1);
    *len = fread(s, 1, (size_t)n, f);
    s[*len] = 0;
    fclose(f);
    return s;
}

/* The lines of an error on one line, as naga-verdict prints them. */
static void print_text(const char *s, size_t n) {
    bool any = false;
    for (size_t i = 0; i < n;) {
        size_t end = i;
        while (end < n && s[end] != '\n') end++;
        size_t a = i, b = end;
        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
        if (b > a) {
            if (any) fputs(" | ", stdout);
            for (size_t k = a; k < b; k++) putchar(s[k] == '\t' ? ' ' : s[k]);
            any = true;
        }
        i = end + 1;
    }
    putchar('\n');
}

static void print_result(uint64_t r) {
    size_t n = bgn_result_text_len(r);
    char *s = malloc(n + 1);
    print_text(s, bgn_result_text_copy(r, (uint8_t *)s, n));
    free(s);
}

static bool ends(const char *s, const char *with) {
    size_t a = strlen(s), b = strlen(with);
    return a >= b && !strcmp(s + a - b, with);
}

/* Slots in the order of the entry point's globals, sizes at 30 and immediates at 29. */
static uint64_t translate(uint64_t module, const uint32_t *words, const BgnEntry *ep, const char *strings) {
    const BgnGlobal *globals = (const void *)((const BgnEntry *)(words + BGN_REFLECT_HEADER_WORDS) + words[1]);
    const uint32_t *uses = (const uint32_t *)((const BgnIo *)((const BgnOverride *)(globals + words[2]) + words[3]) + words[4]) + ep->first_use;
    uint32_t *req = calloc(7 + 7 * (size_t)ep->use_count, 4), n = 7, buffers = 0, textures = 0, samplers = 0;
    for (uint32_t u = 0; u < ep->use_count; u++) {
        const BgnGlobal *g = &globals[uses[u]];
        if (g->kind == BGN_KIND_IMMEDIATES) continue;
        uint32_t *b = req + n;
        b[0] = g->group; b[1] = g->binding;
        b[2] = b[3] = b[4] = 0xffffffffu;
        b[5] = g->kind == BGN_KIND_STORAGE_READ_WRITE;
        b[6] = g->array_count;
        if (g->array_count || g->kind <= BGN_KIND_STORAGE_READ_WRITE) b[2] = buffers++;
        else if (g->kind <= BGN_KIND_STORAGE_TEXTURE) b[3] = textures++;
        else b[4] = samplers++;
        n += 7;
        req[5]++;
    }
    req[0] = ep->stage; req[1] = 7; req[2] = 3 << 8 | 2; req[3] = 30; req[4] = 29;
    uint64_t r = bgn_translate_deep(module, (const uint8_t *)strings + ep->name_off, ep->name_len, req, n, (const uint8_t *)"", 0);
    free(req);
    return r;
}

static void check(size_t n, const char *path) {
    size_t len = 0;
    char *src = read_file(path, &len);
    if (!src) { printf("%s\tunreadable\t\n", path); return; }
    uint32_t kind = BGN_SRC_WGSL, stage = 0;
    if (ends(path, ".spv")) { kind = BGN_SRC_SPIRV; len -= len % 4; }
    else if (ends(path, ".vert")) kind = BGN_SRC_GLSL;
    else if (ends(path, ".frag")) { kind = BGN_SRC_GLSL; stage = BGN_STAGE_FRAGMENT; }
    else if (ends(path, ".comp")) { kind = BGN_SRC_GLSL; stage = BGN_STAGE_COMPUTE; }
    uint64_t m = bgn_module_create_deep(kind, stage, capabilities, (const uint8_t *)src, len);
    free(src);
    if (!m) { printf("%s\ttrap\t%s\n", path, blood_last_trap_msg()); return; }
    if (!bgn_result_ok(m)) {
        char head[18] = {0};
        bgn_result_text_copy(m, (uint8_t *)head, 17);
        printf("%s\t%s\t", path, strcmp(head, "Shader validation") ? "parse" : "valid");
        print_result(m);
        bgn_result_release(m);
        return;
    }
    printf("%s\tok\t\n", path);
    if (out_dir) {
        size_t count = bgn_result_words_len(m);
        uint32_t *w = calloc(count + 1, 4);
        bgn_result_words_copy(m, w, count);
        const char *strings = (const char *)(w + count - (w[6] + 3) / 4);
        for (uint32_t e = 0; e < w[1]; e++) {
            const BgnEntry *ep = (const BgnEntry *)(w + BGN_REFLECT_HEADER_WORDS) + e;
            uint64_t r = translate(m, w, ep, strings);
            printf("%s\tentry:%.*s\t", path, (int)ep->name_len, strings + ep->name_off);
            if (!r) printf("trap: %s\n", blood_last_trap_msg());
            else if (!bgn_result_ok(r)) print_result(r);
            else {
                char out[4096];
                snprintf(out, sizeof out, "%s/%zu.%.*s.metal", out_dir, n, (int)ep->name_len, strings + ep->name_off);
                size_t text_len = bgn_result_text_len(r);
                char *text = malloc(text_len + 1);
                FILE *f = fopen(out, "wb");
                if (f) { fwrite(text, 1, bgn_result_text_copy(r, (uint8_t *)text, text_len), f); fclose(f); }
                free(text);
                printf("ok\n");
            }
            bgn_result_release(r);
        }
        free(w);
    }
    bgn_result_release(m);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    capabilities = strtoull(argv[1], NULL, 16);
    out_dir = argc > 2 ? argv[2] : NULL;
    size_t count = 0, room = 0;
    char **paths = NULL, *line = NULL;
    size_t cap = 0;
    for (ssize_t n; (n = getline(&line, &cap, stdin)) > 0;) {
        if (line[n - 1] == '\n') line[n - 1] = 0;
        if (count == room) paths = realloc(paths, (room = room * 2 + 64) * sizeof *paths);
        paths[count++] = strdup(line);
    }
    size_t *at = mmap(NULL, sizeof *at, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    while (*at < count) {
        fflush(stdout);
        pid_t pid = fork();
        if (!pid) {
            if (blood_thread_enter() < 0) _exit(3);
            for (; *at < count; ++*at) {
                struct rusage used;
                getrusage(RUSAGE_SELF, &used);
                struct rlimit lim = {(rlim_t)used.ru_utime.tv_sec + LIMIT_S + 1, RLIM_INFINITY};
                setrlimit(RLIMIT_CPU, &lim);
                check(*at + 1, paths[*at]);
                fflush(stdout);
                getrusage(RUSAGE_SELF, &used);
                if (used.ru_maxrss >> 20 > LIMIT_MB) { printf("%s\tmemory\t%ld MB\n", paths[*at], used.ru_maxrss >> 20); fflush(stdout); ++*at; _exit(0); }
            }
            _exit(0);
        }
        int status;
        waitpid(pid, &status, 0);
        if (WIFSIGNALED(status) || WEXITSTATUS(status)) {
            int sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
            printf("%s\t%s\tsignal %d\n", paths[*at], sig == SIGXCPU ? "timeout" : "crash", sig);
            ++*at;
        }
    }
    return 0;
}
