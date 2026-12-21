#pragma once

#include "FreeRTOS.h"
#include "task.h"

namespace Telemetry {

struct Context {
    TaskHandle_t watchdogTask = nullptr;
};

void Run (Context *context);

}  // namespace Telemetry
