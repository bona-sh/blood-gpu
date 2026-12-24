/* The driver. The parent runs each group in a child process and starts a new child after the
 * check that killed the last one, so one crash costs one check.
 *   conform [--list] [--log FILE] [group ...]         everything by default */
#include "cf.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
static const CfGroup *const GROUPS[] = {&cf_info, &cf_formats, &cf_guaranteed, &cf_vertex, &cf_raster, &cf_depth, &cf_sampling, &cf_copy, &cf_buffer,
                                        &cf_binding, &cf_draw, &cf_query, &cf_life, &cf_native, &cf_surface, &cf_negative};
enum { NGROUPS = sizeof GROUPS / sizeof GROUPS[0] };

Bt g;
static const char *g_group = "", *g_log;
static char g_name[256];
static volatile int g_nerr, g_err_type;
static const char *g_place;      /* the call being made, see cf_at */
static char g_trail[300];

static const char *error_name(int t) {
    switch (t) {
    case 0: case WGPUErrorType_NoError: return "none";
    case WGPUErrorType_Validation: return "validation";
    case WGPUErrorType_OutOfMemory: return "out-of-memory";
    case WGPUErrorType_Internal: return "internal";
    default: return "unknown";
    }
}
static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    if (!g_nerr++) g_err_type = (int)t;
    fprintf(stderr, "[%s/%s] error %s: %.*s\n", g_group, g_name, error_name((int)t), (int)m.length, m.data ? m.data : "");
}
static void on_lost(WGPUDevice const *d, WGPUDeviceLostReason r, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    fprintf(stderr, "[%s/%s] device lost %d: %.*s\n", g_group, g_name, (int)r, (int)m.length, m.data ? m.data : "");
}
const char *cf_errors(void) { const char *s = error_name(g_err_type); g_nerr = 0; g_err_type = 0; return s; }
bool cf_pending_errors(void) { return g_nerr > 0; }
bool cf_failed(void) { bool f = g_nerr > 0; g_nerr = 0; g_err_type = 0; return f; }

/* ---- Output: one write per line, so lines survive a crash and don't mix between threads ---- */
static void emit(const char *s, size_t n) {
    while (n) { ssize_t k = write(1, s, n); if (k <= 0) { if (errno == EINTR) continue; _exit(3); } s += k; n -= (size_t)k; }
}
void cf_name(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(g_name, sizeof g_name, fmt, a);
    va_end(a);
    char b[300];
    emit(b, (size_t)snprintf(b, sizeof b, "@%s\n", g_name));
    g_place = NULL;
    g_trail[0] = 0;
}
static void end_place(void) {
    if (g_place && g_nerr) { size_t n = strlen(g_trail); snprintf(g_trail + n, sizeof g_trail - n, "%s%s at %s", n ? ", " : "", cf_errors(), g_place); }
}
void cf_at(const char *place) {
    end_place();
    g_place = place;
    char b[400];
    emit(b, (size_t)snprintf(b, sizeof b, "~%s%s%%s at %s\n", g_trail, g_trail[0] ? ", " : "", place));
}
void cf_result(void) {
    end_place();
    g_place = NULL;
    cf_out(NULL, "%s", g_trail[0] ? g_trail : "no error");
    g_trail[0] = 0;
}
void cf_out(const char *sub, const char *fmt, ...) {
    char b[8192];
    int n = snprintf(b, 600, "%s/%s%s%s: ", g_group, g_name, sub ? "/" : "", sub ? sub : "");
    va_list a;
    va_start(a, fmt);
    n += vsnprintf(b + n, sizeof b - 100 - (size_t)n, fmt, a);
    va_end(a);
    if (n > (int)sizeof b - 100) n = (int)sizeof b - 100;
    if (g_nerr) n += snprintf(b + n, 90, " [%s error]", cf_errors());
    b[n++] = '\n';
    emit(b, (size_t)n);
}
static uint64_t fnv(const void *p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
    return h;
}
void cf_hex(const char *sub, const void *data, size_t bytes) {
    char b[1024];
    int n = 0;
    const uint8_t *p = data;
    bool all = bytes <= 256;
    if (!all) n = snprintf(b, sizeof b, "%zu bytes, hash %016llx, start ", bytes, (unsigned long long)fnv(p, bytes));
    size_t show = all ? bytes : 32;
    for (size_t i = 0; i < show; i++) n += snprintf(b + n, sizeof b - (size_t)n, "%s%02x", i && i % 4 == 0 ? " " : "", p[i]);
    cf_out(sub, "%s", b);
}
void cf_floats(const char *sub, const float *v, size_t count) {
    char b[1500];
    int n = 0;
    for (size_t i = 0; i < count && n < 1400; i++) n += snprintf(b + n, sizeof b - (size_t)n, "%s%.9g", i ? " " : "", (double)v[i]);
    cf_out(sub, "%s", b);
}
void cf_expect(const char *sub, const void *got, const void *want, size_t bytes) {
    const uint8_t *a = got, *b = want;
    size_t bad = 0, at = 0;
    for (size_t i = 0; i < bytes; i++) if (a[i] != b[i]) { if (!bad++) at = i; }
    if (!bad) { cf_out(sub, "ok"); return; }
    char x[80];
    int n = 0;
    size_t w = at & ~(size_t)3;
    for (size_t i = w; i < w + 8 && i < bytes; i++) n += snprintf(x + n, sizeof x - (size_t)n, "%02x", a[i]);
    n += snprintf(x + n, sizeof x - (size_t)n, " instead of ");
    for (size_t i = w; i < w + 8 && i < bytes; i++) n += snprintf(x + n, sizeof x - (size_t)n, "%02x", b[i]);
    cf_out(sub, "WRONG %zu of %zu bytes, at %zu: %s", bad, bytes, w, x);
}
void cf_near(const char *sub, const float *got, const float *want, size_t n, float tolerance) {
    size_t bad = 0, at = 0;
    for (size_t i = 0; i < n; i++) {
        bool same = got[i] == want[i] || (isnan(got[i]) && isnan(want[i])) || fabsf(got[i] - want[i]) <= tolerance * fmaxf(1, fabsf(want[i]));
        if (!same && !bad++) at = i;
    }
    if (!bad) cf_out(sub, "ok");
    else cf_out(sub, "WRONG %zu of %zu values, at %zu: %.9g instead of %.9g", bad, n, at, (double)got[at], (double)want[at]);
}

