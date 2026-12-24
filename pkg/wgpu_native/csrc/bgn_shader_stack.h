/* bgn_module_create and bgn_translate for threads with a small stack.
 *
 * The compiler walks a shader's expression trees recursively. A tree may be 1000 levels deep, which
 * takes about 5 MB, and macOS gives secondary threads 512 KB. These run the call on a thread of its
 * own when the caller's stack is short, and directly otherwise. */
#ifndef BGN_SHADER_STACK_H
#define BGN_SHADER_STACK_H
#include <pthread.h>
#include "bgn_shader.h"

enum { BGN_STACK_NEEDED = 6 << 20, BGN_STACK_SIZE = 16 << 20 };

typedef struct {
    uint32_t source_kind, stage;
    uint64_t capabilities;
    const uint8_t *src;
    size_t src_len;
    uint64_t module;
    const uint8_t *entry;
    size_t entry_len;
    const uint32_t *req;
    size_t req_words;
    const uint8_t *strings;
    size_t strings_len;
    uint64_t result;
    void (*run)(void *);
} BgnStackCall;

static void *bgn_stack_thread(void *p) {
    BgnStackCall *c = p;
    if (blood_thread_enter() < 0) return NULL;
    c->run(c);
    blood_thread_leave();
    return NULL;
}

/* 0, which is never a handle, if a thread can't be made. */
static uint64_t bgn_stack_call(BgnStackCall *c) {
    char here;
    pthread_t self = pthread_self();
    char *lowest = (char *)pthread_get_stackaddr_np(self) - pthread_get_stacksize_np(self);
    if (&here - lowest >= BGN_STACK_NEEDED) { c->run(c); return c->result; }
    pthread_attr_t attr;
    pthread_t thread;
    if (pthread_attr_init(&attr)) return 0;
    int failed = pthread_attr_setstacksize(&attr, BGN_STACK_SIZE) || pthread_create(&thread, &attr, bgn_stack_thread, c);
    pthread_attr_destroy(&attr);
    if (failed) return 0;
    pthread_join(thread, NULL);
    return c->result;
}

static void bgn_run_module_create(void *p) {
    BgnStackCall *c = p;
    c->result = bgn_module_create(c->source_kind, c->stage, c->capabilities, c->src, c->src_len);
}

static void bgn_run_translate(void *p) {
    BgnStackCall *c = p;
    c->result = bgn_translate(c->module, c->entry, c->entry_len, c->req, c->req_words, c->strings, c->strings_len);
}

static inline uint64_t bgn_module_create_deep(uint32_t source_kind, uint32_t stage, uint64_t capabilities, const uint8_t *src, size_t src_len) {
    BgnStackCall c = {.run = bgn_run_module_create, .source_kind = source_kind, .stage = stage, .capabilities = capabilities, .src = src, .src_len = src_len};
    return bgn_stack_call(&c);
}

static inline uint64_t bgn_translate_deep(uint64_t module, const uint8_t *entry, size_t entry_len, const uint32_t *req, size_t req_words, const uint8_t *strings, size_t strings_len) {
    BgnStackCall c = {.run = bgn_run_translate, .module = module, .entry = entry, .entry_len = entry_len, .req = req, .req_words = req_words, .strings = strings, .strings_len = strings_len};
    return bgn_stack_call(&c);
}
#endif
