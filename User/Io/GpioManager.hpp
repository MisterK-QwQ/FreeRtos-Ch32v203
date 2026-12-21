#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../Cfg.hpp"
#include "Gpio.hpp"
#include "../Utils/Task.hpp"

namespace GpioManager {

using Id = uint8_t;
constexpr Id InvalidId = 0xFF;

static_assert (Cfg::MaxGpioPins > 0 && Cfg::MaxGpioPins < InvalidId,
               "Cfg::MaxGpioPins 必须在 1..254 之间");

auto Clock (GPIO_TypeDef *periph, bool on) -> void;
auto IoClock (GPIO_TypeDef *periph, bool on) -> void;  // 兼容旧名

namespace Detail {

template <typename T>
inline constexpr char TypeId = 0;

struct Registry {
    static auto Add (Gpio &gpio, const char *name, bool autoInit, const void *type) -> Id;
    static bool HasType (const Gpio &gpio, const void *type) {
        return gpio.registeredType_ == type;
    }
    static bool ShouldInit (const Gpio &gpio) {
        return gpio.autoInit_ && !gpio.initialized;
    }
    static void ClaimPins (Gpio &gpio);
};

}  // namespace Detail

/// Registers a stable object and records its concrete type for Get<T>().
template <typename T>
auto Add (T &gpio, const char *name = nullptr, bool autoInit = true) -> Id {
    return Detail::Registry::Add (gpio, name, autoInit, &Detail::TypeId<T>);
}
auto Add (Gpio &&) = delete;

template <typename T>
auto AddGpio (T &gpio) -> Id {
    return Add (gpio);
}

[[nodiscard]] auto At (size_t id) -> Gpio *;
[[nodiscard]] auto Count() -> size_t;

/// Initialize the devices selected for automatic startup.
auto Init() -> void;

/// Initialize a single device at a time chosen by the caller.
auto Init (Gpio &gpio, const char *name = nullptr) -> void;

/** 打印注册表，启动自检用 */
auto Report() -> void;

template <typename T>
[[nodiscard]] auto Get (size_t id) -> T * {
    Gpio *raw = At (id);
    if (raw == nullptr || !Detail::Registry::HasType (*raw, &Detail::TypeId<T>)) return nullptr;
    return static_cast<T *> (raw);
}

template <typename T>
[[nodiscard]] auto Get (GPIO_TypeDef *port, uint16_t pin) -> T * {
    const size_t total = Count();
    for (size_t i = 0; i < total; ++i) {
        Gpio *raw = At (i);
        if (raw != nullptr && raw->Periph == port && raw->def.GPIO_Pin == pin &&
            Detail::Registry::HasType (*raw, &Detail::TypeId<T>)) {
            return static_cast<T *> (raw);
        }
    }
    return nullptr;
}

}  // namespace GpioManager

/* ------------------------------------------------------------------ */
/* 宏：只在函数体内使用                                                */
/* ------------------------------------------------------------------ */

/** 推荐用法：REG_GPIO (obj, "名字") */
#define REG_GPIO(GpioObj, Name) GpioManager::Add ((GpioObj), (Name))

/** 旧版 __LINE__ 直接接在 ## 里不会展开，改成两级拼接 */
#define JOIN_GPIO_(a, b) a##b
#define JOIN_GPIO(a, b)  JOIN_GPIO_ (a, b)

#define InitGpio(Periph, GPIO_Pin, GPIO_Speed, GPIO_Mode, v)                             \
    do {                                                                                 \
        GpioManager::IoClock ((GPIO_TypeDef *) (Periph), true);                          \
        GPIO_InitTypeDef JOIN_GPIO (s_def_, __LINE__) = {(GPIO_Pin), (GPIO_Speed),        \
                                                         (GPIO_Mode)};                    \
        GPIO_Init ((GPIO_TypeDef *) (Periph), &JOIN_GPIO (s_def_, __LINE__));            \
        GPIO_WriteBit ((GPIO_TypeDef *) (Periph), (GPIO_Pin), (v) ? Bit_SET : Bit_RESET); \
    } while (0)
