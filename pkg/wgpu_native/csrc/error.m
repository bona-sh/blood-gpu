/* Logging, error scopes, the uncaptured error callback, device loss. */
#include "bgn_internal.h"
#include <stdarg.h>
#include <stdio.h>

static WGPULogCallback log_fn;
static void *log_user;
static _Atomic int log_level = WGPULogLevel_Off;
static os_unfair_lock log_lock = OS_UNFAIR_LOCK_INIT;

void wgpuSetLogCallback(WGPULogCallback callback, void *userdata) {
    os_unfair_lock_lock(&log_lock);
    log_fn = callback;
    log_user = userdata;
    os_unfair_lock_unlock(&log_lock);
    if (atomic_load(&log_level) == WGPULogLevel_Off) atomic_store(&log_level, WGPULogLevel_Warn);
}

void wgpuSetLogLevel(WGPULogLevel level) {
    if (level > WGPULogLevel_Trace) bgn_panic("invalid log level: %u", (unsigned)level);
    atomic_store(&log_level, (int)level);
}

void bgn_log(WGPULogLevel level, const char *fmt, ...) {
    if ((int)level > atomic_load_explicit(&log_level, memory_order_relaxed)) return;
    os_unfair_lock_lock(&log_lock);
    WGPULogCallback fn = log_fn;
    void *user = log_user;
    os_unfair_lock_unlock(&log_lock);
    if (!fn) return;
    char *text = NULL;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&text, fmt, ap) < 0) text = NULL;
    va_end(ap);
    if (text) fn(level, bgn_sv(text), user);
    free(text);
}

_Noreturn void bgn_panic(const char *fmt, ...) {
    fputs("\nblood-gpu panic: ", stderr);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
    abort();
}

void *bgn_calloc(size_t n, size_t size) {
    void *p = calloc(n ? n : 1, size ? size : 1);
    if (!p) bgn_panic("out of memory allocating %zu bytes", n * size);
    return p;
}

void *bgn_realloc(void *p, size_t size) {
    p = realloc(p, size);
    if (!p) bgn_panic("out of memory allocating %zu bytes", size);
    return p;
}

char *bgn_sv_dup(WGPUStringView s) {
    size_t n = bgn_sv_len(s);
    if (!n) return NULL;
    char *p = bgn_calloc(n + 1, 1);
    memcpy(p, s.data, n);
    return p;
}

char *bgn_format_text(const char *fmt, ...) {
    char *text = NULL;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&text, fmt, ap) < 0) bgn_panic("out of memory");
    va_end(ap);
    return text;
}

static WGPUErrorType scope_type(WGPUErrorFilter f) {
    return f == WGPUErrorFilter_Validation ? WGPUErrorType_Validation
         : f == WGPUErrorFilter_OutOfMemory ? WGPUErrorType_OutOfMemory : WGPUErrorType_Internal;
}

void bgn_report(WGPUDevice d, WGPUErrorType type, char *message) {
    bgn_log(WGPULogLevel_Error, "%s", message);
    os_unfair_lock_lock(&d->err_lock);
    for (uint32_t i = d->nscopes; i-- > 0;) {
        BgnScope *s = &d->scopes[i];
        if (scope_type(s->filter) != type) continue;
        if (!s->message) {
            s->message = message;
            s->type = type;
            message = NULL;
        }
        os_unfair_lock_unlock(&d->err_lock);
        free(message);
        return;
    }
    os_unfair_lock_unlock(&d->err_lock);
    if (!d->has_error_cb) bgn_panic("wgpu uncaptured error:\n%s\n", message);
    if (d->error_cb.callback) d->error_cb.callback(&d, type, bgn_sv(message), d->error_cb.userdata1, d->error_cb.userdata2);
    free(message);
}

static char *error_text(WGPUErrorType type, const char *fn, const char *label, const char *body) {
    const char *head = type == WGPUErrorType_Validation ? "Validation Error" : type == WGPUErrorType_OutOfMemory ? "Not enough memory left." : "Internal Error";
    bool named = label && *label;
    return bgn_format_text("%s\n\nCaused by:\n  In %s%s%s%s\n    %s\n", head, fn, named ? ", label = '" : "", named ? label : "", named ? "'" : "", body);
}

void bgn_error_typed(WGPUDevice d, WGPUErrorType type, const char *fn, const char *label, const char *fmt, ...) {
    char *body = NULL;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&body, fmt, ap) < 0) bgn_panic("out of memory");
    va_end(ap);
    bgn_report(d, type, error_text(type, fn, label, body));
    free(body);
}

void bgn_error(WGPUDevice d, const char *fn, const char *label, const char *fmt, ...) {
    char *body = NULL;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&body, fmt, ap) < 0) bgn_panic("out of memory");
    va_end(ap);
    bgn_report(d, WGPUErrorType_Validation, error_text(WGPUErrorType_Validation, fn, label, body));
    free(body);
}

void bgn_device_lose(WGPUDevice d, WGPUDeviceLostReason reason, const char *message) {
    atomic_store(&d->lost, true);
    if (atomic_exchange(&d->lost_reported, true)) return;
    bgn_log(WGPULogLevel_Warn, "Device lost: %s", message);
    if (d->abort_on_lost) bgn_panic("wgpu device lost: %s", message);
    if (d->lost_cb.callback) d->lost_cb.callback(&d, reason, bgn_sv(message), d->lost_cb.userdata1, d->lost_cb.userdata2);
}

bool bgn_alive(WGPUDevice d, const char *fn, const char *label) {
    bgn_log(WGPULogLevel_Trace, "%s '%s'", fn, label);
    if (likely(!atomic_load_explicit(&d->lost, memory_order_relaxed))) return true;
    bgn_error_typed(d, WGPUErrorType_Validation, fn, label, "Parent device is lost");
    return false;
}

void wgpuDevicePushErrorScope(WGPUDevice d, WGPUErrorFilter filter) {
    NEED(d, "device");
    if (filter != WGPUErrorFilter_Validation && filter != WGPUErrorFilter_OutOfMemory && filter != WGPUErrorFilter_Internal)
        bgn_panic("invalid error filter: %u", (unsigned)filter);
    os_unfair_lock_lock(&d->err_lock);
    BGN_GROW(d->scopes, d->nscopes, d->cscopes);
    d->scopes[d->nscopes++] = (BgnScope){.filter = filter};
    os_unfair_lock_unlock(&d->err_lock);
}

WGPUFuture wgpuDevicePopErrorScope(WGPUDevice d, WGPUPopErrorScopeCallbackInfo cb) {
    NEED(d, "device");
    os_unfair_lock_lock(&d->err_lock);
    if (!d->nscopes) {
        os_unfair_lock_unlock(&d->err_lock);
        bgn_panic("wgpuDevicePopErrorScope: there is no error scope to pop");
    }
    BgnScope s = d->scopes[--d->nscopes];
    os_unfair_lock_unlock(&d->err_lock);
    if (cb.callback) cb.callback(WGPUPopErrorScopeStatus_Success, s.message ? s.type : WGPUErrorType_NoError, bgn_sv(s.message ? s.message : ""), cb.userdata1, cb.userdata2);
    free(s.message);
    return (WGPUFuture){0};
}
