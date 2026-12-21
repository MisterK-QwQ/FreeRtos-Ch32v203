#include "Fault.hpp"

#include "ch32v20x.h"
#include "Serial.hpp"

#ifndef FAULT_POLICY_RESET
    #define FAULT_POLICY_RESET 0  // 0 = 停机挂调试器，1 = NVIC_SystemReset()
#endif

namespace {
Fault::Code s_code = Fault::None;
bool s_inPanic = false;  // 故障处理中再次故障时直接停机，避免无限递归
}  // namespace

auto Fault::LastCode() -> Code {
    return s_code;
}

void Fault::Report (Code code, uint32_t line) {
    Serial::Str ("[fault ");
    Serial::Dec ((uint32_t) code);
    Serial::Str (" at ");
    Serial::Dec (line);
    Serial::Str ("]\r\n");
}

[[noreturn]] void Fault::Panic (Code code, uint32_t line) {
    __disable_irq();
    if (s_inPanic) {
        while (true) __NOP();   // 已经在打故障，再进来就没法救了
    }
    s_inPanic = true;
    s_code = code;

    // 只打 "码 + 行号"，不打任何文案
    Report (code, line);

#if FAULT_POLICY_RESET
    NVIC_SystemReset();
#endif
    while (true) __NOP();
}

/**
 * @brief 给 FreeRTOSConfig.h 的 ASSERT / configASSERT 用（C 链接）
 *        只在配置文件里声明，避免它去包含 C++ 头
 */
extern "C" void Fault_Panic (unsigned int code, unsigned long line) {
    Fault::Panic (static_cast<Fault::Code> (code), static_cast<uint32_t> (line));
}