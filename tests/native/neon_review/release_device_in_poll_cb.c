/* Use-after-free in wgpuDevicePoll / bgn_deliver when an onSubmittedWorkDone callback releases
 * the last WGPUDevice reference. wgpuDevicePoll does not pin device->inner while delivering
 * callbacks, so bgn_deliver loops back into freed memory (d->qlock, d->nmaps, d->maps). */
#include "../common/bt.h"

typedef struct {
    WGPUDevice dev;
    void *hold[128];
    int nhold;
} Ctx;

static void on_done(WGPUQueueWorkDoneStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    Ctx *c = u1;
    printf("cb_status=%d\n", (int)s);
    fflush(stdout);
    wgpuDeviceRelease(c->dev);
    c->dev = NULL;
    /* Reclaim the freed device allocation across 512..1024 byte bins (step 16) and poison with 0xaa. */
    for (size_t sz = 752; sz <= 848 && c->nhold < 128; sz += 16) {
        for (int k = 0; k < 16 && c->nhold < 128; k++) {
            void *p = malloc(sz);
            memset(p, 0xaa, sz);
            c->hold[c->nhold++] = p;
        }
    }
}

int main(void) {
    for (int iter = 0; iter < 4; iter++) {
        Bt bt = bt_open();
        wgpuQueueSubmit(bt.queue, 0, NULL);
        Ctx c = {.dev = bt.device, .nhold = 0};
        wgpuQueueOnSubmittedWorkDone(bt.queue, (WGPUQueueWorkDoneCallbackInfo){
            .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done, .userdata1 = &c});
        wgpuQueueRelease(bt.queue);
        wgpuDevicePoll(bt.device, true, NULL);
        for (int i = 0; i < c.nhold; i++) free(c.hold[i]);
        wgpuAdapterRelease(bt.adapter);
        wgpuInstanceRelease(bt.instance);
    }
    printf("release_device_in_poll_cb: survived\n");
    return 0;
}
