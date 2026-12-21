#include "Board.hpp"

#include "Cfg.hpp"
#include "Io/PinClaim.hpp"
#include "Utils/Module.hpp"
#include "Utils/Serial.hpp"
#include "debug.h"

void Board::Init() {
    NVIC_PriorityGroupConfig (NVIC_PriorityGroup_1);
    SystemCoreClockUpdate();
    Delay_Init();

    Serial::Init (115200);
    PinClaim::Claim (GPIOA, GPIO_Pin_9, "Serial.tx");
    PinClaim::ClaimPeripheral (USART1, "Serial");

    if constexpr (Cfg::VerboseBoot) {
        Serial::Str ("boot\r\n");
    }

    // 各模块（看门狗、ESP8266EX 等）的初始化在这里按 order 顺序执行。
    Module::InitAll();

    if constexpr (Cfg::VerboseBoot) {
        PinClaim::Report();
        Module::Report();
    }
}

void Board::StartTasks() {
    // 带 Run() 的模块在这里创建静态任务，顺序同样按 order 排列。
    Module::StartAll();
}