/* ---- Device ---- */
static void got_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; *(WGPUAdapter *)u1 = s == WGPURequestAdapterStatus_Success ? a : NULL; }
static void got_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    if (s != WGPURequestDeviceStatus_Success) fprintf(stderr, "no device: %.*s\n", (int)m.length, m.data);
    *(WGPUDevice *)u1 = d;
}
WGPUDevice cf_open_device(bool all) {
    WGPUDevice d = NULL;
    WGPUDeviceDescriptor dd = {.label = bt_sv("conform"), .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowSpontaneous, .callback = on_lost},
                               .uncapturedErrorCallbackInfo = {.callback = on_error}};
    WGPUNativeLimits native = WGPU_NATIVE_LIMITS_INIT;
    WGPULimits limits = {.nextInChain = &native.chain};
    WGPUSupportedFeatures f = {0};
    WGPUFeatureName names[128];
    if (all) {
        wgpuAdapterGetLimits(g.adapter, &limits);
        wgpuAdapterGetFeatures(g.adapter, &f);
        dd.requiredLimits = &limits;
        /* The C API can't switch experimental features on, so asking for one fails. */
        for (size_t i = 0; i < f.featureCount && dd.requiredFeatureCount < 128; i++)
            if ((uint32_t)f.features[i] != WGPUNativeFeature_RayQuery && (uint32_t)f.features[i] != WGPUNativeFeature_CooperativeMatrix) names[dd.requiredFeatureCount++] = f.features[i];
        dd.requiredFeatures = names;
    }
    wgpuAdapterRequestDevice(g.adapter, &dd, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_device, .userdata1 = &d});
    for (int i = 0; !d && i < 1000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
    if (all) wgpuSupportedFeaturesFreeMembers(f);
    if (!d) { cf_out(NULL, "no device"); _exit(3); }
    return d;
}
typedef struct { WGPUDevice device; int status; } Requested;
static void got_requested(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; *(Requested *)u1 = (Requested){d, (int)s}; }
WGPUDevice cf_request(WGPUDeviceDescriptor d) {
    Requested r = {0};
    if (!d.uncapturedErrorCallbackInfo.callback) d.uncapturedErrorCallbackInfo.callback = on_error;
    wgpuAdapterRequestDevice(g.adapter, &d, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_requested, .userdata1 = &r});
    for (int i = 0; !r.status && i < 1000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
    cf_out("request", "status %d, %s", r.status, r.device ? "a device" : "no device");
    return r.device;
}
bool cf_has(uint32_t feature) { return !feature || wgpuDeviceHasFeature(g.device, (WGPUFeatureName)feature); }
static void open_all(bool all) {
    if (!g.instance) {
        g.instance = wgpuCreateInstance(NULL);
        WGPURequestAdapterOptions ao = {.powerPreference = WGPUPowerPreference_HighPerformance};
        wgpuInstanceRequestAdapter(g.instance, &ao, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_adapter, .userdata1 = &g.adapter});
        for (int i = 0; !g.adapter && i < 1000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
        if (!g.adapter) { cf_out(NULL, "no adapter"); _exit(3); }
    }
    g.device = cf_open_device(all);
    g.queue = wgpuDeviceGetQueue(g.device);
    g.has_timestamps = cf_has(WGPUFeatureName_TimestampQuery);
}

