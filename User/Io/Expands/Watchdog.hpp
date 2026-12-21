#pragma once

#include "FreeRTOS.h"
#include "task.h"

#include "Cfg.hpp"

/**
 * @brief 独立看门狗任务
 *
 * 作为模块自动注册：任务名 IWDG、优先级 7、栈 192 字；`Cfg::EnableWatchdog`
 * 为 false 时整个模块不注册（不初始化 LSI，也不创建任务）。
 *
 * `Init()` 在调度器启动前打开 LSI 并检查上次是否为 IWDG 复位；`Run()` 配置
 * IWDG 后只在收到任务通知时重装计数器；其它模块调用 `Kick()` 通知喂狗。
 */
class Watchdog {
  public:
    static constexpr const char *TaskName = "IWDG";
    static constexpr UBaseType_t Priority = 7;
    static constexpr uint32_t StackWords = 192;
    static constexpr bool Enabled = Cfg::EnableWatchdog;

    static void Init ();
    static void Run ();
    static void Kick ();
};