#include "mod/MyMod.h"
#include <pl/Input.hpp>
#include <pl/memory/Signature.hpp>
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

void ResolveMouseFeed() {
    if (orig_MouseFeed != nullptr) {
        return;
    }

    uintptr_t addr = pl::memory::resolveSignature(
        "_ZN5Mouse4feedEccssssb",
        "libminecraftpe.so"
    );

    if (addr == 0) {
        void* handle = dlopen("libminecraftpe.so", RTLD_NOLOAD);
        if (handle != nullptr) {
            addr = reinterpret_cast<uintptr_t>(
                dlsym(handle, "_ZN5Mouse4feedEccssssb")
            );
        }
    }

    if (addr != 0) {
        orig_MouseFeed = reinterpret_cast<MouseFeedFn>(addr);
    }
}

void ClickerWorker() {
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> delayDist(71, 83);

    while (g_isRunning.load(std::memory_order_relaxed)) {
        if (g_isLmbHeld.load(std::memory_order_relaxed)) {
            if (orig_MouseFeed == nullptr) {
                ResolveMouseFeed();
            }

            if (orig_MouseFeed != nullptr) {
                int totalDelay = delayDist(rng);
                std::this_thread::sleep_for(std::chrono::milliseconds(totalDelay - 15));

                if (!g_isLmbHeld.load(std::memory_order_relaxed)) {
                    continue;
                }

                // Кратковременно отпускаем и снова нажимаем ЛКМ, чтобы игра делала удары, а не ломала блок
                orig_MouseFeed(1, 0, 0, 0, 0, 0, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                orig_MouseFeed(1, 1, 0, 0, 0, 0, false);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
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
    return true;
}

bool ClangeMeMod::enable() {
    g_isRunning.store(true);

    // Официальный перехват кнопок мыши LeviLauncher
    pl::input::registerMouseCallback([](const pl::input::MouseEvent& event) {
        if (event.button == 1) {
            g_isLmbHeld.store(event.isDown, std::memory_order_relaxed);
        }
        return false;
    });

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
