#include "GpioManager.hpp"

#include <array>
#include <stdint.h>

#include "../Utils/Serial.hpp"
#include "PinClaim.hpp"

namespace {
std::array<Gpio *, Cfg::MaxGpioPins> s_slots = {};
size_t s_count = 0;
}  // namespace

auto GpioManager::Clock (GPIO_TypeDef *periph, bool on) -> void {
    if (periph == nullptr) return;

    const FunctionalState cmd = on ? ENABLE : DISABLE;
    const uintptr_t base = (uintptr_t) periph;

    if (periph == GPIOA) RCC_APB2PeriphClockCmd (RCC_APB2Periph_GPIOA, cmd);
    else if (periph == GPIOB) RCC_APB2PeriphClockCmd (RCC_APB2Periph_GPIOB, cmd);
    else if (periph == GPIOC) RCC_APB2PeriphClockCmd (RCC_APB2Periph_GPIOC, cmd);
    else if (periph == GPIOD) RCC_APB2PeriphClockCmd (RCC_APB2Periph_GPIOD, cmd);
    else if (base == (uintptr_t) AFIO) RCC_APB2PeriphClockCmd (RCC_APB2Periph_AFIO, cmd);
}

auto GpioManager::IoClock (GPIO_TypeDef *periph, bool on) -> void {
    Clock (periph, on);
}

auto GpioManager::Detail::Registry::Add (Gpio &gpio, const char *name, bool autoInit,
                                         const void *type) -> Id {
    // 幂等：同一对象重复登记返回原句柄，不让表里出现两个指向同址的槽
    for (size_t i = 0; i < s_count; ++i) {
        if (s_slots[i] == &gpio) return static_cast<Id> (i);
    }

    if (s_count >= Cfg::MaxGpioPins) {
        Fault::Panic (Fault::Code::RegistryFull, __LINE__);
    }

    if (name != nullptr) gpio.Name = name;

    const Id id = static_cast<Id> (s_count);
    s_slots[s_count] = &gpio;
    gpio.autoInit_ = autoInit;
    gpio.registeredType_ = type;
    ++s_count;
    return id;
}

void GpioManager::Detail::Registry::ClaimPins (Gpio &gpio) {
    if (gpio.pinsClaimed_) return;

    PinClaim::Claim (gpio.Periph, gpio.def.GPIO_Pin, gpio.Name);
    gpio.pinsClaimed_ = true;
}

auto GpioManager::At (size_t id) -> Gpio * {
    // 句柄是外部传入的整数，先比大小再取下标，杜绝截断后越界
    if (id >= s_count) return nullptr;
    return s_slots[id];
}

auto GpioManager::Count() -> size_t {
    return s_count;
}

namespace {

void InitHardware (Gpio &gpio) {
    GpioManager::Clock (gpio.Periph, true);
    if (gpio.Periph != nullptr && gpio.def.GPIO_Pin != 0) {
        GPIO_Init (gpio.Periph, &gpio.def);
    }

    gpio.init();
    gpio.initialized = true;
}

}  // namespace

auto GpioManager::Init (Gpio &gpio, const char *name) -> void {
    if (gpio.initialized) return;

    if (name != nullptr) gpio.Name = name;
    Detail::Registry::ClaimPins (gpio);
    InitHardware (gpio);
}

auto GpioManager::Init() -> void {
    const size_t count = s_count;
    for (size_t i = 0; i < count; ++i) {
        Gpio &gpio = *s_slots[i];
        if (Detail::Registry::ShouldInit (gpio)) {
            Detail::Registry::ClaimPins (gpio);
        }
    }

    for (size_t i = 0; i < count; ++i) {
        Gpio &gpio = *s_slots[i];
        if (Detail::Registry::ShouldInit (gpio)) {
            InitHardware (gpio);
        }
    }

    if constexpr (Cfg::VerboseBoot) {
        Serial::Str ("[io] registered ");
        Serial::Dec ((uint32_t) s_count);
        Serial::Str (" device(s)\r\n");
    }
}

auto GpioManager::Report() -> void {
    if constexpr (!Cfg::VerboseBoot) return;

    Serial::Str ("[io] ");
    Serial::Dec ((uint32_t) s_count);
    Serial::Str (" device(s), capacity ");
    Serial::Dec ((uint32_t) Cfg::MaxGpioPins);
    Serial::Str ("\r\n");

    for (size_t i = 0; i < s_count; ++i) {
        const Gpio *g = s_slots[i];
        if (g == nullptr) continue;
        Serial::Str ("  #");
        Serial::Dec ((uint32_t) i);
        Serial::Str (" ");
        Serial::Str ((g->Name != nullptr) ? g->Name : "?");
        Serial::Str (" port=");
        Serial::Hex ((uint32_t) (uintptr_t) g->Periph);
        Serial::Str (" pin=");
        Serial::Hex ((uint32_t) g->def.GPIO_Pin, 4);
        Serial::Str (" init=");
        Serial::Dec ((uint32_t) (g->initialized ? 1 : 0));
        Serial::Str ("\r\n");
    }
}
