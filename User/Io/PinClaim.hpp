#pragma once
#include <stddef.h>
#include <stdint.h>

#include "ch32v20x.h"

/**
 * @brief 引脚 / 外设占用登记
 *
 * 目的只有一个：把"两个设备抢同一个引脚/外设"从运行时花屏、静默失效
 * 变成启动期一条明确的故障信息。驱动在初始化总线/引脚时登记自己用到的资源。
 */
namespace PinClaim {

/** 按位登记一段引脚；pins 传 GPIO_Pin_x | GPIO_Pin_y */
auto Claim (GPIO_TypeDef* port, uint16_t pins, const char* owner) -> void;

/** 外设占用（SPIx / I2Cx / TIMx / ADCx 的基地址） */
auto ClaimPeripheral (const void* base, const char* owner) -> void;

/** 清空登记表 */
auto Reset() -> void;

/** 只在 Cfg::VerboseBoot 打开时打印 */
auto Report() -> void;

}  // namespace PinClaim
