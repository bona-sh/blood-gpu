/* Shared helpers for the native tests. Plain C11 against the official webgpu.h and wgpu.h only,
 * so one binary runs on wgpu-native or on blood-gpu depending on which library the loader finds. */
#ifndef BT_H
#define BT_H
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

typedef struct {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    int errors;              /* bt_errors(), as bt_finish() saw it */
    bool has_timestamps;
} Bt;

/* Command line every scene accepts:
 *   --out PREFIX   write PREFIX.png and PREFIX.raw (tightly packed final pixels)
 *   --size WxH     --frames N     --samples N (scene-defined quality) */
typedef struct { uint32_t width, height, frames, samples; const char *out; } BtArgs;
BtArgs bt_args(int argc, char **argv, uint32_t width, uint32_t height, uint32_t frames, uint32_t samples);

Bt bt_open(void);
/* Uncaptured errors so far; any makes bt_finish() return 1. */
int bt_errors(void);
/* Prints one JSON line and returns the process exit code. */
int bt_finish(Bt *bt, const char *scene, const BtArgs *a, double cpu_ms_per_frame, double wall_ms_per_frame, uint64_t draws, uint64_t dispatches);
double bt_now_ms(void);
WGPUStringView bt_sv(const char *s);
char *bt_read_file(const char *path);     /* NUL-terminated, exits on failure */
/* Loads `name` from the directory in $BT_SHADER_DIR, or from beside the scene sources. */
WGPUShaderModule bt_shader_file(Bt *bt, const char *name);
WGPUShaderModule bt_shader(Bt *bt, const char *label, const char *wgsl);
WGPUBuffer bt_buffer(Bt *bt, const char *label, uint64_t size, WGPUBufferUsage usage, const void *data);
WGPUTexture bt_texture(Bt *bt, const char *label, uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, uint32_t samples, WGPUTextureFormat f, WGPUTextureUsage usage);
WGPUComputePipeline bt_compute(Bt *bt, const char *label, WGPUShaderModule m, const char *entry, WGPUPipelineLayout layout /* NULL = auto */);
void bt_submit(Bt *bt, WGPUCommandEncoder enc);          /* finishes, submits, releases */
void bt_wait(Bt *bt);                                    /* until the queue is idle */
void *bt_read_buffer(Bt *bt, WGPUBuffer src, uint64_t offset, uint64_t size);     /* free() it */
void *bt_read_texture(Bt *bt, WGPUTexture t, uint32_t w, uint32_t h, uint32_t bytes_per_pixel);
/* rgba8 pixels -> PREFIX.png and PREFIX.raw. No-op when a->out is NULL. */
void bt_save_rgba8(const BtArgs *a, const void *rgba, uint32_t w, uint32_t h);
/* Extra raw results to compare exactly, e.g. particle positions: PREFIX.<name>.raw */
void bt_save_raw(const BtArgs *a, const char *name, const void *data, size_t size);
/* Deterministic random numbers. */
uint32_t bt_rand(uint32_t *state);
float bt_randf(uint32_t *state);
/* Column-major 4x4 matrices, WebGPU clip space (z 0..1). */
typedef struct { float m[16]; } BtMat4;
BtMat4 bt_mul(BtMat4 a, BtMat4 b);
BtMat4 bt_perspective(float fovy, float aspect, float znear, float zfar);
BtMat4 bt_ortho(float l, float r, float b, float t, float znear, float zfar);
BtMat4 bt_look_at(const float eye[3], const float at[3], const float up[3]);
BtMat4 bt_inverse(BtMat4 m);
#endif
