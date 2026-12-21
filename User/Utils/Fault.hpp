#pragma once
#include <stdint.h>

/**
 * @file Fault.hpp
 * @brief 统一故障通道：只传“故障码 + 行号”，不塞字符串
 *
 * 设计取舍：
 *   - 定位：行号指到具体调用点，码说明性质，够用
 *   - 省空间：没有 `__FILE__` 全路径、没有消息字面量，一个点位只花几字节
 *
 * 码表就是文档。加新错误只加枚举，不许再塞字符串。
 *
 * `configASSERT` 走的是 C 侧入口 `Fault_Panic`，因为它只能 include C 头。
 */
namespace Fault {

/**
 * @brief 故障码表（串口上只打数字，对照这里看含义）
 *
 * @note 序号是既有日志约定，新增请往后追加。
 *       `ch32v20x_it.c` 里硬编码了 12（HardFault）和 13（Nmi），
 *       改这两个值时必须同步那边。
 */
enum Code : uint8_t {
    None = 0,
    Assert = 1,           ///< 断言失败（FreeRTOS `configASSERT` / `ASSERT`）
    StackOverflow = 2,    ///< `vApplicationStackOverflowHook`，任务栈越界
    MallocFailed = 3,     ///< `vApplicationMallocFailedHook`（静态分配下不触发）
    TaskCreate = 4,       ///< `xTaskCreateStatic` 返回空
    PinConflict = 5,      ///< 引脚被重复占用
    PeriphConflict = 6,   ///< 外设被重复占用
    RegistryFull = 7,     ///< `Gpio` 注册表满（`Cfg::MaxGpioPins`）
    BadArg = 8,           ///< 传了空指针、优先级越界等非法参数
    SchedulerFailed = 9,  ///< `vTaskStartScheduler()` 意外返回
    ClaimTableFull = 10,  ///< 引脚登记表满（`Cfg::MaxPinClaims`）
    PeriphTableFull = 11, ///< 外设登记表满（`Cfg::MaxPeripheralClaims`）
    HardFault = 12,       ///< `HardFault_Handler`：访存/指令异常，以前是静默复位
    Nmi = 13,             ///< `NMI_Handler`：不可屏蔽中断
    TaskReturned = 14,    ///< 任务入口直接 return（应死循环或 `vTaskDelete`）
    WatchdogInit = 16,    ///< IWDG 或 LSI 初始化失败
    WatchdogReset = 17,   ///< 上次复位来自 IWDG（正常记录，不断机）
    ModuleTableFull = 18,  ///< 模块注册表满（Cfg::MaxModules）
};

/**
 * @brief 最近一次故障码（不打印时也能靠调试器读出来）
 * @return 最近一次 `Panic` 的 `Code`；从未 panic 过返回 `Code::None`
 * @note 只有 `Panic` 会更新它，单独调用 `Report` 不会改动这个值。
 */
auto LastCode() -> Code;

/**
 * @brief 打印一条故障记录，但**不停机**
 *
 * @param code 故障码
 * @param line 触发处的 `__LINE__`
 * @return 无返回值；输出形如 `[fault 17 at 14]\r\n`
 *
 * @code
 * if (RCC_GetFlagStatus (RCC_FLAG_IWDGRST) == SET) {
 *     Fault::Report (Fault::WatchdogReset, __LINE__);   // 记录后继续启动
 * }
 * @endcode
 */
void Report (Code code, uint32_t line);

/**
 * @brief 不返回：关中断 → 打一行 `[fault 码 at 行号]` → 记录 → 停机
 *
 * @param code 故障码
 * @param line 触发处的 `__LINE__`
 * @return 不会返回（`[[noreturn]]`）
 *
 * @note 重入保护：已经在 panic 中再次进入时直接死循环，不再打印第二次。
 * @note 编译期宏 `FAULT_POLICY_RESET`：0 = 原地停机（默认，方便调试器接管），
 *       1 = 调 `NVIC_SystemReset()`，适合现场无人值守。
 * @code
 * if (s_count >= Cfg::MaxGpioPins) Fault::Panic (Fault::Code::RegistryFull, __LINE__);
 * @endcode
 */
[[noreturn]] void Panic (Code code, uint32_t line);

}  // namespace Fault