/* ---- Child ---- */
static void on_death(int sig) {
    char b[16] = "!signal ";
    b[8] = (char)('0' + sig / 10); b[9] = (char)('0' + sig % 10); b[10] = '\n';
    (void)!write(1, b, 11);
    _exit(100);
}
static int child(const CfGroup *grp, uint32_t skip) {
    g_group = grp->name;
    int sigs[] = {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGALRM, SIGSYS};
    /* Reports the signal itself: letting it through would start the system's crash reporter each time. */
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) signal(sigs[i], on_death);
    uint32_t at = 0;
    unsigned seconds = getenv("CF_SECONDS") ? (unsigned)atoi(getenv("CF_SECONDS")) : 20; /* for each check */
    bool open = false;
    for (uint32_t c = 0; c < grp->count; c++) {
        uint32_t n = grp->checks[c].count ? grp->checks[c].count : 1;
        for (uint32_t i = 0; i < n; i++, at++) {
            if (at < skip) continue;
            char b[32];
            emit(b, (size_t)snprintf(b, sizeof b, "#%u\n", at));
            alarm(seconds);
            if (n > 1) cf_name("%s#%u", grp->checks[c].name, i); else cf_name("%s", grp->checks[c].name);
            if (!open || grp->plain) {
                if (open) { wgpuQueueRelease(g.queue); wgpuDeviceRelease(g.device); }
                open_all(!grp->plain);
                open = true;
            }
            grp->checks[c].fn(i);
            if (g_nerr) cf_out("after", "unexpected");
        }
    }
    alarm(seconds);
    emit("@exit\n", 6);
    if (open) { wgpuQueueRelease(g.queue); wgpuDeviceRelease(g.device); wgpuAdapterRelease(g.adapter); wgpuInstanceRelease(g.instance); }
    emit("#done\n", 6);
    _exit(0);
}

/* ---- Parent ---- */
static int run_group(const char *self, const CfGroup *grp) {
    uint32_t skip = 0;
    int deaths = 0;
    for (;;) {
        int fd[2];
        if (pipe(fd)) { perror("pipe"); return 1; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
        posix_spawn_file_actions_addclose(&fa, fd[0]);
        posix_spawn_file_actions_addclose(&fa, fd[1]);
        if (g_log) posix_spawn_file_actions_addopen(&fa, 2, g_log, O_WRONLY | O_CREAT | O_APPEND, 0644);
        char from[16];
        snprintf(from, sizeof from, "%u", skip);
        char *argv[] = {(char *)self, "--child", (char *)grp->name, from, NULL};
        pid_t pid;
        int e = posix_spawn(&pid, self, &fa, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&fa);
        close(fd[1]);
        if (e) { fprintf(stderr, "cannot start %s: %s\n", self, strerror(e)); return 1; }
        FILE *in = fdopen(fd[0], "r");
        char line[9000], name[300] = "start", trail[400] = "";
        bool started = false, done = false;
        int sig = 0;
        while (fgets(line, sizeof line, in)) {
            line[strcspn(line, "\n")] = 0;
            if (!strcmp(line, "#done")) done = true;
            else if (line[0] == '#') { skip = (uint32_t)atoi(line + 1); started = true; }
            else if (line[0] == '@') { snprintf(name, sizeof name, "%.290s", line + 1); trail[0] = 0; }
            else if (line[0] == '~') snprintf(trail, sizeof trail, "%.390s", line + 1);
            else if (line[0] == '!') sig = atoi(line + 8);
            else puts(line);
        }
        fclose(in);
        int st = 0;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        if (done) break;
        if (WIFSIGNALED(st)) sig = WTERMSIG(st);
        /* Rust panics and failed assertions both end in abort(). */
        const char *what = sig == SIGABRT ? "abort" : sig == SIGALRM ? "timeout" : sig == SIGSEGV || sig == SIGBUS ? "bad memory access" : sig ? "killed" : "exit";
        char *hole = strstr(trail, "%s");
        if (hole) { *hole = 0; printf("%s/%s: %s%s%s\n", grp->name, name, trail, what, hole + 2); } else printf("%s/%s: %s\n", grp->name, name, what);
        fflush(stdout);
        deaths++;
        if (!started || !strcmp(name, "exit")) break;
        if (WIFEXITED(st) && WEXITSTATUS(st) == 3) break;   /* no device: nothing else can run */
        skip++;
    }
    fflush(stdout);
    return deaths;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "--child")) {
        for (int i = 0; i < NGROUPS; i++) if (!strcmp(GROUPS[i]->name, argv[2])) return child(GROUPS[i], (uint32_t)atoi(argv[3]));
        return 2;
    }
    bool any = false;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--list")) { for (int i = 0; i < NGROUPS; i++) puts(GROUPS[i]->name); return 0; }
        if (!strcmp(argv[a], "--log") && a + 1 < argc) { g_log = argv[++a]; continue; }
        int found = 0;
        for (int i = 0; i < NGROUPS; i++) if (!strcmp(GROUPS[i]->name, argv[a])) { run_group(argv[0], GROUPS[i]); any = found = 1; }
        if (!found) { fprintf(stderr, "no group called %s (see --list)\n", argv[a]); return 2; }
    }
    if (!any) for (int i = 0; i < NGROUPS; i++) run_group(argv[0], GROUPS[i]);
    return 0;
}
