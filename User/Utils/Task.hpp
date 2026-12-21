#pragma once

#include "FreeRTOS.h"
#include "task.h"
#include "Fault.hpp"
#include "FnTraits.hpp"

/**
 * @file Task.hpp
 * @brief 静态任务：栈和 TCB 放在你声明的对象里，不碰堆
 *
 * 本工程关闭了动态分配（`configSUPPORT_DYNAMIC_ALLOCATION = 0`），
 * 所以每个任务都要一份 `Task::Storage<栈字数>` 静态存储：
 *
 *   - 一个 `Storage` 对象里同时放 `StaticTask_t` 和 `StackType_t[]`
 *   - 必须声明在命名空间作用域（不能放任务栈上），生命周期覆盖整个运行期
 *   - 一个对象只能 `Start` 一次，重复启动会产生故障码 8
 *
 * @code
 * // Board.cpp 的匿名命名空间
 * Task::Storage<512> telemetryTask;
 *
 * // Board::StartTasks()
 * telemetryTask.Start<Telemetry::Run> ("Status", &telemetryContext, 6);
 * @endcode
 *
 * @note 栈深度单位是**字**（4 字节）：`Storage<192>` 只有 768 字节。
 *       任务入口里别放大缓冲（>128B 的数组、格式化成 200 字节的 JSON），
 *       要么挪到 `.bss`，要么把栈加大。
 */
namespace Task {
namespace Detail {

/// 由入口函数签名 `void Entry (T *)` 推出上下文类型 `T`
template <auto Entry>
using Context = Utils::ParameterOf<Entry>;

/// 统一的任务外壳：先把 void* 还原成真实上下文再调入口，入口返回即报故障码 14
template <auto Entry>
void Run (void *context) {
    Entry (static_cast<Context<Entry> *> (context));
    Fault::Panic (Fault::Code::TaskReturned, __LINE__);
}

}  // namespace Detail

/**
 * @brief 一份静态任务存储：栈 + TCB，全部算进 `.bss`
 *
 * @tparam StackWords 栈深度，单位是字（4 字节），下限 `configMINIMAL_STACK_SIZE`
 */
template <uint32_t StackWords>
class Storage {
    static_assert (StackWords >= configMINIMAL_STACK_SIZE,
                   "Task stack must meet the project minimum");

  public:
    Storage() = default;
    Storage (const Storage &) = delete;
    Storage &operator= (const Storage &) = delete;

    /**
     * @brief 用这份存储创建任务，调度器启动后开始跑
     *
     * @tparam Entry  任务入口，签名必须是 `void Entry (T *)`；`T` 由这里自动推导
     * @param name    任务名，最长 `configMAX_TASK_NAME_LEN`（本工程 8）字符，
     *                调试器里 `uxTaskGetSystemState` 和栈溢出钩子都靠它认任务
     * @param context 传给入口的上下文指针，必须是 `T*`；入口无参数时传 `nullptr`
     * @param priority FreeRTOS 优先级，0..`configMAX_PRIORITIES - 1`（本工程 0..7）
     *
     * @return 任务句柄，可用于 `xTaskNotifyGive`、`uxTaskGetStackHighWaterMark`
     *
     * @note 失败路径全部是停机而不是返回错误：
     *       - 已经启动过、或 `priority` 越界 → `Code::BadArg`
     *       - `xTaskCreateStatic` 返回空 → `Code::TaskCreate`
     * @code
     * context.watchdogTask = watchdogTask.Start<Watchdog::Run> ("IWDG", nullptr, 7);
     * @endcode
     */
    template <auto Entry>
    TaskHandle_t Start (const char *name, Detail::Context<Entry> *context, UBaseType_t priority) {
        if (started_ || priority >= configMAX_PRIORITIES) {
            Fault::Panic (Fault::Code::BadArg, __LINE__);
        }

        started_ = true;
        const TaskHandle_t task = xTaskCreateStatic (&Detail::Run<Entry>, name, StackWords,
                                                      const_cast<void *> (static_cast<const volatile void *> (context)),
                                                      priority, stack_, &control_);
        if (task == nullptr) {
            Fault::Panic (Fault::Code::TaskCreate, __LINE__);
        }
        return task;
    }

  private:
    StaticTask_t control_{};
    alignas(portBYTE_ALIGNMENT) StackType_t stack_[StackWords]{};
    bool started_ = false;
};

}  // namespace Task
