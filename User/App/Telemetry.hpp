#pragma once

#include "FreeRTOS.h"
#include "task.h"

/**
 * @brief 默认状态任务：轮询 ESP8266EX 串口、按行解析并转发到 USART1
 *
 * 作为模块自动注册：任务名 Status、优先级 6、栈 512 字。
 * 每 5 ms 轮询一次接收缓冲，每 500 ms 调用 Watchdog::Kick() 喂狗。
 */
class Telemetry {
  public:
    static constexpr const char *TaskName = "Status";
    static constexpr UBaseType_t Priority = 6;
    static constexpr uint32_t StackWords = 512;

    static void Run ();
};