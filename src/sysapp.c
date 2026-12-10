// System apps may only use the system's processor core and its range of thread priorities.
// This applies that to every thread, including the ones the network libraries make.
#include <vitasdk.h>

#define SYSTEM_CORE 0x00080000

SceUID __real_sceKernelCreateThread(const char *, SceKernelThreadEntry, int, SceSize, SceUInt, int,
                                    const SceKernelThreadOptParam *);

SceUID __wrap_sceKernelCreateThread(const char *name, SceKernelThreadEntry entry, int priority, SceSize stack,
                                    SceUInt attr, int affinity, const SceKernelThreadOptParam *option) {
    if (priority < 0x10000000)
        priority = 0x10000100;
    return __real_sceKernelCreateThread(name, entry, priority, stack, attr, SYSTEM_CORE, option);
}

// Drawing.
#include <vita2d.h>

void __real_vita2d_start_drawing(void);
void __real_vita2d_swap_buffers(void);

void __wrap_vita2d_start_drawing(void) {
    // The library hands its "wait for refresh" setting to the system as the screen's vsync
    // switch: with it off we only get the screen 30 times a second. It is only on while
    // asking for the screen, so that the library doesn't also do a wait of its own.
    vita2d_set_vblank_wait(1);
    __real_vita2d_start_drawing();
    vita2d_set_vblank_wait(0);
}

void __wrap_vita2d_swap_buffers(void) {
    // It has to be complete before it is shown, or the unfinished part flickers.
    vita2d_wait_rendering_done();
    __real_vita2d_swap_buffers();
}
