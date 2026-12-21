#include "PinClaim.hpp"

#include "../Cfg.hpp"
#include "../Utils/Serial.hpp"
#include "Utils/Fault.hpp"

namespace {

struct PinEntry {
    GPIO_TypeDef* port;
    uint16_t pins;
    const char* owner;
};

struct PeripheralEntry {
    const void* base;
    const char* owner;
};

PinEntry s_pins[Cfg::MaxPinClaims] = {};
size_t s_pinCount = 0;

PeripheralEntry s_peripherals[Cfg::MaxPeripheralClaims] = {};
size_t s_peripheralCount = 0;

}  // namespace

auto PinClaim::Claim (GPIO_TypeDef* port, uint16_t pins, const char* owner) -> void {
    if (port == nullptr || pins == 0u) return;

    for (size_t i = 0; i < s_pinCount; ++i) {
        if (s_pins[i].port == port && (s_pins[i].pins & pins) != 0u) {
            // 谁占了、谁又来抢：行号已经能定位到具体驱动
            Fault::Panic (Fault::Code::PinConflict, __LINE__);
        }
    }

    if (s_pinCount >= Cfg::MaxPinClaims) {
        Fault::Panic (Fault::Code::ClaimTableFull, __LINE__);
    }

    s_pins[s_pinCount].port = port;
    s_pins[s_pinCount].pins = pins;
    s_pins[s_pinCount].owner = owner;
    ++s_pinCount;
}

auto PinClaim::ClaimPeripheral (const void* base, const char* owner) -> void {
    if (base == nullptr) return;

    for (size_t i = 0; i < s_peripheralCount; ++i) {
        if (s_peripherals[i].base == base) {
            Fault::Panic (Fault::Code::PeriphConflict, __LINE__);
        }
    }

    if (s_peripheralCount >= Cfg::MaxPeripheralClaims) {
        Fault::Panic (Fault::Code::PeriphTableFull, __LINE__);
    }

    s_peripherals[s_peripheralCount].base = base;
    s_peripherals[s_peripheralCount].owner = owner;
    ++s_peripheralCount;
}

auto PinClaim::Reset() -> void {
    s_pinCount = 0;
    s_peripheralCount = 0;
}

auto PinClaim::Report() -> void {
    if constexpr (!Cfg::VerboseBoot) return;

    Serial::Str ("[pin] ");
    Serial::Dec ((uint32_t) s_pinCount);
    Serial::Str (" pin, ");
    Serial::Dec ((uint32_t) s_peripheralCount);
    Serial::Str (" peripheral\r\n");

    for (size_t i = 0; i < s_pinCount; ++i) {
        const PinEntry& e = s_pins[i];
        Serial::Str ("  port=");
        Serial::Hex ((uint32_t) (uintptr_t) e.port);
        Serial::Str (" mask=");
        Serial::Hex ((uint32_t) e.pins, 4);
        Serial::Str (" ");
        Serial::Str ((e.owner != nullptr) ? e.owner : "?");
        Serial::Str ("\r\n");
    }

    for (size_t i = 0; i < s_peripheralCount; ++i) {
        const PeripheralEntry& e = s_peripherals[i];
        Serial::Str ("  periph=");
        Serial::Hex ((uint32_t) (uintptr_t) e.base);
        Serial::Str (" ");
        Serial::Str ((e.owner != nullptr) ? e.owner : "?");
        Serial::Str ("\r\n");
    }
}
