#include "Serial.hpp"

#include "ch32v20x.h"

namespace {

// 直接用寄存器，不走 USART_Init（它内部的 64 位除法带进 __udivdi3，914B）
constexpr uint32_t kApb2Iopa   = 1u << 2;   // RCC_APB2PCENR: IOPAEN
constexpr uint32_t kApb2Usart1 = 1u << 14;  // RCC_APB2PCENR: USART1EN

constexpr uint16_t kCtrlUe = 0x2000;  // CTLR1: USART 使能
constexpr uint16_t kCtrlTe = 0x0008;  // CTLR1: 发送使能
constexpr uint16_t kCtrlRe = 0x0004;  // CTLR1: 接收使能（模板留口，暂时没用）
constexpr uint16_t kStatTxE = 0x0080; // STATR: 发送数据寄存器空

// 等不到 TXE 就放弃：故障可能发生在串口初始化之前或异常上下文里，
// 死等会让故障现场永远停不下来。约 2 万次循环 ≈ 0.5ms @144MHz。
constexpr uint32_t kTxGuard = 20000u;

bool s_offline = false;  // 一旦等超时就不再重试，避免每次都卡

inline bool WaitTxEmpty() {
    if (s_offline) return false;
    uint32_t guard = kTxGuard;
    while ((USART1->STATR & kStatTxE) == 0) {
        if (--guard == 0u) {
            s_offline = true;
            return false;
        }
    }
    return true;
}

}  // namespace

auto Serial::Init (uint32_t baud) -> void {
    if (baud == 0) {
        s_offline = true;
        return;
    }

    RCC->APB2PCENR |= (kApb2Iopa | kApb2Usart1);

    // PA9 = 复用推挽 50MHz：CFGHR 的 bit[7:4]，MODE=11 CNF=10 -> 0xB
    GPIOA->CFGHR = (uint32_t) ((GPIOA->CFGHR & ~(0xFu << 4)) | (0xBu << 4));

    // BRR = fCK / baud，低 4 位是 1/16 小数（和 USART_Init 的 16 倍采样算法等价）
    const uint32_t prescaler = (RCC->CFGR0 >> 11) & 7u;
    const uint32_t pclk2 = SystemCoreClock >> (prescaler >= 4u ? prescaler - 3u : 0u);
    const uint32_t div = (pclk2 + (baud >> 1)) / baud;
    if (div < 16u || div > UINT16_MAX) {
        s_offline = true;
        return;
    }

    USART1->CTLR1 = 0;                 // 改配置前先关
    USART1->BRR   = (uint16_t) div;
    USART1->CTLR2 = 0;                 // 1 位停止位
    USART1->CTLR3 = 0;                 // 无流控
    USART1->CTLR1 = (kCtrlUe | kCtrlTe | kCtrlRe);

    s_offline = false;
}

auto Serial::Put (char c) -> void {
    if (!WaitTxEmpty()) return;
    USART1->DATAR = (uint16_t) c;
}

auto Serial::Str (const char *s) -> void {
    if (s == nullptr) return;
    while (*s != '\0') {
        Put (*s++);
    }
}

auto Serial::Dec (uint32_t v) -> void {
    uint32_t base = 1;
    while ((v / base) >= 10u && base < 1000000000u) {
        base *= 10u;
    }
    for (;;) {
        Put ((char) ('0' + (v / base)));
        v %= base;
        if (base == 1u) break;
        base /= 10u;
    }
}

auto Serial::Hex (uint32_t v, uint8_t digits) -> void {
    if (digits == 0u) return;
    if (digits > 8u) digits = 8u;
    for (int8_t shift = (int8_t) ((digits - 1u) * 4u); shift >= 0; shift -= 4) {
        uint8_t nibble = (uint8_t) ((v >> shift) & 0xFu);
        Put ((char) ((nibble < 10u) ? ('0' + nibble) : ('A' + nibble - 10u)));
    }
}