#include "mod/MyMod.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <dlfcn.h>
#include <random>
#include <thread>

namespace clange_me {

static std::atomic<bool> g_isLmbHeld{false};
static std::atomic<bool> g_isRunning{true};
static std::atomic<bool> g_isSyntheticClick{false};

using MouseFeedFn = void (*)(char, char, short, short, short, short, bool);
static MouseFeedFn orig_MouseFeed = nullptr;

using PlHookFn = int (*)(void*, void*, void**, int);
using PlResolveSigFn = uintptr_t (*)(const char*, const char*);

// Перехват родной функции ввода мыши Minecraft Bedrock
void hooked_MouseFeed(
    char button,
    char action,
    short x,
    short y,
    short dx,
    short dy,
    bool forceMotion
) {
    if (!g_isSyntheticClick.load(std::memory_order_relaxed) && button == 1) {
        if (action == 1) {
            g_isLmbHeld.store(true, std::memory_order_relaxed);
        } else if (action == 0) {
            g_isLmbHeld.store(false, std::memory_order_relaxed);
        }
    }

    if (orig_MouseFeed != nullptr) {
        orig_MouseFeed(button, action, x, y, dx, dy, forceMotion);
    }
}

// Поток автокликера (12–14 CPS при удержании ЛКМ)
void ClickerWorker() {
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> delayDist(71, 83);

    while (g_isRunning.load(std::memory_order_relaxed)) {
        if (g_isLmbHeld.load(std::memory_order_relaxed) && orig_MouseFeed != nullptr) {
            int totalDelay = delayDist(rng);
            std::this_thread::sleep_for(std::chrono::milliseconds(totalDelay - 15));

            if (!g_isLmbHeld.load(std::memory_order_relaxed)) {
                continue;
            }

            g_isSyntheticClick.store(true, std::memory_order_relaxed);
            orig_MouseFeed(1, 0, 0, 0, 0, 0, false);
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            orig_MouseFeed(1, 1, 0, 0, 0, 0, false);
            g_isSyntheticClick.store(false, std::memory_order_relaxed);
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
    void* targetAddr = nullptr;

    // 1. Поиск символа Mouse::feed в libminecraftpe.so
    void* mcHandle = dlopen("libminecraftpe.so", RTLD_NOLOAD);
    if (mcHandle) {
        targetAddr = dlsym(mcHandle, "_ZN5Mouse4feedEccssssb");
    }

    // 2. Поиск по сигнатуре ARM64, если символ вырезан в 1.26.60.4
    auto resolveSig = reinterpret_cast<PlResolveSigFn>(
        dlsym(RTLD_DEFAULT, "pl_resolve_signature")
    );
    if (targetAddr == nullptr && resolveSig != nullptr) {
        uintptr_t sigAddr = resolveSig(
            "FF 83 01 D1 FD 7B 03 A9 F8 5F 04 A9 F6 57 05 A9 F4 4F 06 A9",
            "libminecraftpe.so"
        );
        if (sigAddr != 0) {
            targetAddr = reinterpret_cast<void*>(sigAddr);
        }
    }

    // 3. Установка хука через DobbyHook / pl_hook из libpreloader.so
    if (targetAddr != nullptr) {
        auto plHook = reinterpret_cast<PlHookFn>(dlsym(RTLD_DEFAULT, "pl_hook"));
        if (plHook != nullptr) {
            plHook(
                targetAddr,
                reinterpret_cast<void*>(hooked_MouseFeed),
                reinterpret_cast<void**>(&orig_MouseFeed),
                0
            );
        } else {
            using DobbyHookFn = int (*)(void*, void*, void**);
            auto dobbyHook = reinterpret_cast<DobbyHookFn>(dlsym(RTLD_DEFAULT, "DobbyHook"));
            if (dobbyHook != nullptr) {
                dobbyHook(
                    targetAddr,
                    reinterpret_cast<void*>(hooked_MouseFeed),
                    reinterpret_cast<void**>(&orig_MouseFeed)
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
