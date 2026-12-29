#include "mod/MyMod.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <dlfcn.h>
#include <random>
#include <thread>

namespace clange_me {

enum class BtEventType : std::uint32_t {
    Frame = 1,
    LocalPlayerTick = 2,
    ClientInstanceUpdate = 3,
    Attack = 4,
    MouseInput = 5
};

enum class BtEventPriority : std::int32_t {
    Normal = 0
};

using BtEventCallback = void (*)(BtEventType type, void* payload, void* userData);

struct BtApiV1 {
    std::uint32_t abiVersion;
    std::uint32_t structSize;
    std::uintptr_t (*resolveSignature)(std::uint16_t id);
    void* (*clientInstance)();
    std::uint64_t (*subscribe)(
        BtEventType type,
        BtEventPriority priority,
        BtEventCallback callback,
        void* userData
    );
    void (*unsubscribe)(std::uint64_t subscription);
};

// Cancellable (1 байт + 3 байта выравнивания) + int button + bool down
struct BtMouseInputEvent {
    bool mCancelled;
    int button;
    bool down;
};

using GetApiFn = const BtApiV1* (*)(std::uint32_t);
using GetLocalPlayerFn = void* (*)(void*);
using SwingFn = void (*)(void*);

static const BtApiV1* g_btApi = nullptr;
static std::uint64_t g_mouseSubId = 0;
static std::uint64_t g_tickSubId = 0;

static std::atomic<bool> g_isLmbHeld{false};
static std::atomic<bool> g_shouldClickNow{false};
static std::atomic<bool> g_isRunning{true};

// Индексы из вашего Signatures.hpp:
// ClientInstanceGetLocalPlayer = 27
// LocalPlayerSwing = 63
constexpr std::uint16_t SIG_GET_LOCAL_PLAYER = 27;
constexpr std::uint16_t SIG_LOCAL_PLAYER_SWING = 63;

void OnMouseInput(BtEventType /*type*/, void* payload, void* /*userData*/) {
    if (payload == nullptr) return;
    auto* ev = reinterpret_cast<BtMouseInputEvent*>(payload);

    // В BedrockTools ЛКМ имеет код 0 (по стандарту ImGui/Android Mouse), проверяем 0
    if (ev->button == 0) {
        g_isLmbHeld.store(ev->down, std::memory_order_relaxed);
    }
}

void OnPlayerTick(BtEventType /*type*/, void* /*payload*/, void* /*userData*/) {
    if (!g_shouldClickNow.exchange(false, std::memory_order_relaxed)) {
        return;
    }

    if (g_btApi == nullptr || g_btApi->clientInstance == nullptr || g_btApi->resolveSignature == nullptr) {
        return;
    }

    void* ci = g_btApi->clientInstance();
    if (ci == nullptr) return;

    auto getLocalPlayerAddr = g_btApi->resolveSignature(SIG_GET_LOCAL_PLAYER);
    auto swingAddr = g_btApi->resolveSignature(SIG_LOCAL_PLAYER_SWING);

    if (getLocalPlayerAddr != 0 && swingAddr != 0) {
        auto getLocalPlayer = reinterpret_cast<GetLocalPlayerFn>(getLocalPlayerAddr);
        void* player = getLocalPlayer(ci);
        if (player != nullptr) {
            auto swing = reinterpret_cast<SwingFn>(swingAddr);
            swing(player);
        }
    }
}

void ClickerTimerWorker() {
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> delayDist(71, 83); // 12–14 CPS

    while (g_isRunning.load(std::memory_order_relaxed)) {
        if (g_btApi == nullptr) {
            // Ищем BedrockTools_GetApi сначала во всех загруженных библиотеках (RTLD_DEFAULT),
            // а если не найдено — через dlopen("libBedrockTools.so")
            auto getter = reinterpret_cast<GetApiFn>(dlsym(RTLD_DEFAULT, "BedrockTools_GetApi"));
            void* handle = nullptr;

            if (getter == nullptr) {
                handle = dlopen("libBedrockTools.so", RTLD_NOW | RTLD_NOLOAD);
                if (handle != nullptr) {
                    getter = reinterpret_cast<GetApiFn>(dlsym(handle, "BedrockTools_GetApi"));
                }
            }

            if (getter != nullptr) {
                const BtApiV1* api = getter(1);
                if (api != nullptr && api->abiVersion == 1 && api->subscribe != nullptr) {
                    g_btApi = api;
                    g_mouseSubId = g_btApi->subscribe(
                        BtEventType::MouseInput,
                        BtEventPriority::Normal,
                        OnMouseInput,
                        nullptr
                    );
                    g_tickSubId = g_btApi->subscribe(
                        BtEventType::LocalPlayerTick,
                        BtEventPriority::Normal,
                        OnPlayerTick,
                        nullptr
                    );
                }
            }

            if (handle != nullptr) {
                dlclose(handle);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }

        if (g_isLmbHeld.load(std::memory_order_relaxed)) {
            g_shouldClickNow.store(true, std::memory_order_relaxed);
            std::this_thread::sleep_for(std::chrono::milliseconds(delayDist(rng)));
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
    std::thread(ClickerTimerWorker).detach();
    return true;
}

bool ClangeMeMod::disable() {
    g_isRunning.store(false);
    g_isLmbHeld.store(false);
    g_shouldClickNow.store(false);

    if (g_btApi != nullptr && g_btApi->unsubscribe != nullptr) {
        if (g_mouseSubId != 0) {
            g_btApi->unsubscribe(g_mouseSubId);
            g_mouseSubId = 0;
        }
        if (g_tickSubId != 0) {
            g_btApi->unsubscribe(g_tickSubId);
            g_tickSubId = 0;
        }
    }
    return true;
}

bool ClangeMeMod::unload() {
    g_isRunning.store(false);
    return true;
}

} // namespace clange_me
