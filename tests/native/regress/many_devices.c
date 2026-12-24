/* wgpuInstanceProcessEvents must serve every device of the instance, however many there are. */
#include "../common/bt.h"
#include <unistd.h>

enum { N = 70 };
typedef struct { WGPUDevice device; int calls; } Slot;

static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUAdapter *)u1 = a;
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUDevice *)u1 = d;
}
static void on_done(WGPUQueueWorkDoneStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    ((Slot *)u1)->calls += s == WGPUQueueWorkDoneStatus_Success;
}

int main(void) {
    static Slot slots[N];
    WGPUInstance instance = wgpuCreateInstance(NULL);
    WGPUAdapter adapter = NULL;
    wgpuInstanceRequestAdapter(instance, NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &adapter});
    while (!adapter) wgpuInstanceProcessEvents(instance);
    for (int i = 0; i < N; i++) {
        wgpuAdapterRequestDevice(adapter, NULL, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &slots[i].device});
        while (!slots[i].device) wgpuInstanceProcessEvents(instance);
        WGPUQueue q = wgpuDeviceGetQueue(slots[i].device);
        wgpuQueueOnSubmittedWorkDone(q, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done, .userdata1 = &slots[i]});
        wgpuQueueRelease(q);
    }
    int served = 0;
    for (int round = 0; round < 200 && served < N; round++) {
        wgpuInstanceProcessEvents(instance);
        served = 0;
        for (int i = 0; i < N; i++) served += slots[i].calls == 1;
        usleep(1000);
    }
    printf("devices served: %d of %d\n", served, N);
    for (int i = 0; i < N; i++) wgpuDeviceRelease(slots[i].device);
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
    return 0;
}
