#include "Watchdog.hpp"

#include "FreeRTOS.h"
#include "task.h"
#include "Utils/Fault.hpp"
#include "Utils/Module.hpp"
#include "ch32v20x_iwdg.h"
#include "ch32v20x_rcc.h"
#include "debug.h"

namespace {
TaskHandle_t s_task = nullptr;
}

void Watchdog::Init () {
    if (RCC_GetFlagStatus (RCC_FLAG_IWDGRST) == SET) {
        Fault::Report (Fault::WatchdogReset, __LINE__);
        RCC_ClearFlag();
    }

    RCC_LSICmd (ENABLE);
    for (unsigned attempt = 0; attempt < 20; ++attempt) {
        if (RCC_GetFlagStatus (RCC_FLAG_LSIRDY) == SET) return;
        Delay_Ms (1);
    }
    Fault::Panic (Fault::WatchdogInit, __LINE__);
}

void Watchdog::Run () {
    // 记下自己的句柄，Kick() 通过任务通知喂狗
    s_task = xTaskGetCurrentTaskHandle();

    // About two seconds at a nominal 40 kHz LSI. Allow for LSI tolerance.
    IWDG_WriteAccessCmd (IWDG_WriteAccess_Enable);
    IWDG_SetPrescaler (IWDG_Prescaler_64);
    IWDG_SetReload (1249);
    for (unsigned attempt = 0; attempt < 20; ++attempt) {
        if ((IWDG->STATR & (IWDG_FLAG_PVU | IWDG_FLAG_RVU)) == 0) {
            IWDG_ReloadCounter();
            IWDG_Enable();
            for (;;) {
                if (ulTaskNotifyTake (pdTRUE, portMAX_DELAY) != 0) IWDG_ReloadCounter();
            }
        }
        vTaskDelay (1);
    }
    Fault::Panic (Fault::WatchdogInit, __LINE__);
}

void Watchdog::Kick () {
    if (s_task != nullptr) xTaskNotifyGive (s_task);
}

MODULE_REGISTER (Watchdog, 10);