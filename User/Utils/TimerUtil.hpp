#pragma once
#include "FreeRTOS.h"
#include "ch32v20x_conf.h"
#include "task.h"

/**
 * @file TimerUtil.hpp
 * @brief 一块“秒表”，时基统一走 FreeRTOS tick（1kHz，1 tick = 1ms）
 *
 * 旧版自己抢 SysTick（WCH 的 FreeRTOS 端口正是拿 SysTick 出 tick），
 * 一旦有人调用就把调度器打死。现在只包装 `xTaskGetTickCount`，
 * 全工程只有一条时基，也不再多占一个定时器。
 *
 * 三组独立的基准，别混用：
 *   - `windowMS`：`hasTimePassed` / `getWindowElapsedTime` 用（手动 `resetTimeWindow`）
 *   - `lastMS`  ：`hasTimedElapsed` 用（可传 `reset = true` 自动重装）
 *   - `baseMS`  ：`isBaseTimeElapsed` / `getBaseElapsedTime` 用（一次性长计时）
 *   - `diffStartMS`：`getDifference` / `setDifference` 用
 *
 * @warning 所有方法都要求调度器已经启动；启动前 tick 恒为 0。
 * @note 内部全是 `uint32_t` 减法，靠无符号回绕，49.7 天溢出也安全。
 * @note 编译期要求 `TickType_t` 是 32 位、且 `1000 % configTICK_RATE_HZ == 0`，
 *       改成 1024Hz 之类会直接编译失败。
 *
 * @code
 * TimerUtil heartbeat;                       // 构造时把 4 个基准全设为当前 ms
 * for (;;) {
 *     if (heartbeat.hasTimedElapsed (500, true)) {   // 每 500ms 命中一次并自动重装
 *         xTaskNotifyGive (watchdogTask);
 *     }
 *     vTaskDelayUntil (&wake, pdMS_TO_TICKS (5));
 * }
 * @endcode
 */
class TimerUtil {
    static_assert (sizeof(TickType_t) == sizeof(uint32_t) && 1000u % configTICK_RATE_HZ == 0,
                   "TimerUtil requires a 32-bit tick and whole milliseconds per tick");

  private:
    uint32_t lastMS = 0;
    uint32_t baseMS = 0;
    uint32_t diffStartMS = 0;
    uint32_t windowMS = 0;

    static uint32_t tickToMs (TickType_t ticks) {
        return static_cast<uint32_t> (ticks) * static_cast<uint32_t> (portTICK_PERIOD_MS);
    }

  public:
    /**
     * @brief 构造：把四个基准都设成当前毫秒数
     * @note 在任务里构造（`TimerUtil t;`）就是“从这一刻开始计时”。
     */
    TimerUtil() noexcept {
        const uint32_t now = getCurrentMs();
        lastMS = now;
        baseMS = now;
        diffStartMS = now;
        windowMS = now;
    }

    /**
     * @brief 读当前毫秒数（静态，不需要对象）
     * @return 开机以来的毫秒数，约 49.7 天回绕一圈
     */
    static uint32_t getCurrentMs() {
        return tickToMs (xTaskGetTickCount());
    }

    /**
     * @brief 判断时间窗口（`windowMS`）是否已经过去 `ms` 毫秒
     * @param ms 窗口长度，单位毫秒
     * @return true 已到期；false 还没到
     * @note 不会自动重置；要下一轮请自己调 `resetTimeWindow()`。
     */
    bool hasTimePassed (uint32_t ms) {
        return (getCurrentMs() - windowMS) >= ms;
    }

    /**
     * @brief 读当前毫秒数（实例版，等价于 `getCurrentMs()`）
     * @return 当前毫秒数
     */
    uint32_t getTime() {
        return getCurrentMs();
    }

    /**
     * @brief 把“差值起点”设为现在，用于 `getDifference`
     * @return 无返回值
     */
    void resetDiffStart() {
        diffStartMS = getTime();
    }

    /**
     * @brief 从“差值起点”到现在经过了多少毫秒
     * @return 累计毫秒数
     */
    uint32_t getDifference() {
        return getTime() - diffStartMS;
    }

    /**
     * @brief 直接指定已累计的时间，等价于“把起点往回挪”
     * @param difference 想伪造的累计值，单位毫秒
     * @return 无返回值
     * @note 用于把计时器接到外部时间戳（例如从 RTC 恢复）。
     */
    void setDifference (uint32_t difference) {
        diffStartMS = getTime() - difference;
    }

    /**
     * @brief 重置时间窗口：`windowMS` 和 `lastMS` 一起设为现在
     * @return 无返回值
     * @note 会把 `hasTimePassed` 和 `hasTimedElapsed` 两条线同时清零。
     */
    void resetTimeWindow() {
        windowMS = getCurrentMs();
        lastMS = windowMS;
    }

    /**
     * @brief 时间窗口已经过去多久
     * @return 距上次 `resetTimeWindow` 的毫秒数
     */
    uint32_t getWindowElapsedTime() {
        return getCurrentMs() - windowMS;
    }

    /**
     * @brief 相对 `lastMS` 是否已经过了 `time` 毫秒（周期任务最常用）
     *
     * @param time  周期长度，单位毫秒
     * @param reset true = 命中后顺带 `resetTimeWindow()`，做定周期用；
     *              false = 只查询，不改变基准
     * @return true 已到期；false 还没到
     *
     * @code
     * if (tick.hasTimedElapsed (1000, true)) { Serial::Str ("1s\r\n"); }
     * @endcode
     */
    bool hasTimedElapsed (uint32_t time, bool reset = false) {
        const uint32_t currMs = getCurrentMs();
        if ((currMs - lastMS) >= time) {
            if (reset) resetTimeWindow();
            return true;
        }
        return false;
    }

    /**
     * @brief 把长计时基准（`baseMS`）设为现在
     * @return 无返回值
     */
    void resetBaseTime() {
        baseMS = getCurrentMs();
    }

    /**
     * @brief 相对 `baseMS` 是否已过 `milliseconds` 毫秒
     * @param milliseconds 阈值，单位毫秒
     * @return true 已超过；false 未到
     * @note 只查询、不重置，适合“跑满 N 秒后做一次某事”的判定。
     */
    bool isBaseTimeElapsed (uint32_t milliseconds) {
        return (getCurrentMs() - baseMS) >= milliseconds;
    }

    /**
     * @brief 从 `baseMS` 到现在经过的毫秒数
     * @return 累计毫秒数
     */
    uint32_t getBaseElapsedTime() {
        return getCurrentMs() - baseMS;
    }
};
