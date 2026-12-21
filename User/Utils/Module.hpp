#pragma once

#include <stddef.h>
#include <stdint.h>
#include <type_traits>

#include "FreeRTOS.h"
#include "task.h"
#include "Utils/Task.hpp"

/**
 * @file Module.hpp
 * @brief 模块注册表：写一个类加一行 MODULE_REGISTER，就能自动完成初始化和建任务
 *
 * 模块是一个带静态成员的类（单例式），按需提供：
 *   - `static void Init()`：调度器启动前调用（可选）
 *   - `static void Run()`：任务入口（可选）。声明后会按 `StackWords` 自动创建
 *     静态任务，还需要 `Priority`（0..configMAX_PRIORITIES-1）和
 *     `TaskName`（任务名，最长 7 个字符）
 *   - `static constexpr bool Enabled = ...`：为 false 时整个模块不注册（可选）
 *
 * 在模块的 .cpp 里用 `MODULE_REGISTER(Type, Order)` 登记，`Order` 越小越早。
 * 登记发生在 `RuntimeInit()` 执行 C++ 初始化表时，不需要修改 Board.cpp，
 * 也不用维护模块清单。
 *
 * @code
 * // User/App/Blinker.cpp
 * class Blinker {
 *   public:
 *     static constexpr const char *TaskName = "Blink";
 *     static constexpr UBaseType_t Priority = 2;
 *     static constexpr uint32_t StackWords = 192;
 *
 *     static void Init() { ... }       // 可选，调度器启动前执行
 *     static void Run() { ... }        // 可选，任务入口
 * };
 *
 * MODULE_REGISTER (Blinker, 40);
 * @endcode
 *
 * `Board::Init()` 调用 `Module::InitAll()`，`Board::StartTasks()` 调用
 * `Module::StartAll()`。
 */
namespace Module {

/**
 * @brief 一条模块登记：名字、排序值和初始化/建任务两个钩子
 */
struct Descriptor {
    const char *name;      ///< 模块名，由宏里的类名生成
    const char *taskName;  ///< 任务名；没有任务时为 nullptr
    uint8_t order;         ///< 初始化与建任务的顺序，越小越早
    void (*init)();        ///< 初始化钩子，可为 nullptr
    void (*start)();       ///< 建任务钩子，可为 nullptr
};

namespace Detail {

template <typename T, typename = void>
struct HasInit : std::false_type {};

template <typename T>
struct HasInit<T, std::void_t<decltype (T::Init ())>> : std::true_type {};

template <typename T, typename = void>
struct HasRun : std::false_type {};

template <typename T>
struct HasRun<T, std::void_t<decltype (T::Run ())>> : std::true_type {};

template <typename T, typename = void>
struct EnabledOf : std::true_type {};

template <typename T>
struct EnabledOf<T, std::void_t<decltype (T::Enabled)>> : std::bool_constant<T::Enabled> {};

template <typename T>
void InitThunk () {
    T::Init ();
}

template <typename T>
void RunThunk (void *) {
    T::Run ();
}

/// 每个带任务的模块独占一份静态存储（栈 + TCB），位于 .bss
template <typename T>
inline Task::Storage<T::StackWords> taskStorage{};

template <typename T>
void StartThunk () {
    taskStorage<T>.template Start<&RunThunk<T>> (T::TaskName, nullptr, T::Priority);
}

template <typename T>
Descriptor MakeDescriptor (uint8_t order, const char *name) {
    Descriptor descriptor{};
    descriptor.name = name;
    descriptor.order = order;

    if constexpr (HasInit<T>::value) {
        descriptor.init = &InitThunk<T>;
    }

    if constexpr (HasRun<T>::value) {
        static_assert (T::Priority < configMAX_PRIORITIES,
                       "Module priority exceeds configMAX_PRIORITIES");
        static_assert (T::StackWords >= configMINIMAL_STACK_SIZE,
                       "Module stack must meet the project minimum");
        descriptor.taskName = T::TaskName;
        descriptor.start = &StartThunk<T>;
    }

    return descriptor;
}

}  // namespace Detail

/**
 * @brief 登记一条模块，由 `MODULE_REGISTER` 在静态初始化阶段调用
 * @note 表满时不会立即停机（此时串口还没初始化），留到 `InitAll()` 报告故障码 18
 */
void Register (const Descriptor &descriptor);

/// 按 `order` 升序调用所有模块的 `Init()`，可重复调用（只执行一次）
void InitAll();

/// 按 `order` 升序调用所有带任务模块的建任务钩子，可重复调用（只执行一次）
void StartAll();

/// 已登记的模块数量
size_t Count();

/// 打印模块清单（仅 `Cfg::VerboseBoot` 为真时输出）
void Report();

/// 静态注册器：`MODULE_REGISTER` 展开成它的一个全局对象
template <typename T>
struct Registrar {
    Registrar (uint8_t order, const char *name) {
        if constexpr (Detail::EnabledOf<T>::value) {
            Register (Detail::MakeDescriptor<T> (order, name));
        }
    }
};

}  // namespace Module

#define MODULE_JOIN_(a, b) a##b
#define MODULE_JOIN(a, b) MODULE_JOIN_(a, b)

/**
 * @brief 在模块的 .cpp 中登记模块，并指定初始化顺序（越小越早）
 * @param Type  模块类名（可以带命名空间）
 * @param Order 顺序值，0..255
 */
#define MODULE_REGISTER(Type, Order)                                                               \
    namespace {                                                                                    \
        [[maybe_unused]] const ::Module::Registrar<Type> MODULE_JOIN (g_module_, __LINE__) (       \
            static_cast<uint8_t> (Order), #Type);                                                  \
    }
