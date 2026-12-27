#include "MyMod.h"
#include <android/input.h>
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <random>
#include <thread>

// Подключаем хуки из preloader-android (входит в шаблон LeviLauncher)
#include <pl/Hook.h>

namespace my_mod {

static std::atomic<bool> g_isLmbHeld{false};
static std::atomic<bool> g_isRunning{true};

// Указатель на оригинальную функцию Mouse::feed(char button, char action, short x, short y, short dx, short dy, bool forceMotion)
using MouseFeedFn = void (*)(char, char, short, short, short, short, bool);
static MouseFeedFn orig_MouseFeed = nullptr;

// Перехват системного состояния кнопок мыши Android NDK
PL_AUTO_STATIC_HOOK(
    MouseButtonHook,
    "AMotionEvent_getButtonState",
    int32_t,
    const AInputEvent* motion_event
) {
    int32_t state = origin(motion_event);
    int32_t source = AInputEvent_getSource(motion_event);

    // Проверяем, что событие пришло именно от мыши (включая захваченный курсор SOURCE_MOUSE_RELATIVE)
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
    // Задержка от 71 до 83 мс соответствует 12–14 CPS
    std::uniform_int_distribution<int> delayDist(71, 83);

    while (g_isRunning.load(std::memory_order_relaxed)) {
        if (g_isLmbHeld.load(std::memory_order_relaxed) && orig_MouseFeed != nullptr) {
            // button = 1 (ЛКМ), action = 1 (Нажатие)
            orig_MouseFeed(1, 1, 0, 0, 0, 0, false);
            std::this_thread::sleep_for(std::chrono::milliseconds(15));

            // button = 1 (ЛКМ), action = 0 (Отпускание)
            orig_MouseFeed(1, 0, 0, 0, 0, 0, false);

            int totalDelay = delayDist(rng);
            std::this_thread::sleep_for(std::chrono::milliseconds(totalDelay - 15));
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
}

MyMod::MyMod() : mSelf(*ll::mod::NativeMod::current()) {}

bool MyMod::load() {
    // Поиск символа Mouse::feed в libminecraftpe.so (актуально для ARM64 26.60)
    void* handle = dlopen("libminecraftpe.so", RTLD_NOLOAD);
    if (handle) {
        orig_MouseFeed = reinterpret_cast<MouseFeedFn>(
            dlsym(handle, "_ZN5Mouse4feedEccssssb")
        );
    }
    return true;
}

bool MyMod::enable() {
    g_isRunning.store(true);
    std::thread(ClickerWorker).detach();
    return true;
}

bool MyMod::disable() {
    g_isRunning.store(false);
    g_isLmbHeld.store(false);
    return true;
}

bool MyMod::unload() {
    g_isRunning.store(false);
    return true;
}

} // namespace my_mod
