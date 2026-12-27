#include "MyMod.h"
#include <android/input.h>
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <random>
#include <thread>

#include "ll/api/memory/Hook.h"
#include "ll/api/mod/RegisterHelper.h"

namespace my_mod {

static std::atomic<bool> g_isLmbHeld{false};
static std::atomic<bool> g_isRunning{true};

using MouseFeedFn = void (*)(char, char, short, short, short, short, bool);
static MouseFeedFn orig_MouseFeed = nullptr;

// Перехват состояния кнопок мыши Android NDK
LL_STATIC_HOOK(
    MouseButtonHook,
    ll::memory::HookPriority::Normal,
    "AMotionEvent_getButtonState",
    int32_t,
    const AInputEvent* motion_event
) {
    int32_t state = origin(motion_event);
    int32_t source = AInputEvent_getSource(motion_event);

    if ((source & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE ||
        (source & AINPUT_SOURCE_MOUSE_RELATIVE) == AINPUT_SOURCE_MOUSE_RELATIVE) {
        bool pressed = (state & AMOTION_EVENT_BUTTON_PRIMARY) != 0;
        g_isLmbHeld.store(pressed, std::memory_order_relaxed);
    }
    return state;
}

// Поток автокликера (12–14 CPS при удержании ЛКМ)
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

MyMod& MyMod::getInstance() {
    static MyMod instance;
    return instance;
}

bool MyMod::load() {
    void* handle = dlopen("libminecraftpe.so", RTLD_NOLOAD);
    if (handle) {
        orig_MouseFeed = reinterpret_cast<MouseFeedFn>(
            dlsym(handle, "_ZN5Mouse4feedEccssssb")
        );
    }
    return true;
}

bool MyMod::enable() {
    static MouseButtonHook hookRegistrar;
    g_isRunning.store(true);
    std::thread(ClickerWorker).detach();
    return true;
}

bool MyMod::disable() {
    g_isRunning.store(false);
    g_isLmbHeld.store(false);
    return true;
}

} // namespace my_mod

LL_REGISTER_MOD(my_mod::MyMod, my_mod::MyMod::getInstance());
