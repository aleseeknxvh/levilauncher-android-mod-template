#include "mod/MyMod.h"
#include <android/input.h>
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <random>
#include <thread>

namespace clange_me {

static std::atomic<bool> g_isLmbHeld{false};
static std::atomic<bool> g_isRunning{true};

using MouseFeedFn = void (*)(char, char, short, short, short, short, bool);
static MouseFeedFn orig_MouseFeed = nullptr;

using GetButtonStateFn = int32_t (*)(const AInputEvent*);
static GetButtonStateFn orig_GetButtonState = nullptr;

using GetSourceFn = int32_t (*)(const AInputEvent*);
static GetSourceFn fn_GetSource = nullptr;

using DobbyHookFn = int (*)(void*, void*, void**);

int32_t hooked_GetButtonState(const AInputEvent* motion_event) {
    int32_t state = orig_GetButtonState(motion_event);
    if (motion_event != nullptr && fn_GetSource != nullptr) {
        int32_t source = fn_GetSource(motion_event);
        if ((source & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE ||
            (source & AINPUT_SOURCE_MOUSE_RELATIVE) == AINPUT_SOURCE_MOUSE_RELATIVE) {
            bool pressed = (state & AMOTION_EVENT_BUTTON_PRIMARY) != 0;
            g_isLmbHeld.store(pressed, std::memory_order_relaxed);
        }
    }
    return state;
}

void ClickerWorker() {
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> delayDist(71, 83);

    while (g_isRunning.load(std::memory_order_relaxed)) {
        if (g_isLmbHeld.load(std::memory_order_relaxed) && orig_MouseFeed != nullptr) {
            orig_MouseFeed(1, 1, 0, 0, 0, 0, false);
            std::this_thread::sleep_for(std::chrono::milliseconds(15));

            orig_MouseFeed(1, 0, 0, 0, 0, 0, false);

            int totalDelay = delayDist(rng);
            std::this_thread::sleep_for(std::chrono::milliseconds(totalDelay - 15));
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
}

ClangeMeMod& ClangeMeMod::instance() {
    static ClangeMeMod inst;
    return inst;
}

ClangeMeMod::ClangeMeMod() : mSelf(*ll::mod::NativeMod::current()) {}

bool ClangeMeMod::load() {
    void* mcHandle = dlopen("libminecraftpe.so", RTLD_NOLOAD);
    if (mcHandle) {
        orig_MouseFeed = reinterpret_cast<MouseFeedFn>(
            dlsym(mcHandle, "_ZN5Mouse4feedEccssssb")
        );
    }

    void* androidHandle = dlopen("libandroid.so", RTLD_NOLOAD);
    auto dobbyHook = reinterpret_cast<DobbyHookFn>(dlsym(RTLD_DEFAULT, "DobbyHook"));

    if (androidHandle) {
        fn_GetSource = reinterpret_cast<GetSourceFn>(
            dlsym(androidHandle, "AInputEvent_getSource")
        );
        if (dobbyHook) {
            void* sym = dlsym(androidHandle, "AMotionEvent_getButtonState");
            if (sym) {
                dobbyHook(
                    sym,
                    reinterpret_cast<void*>(hooked_GetButtonState),
                    reinterpret_cast<void**>(&orig_GetButtonState)
                );
            }
        }
    }
    return true;
}

bool ClangeMeMod::enable() {
    g_isRunning.store(true);
    std::thread(ClickerWorker).detach();
    return true;
}

bool ClangeMeMod::disable() {
    g_isRunning.store(false);
    g_isLmbHeld.store(false);
    return true;
}

bool ClangeMeMod::unload() {
    g_isRunning.store(false);
    return true;
}

} // namespace clange_me
