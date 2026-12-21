#include "Board.hpp"

#include "App/Telemetry.hpp"
#include "Cfg.hpp"
#include "Expands/Esp8266.hpp"
#include "Expands/Watchdog.hpp"
#include "PinClaim.hpp"
#include "Utils/Serial.hpp"
#include "Utils/Task.hpp"
#include "debug.h"

namespace {

Telemetry::Context telemetryContext{};
// 192 words (768 B) overflowed once the JSON echo and the 128-byte line
// buffer were on the frame. 512 words leaves headroom for the parser too.
Task::Storage<512> telemetryTask;
Task::Storage<192> watchdogTask;

}  // namespace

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

    if constexpr (Cfg::EnableWatchdog) Watchdog::Init();
    Esp8266::Init();

    if constexpr (Cfg::VerboseBoot) {
        PinClaim::Report();
    }
}

void Board::StartTasks() {
    if constexpr (Cfg::EnableWatchdog) {
        telemetryContext.watchdogTask = watchdogTask.Start<Watchdog::Run> ("IWDG", nullptr, 7);
    }
    telemetryTask.Start<Telemetry::Run> ("Status", &telemetryContext, 6);
}
