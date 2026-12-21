#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * @brief 全局编译期开关
 *
 * VerboseBoot：框架启动日志（设备清单、引脚占用、故障打印细节）。
 *   开机调板子时打开；出厂固件关掉，能省掉一堆格式化和字符串。
 */
namespace Cfg {

constexpr bool VerboseBoot = true;
constexpr bool EnableWatchdog = true;
constexpr uint32_t Esp8266Baud = 115200;

/** 模块注册表容量（MODULE_REGISTER 的数量上限） */
constexpr size_t MaxModules = 16;

/** 注册表容量（只影响 4 字节/项） */
constexpr size_t MaxGpioPins = 12;

/** 引脚 / 外设占用登记容量 */
constexpr size_t MaxPinClaims = 12;
constexpr size_t MaxPeripheralClaims = 4;

}  // namespace Cfg
