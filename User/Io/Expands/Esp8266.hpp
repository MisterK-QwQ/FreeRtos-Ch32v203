#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @brief ESP8266EX 串口（USART2，PA2 TX / PA3 RX，115200 8N1）
 *
 * 作为模块自动注册（顺序 20）：`Init()` 由 `Module::InitAll()` 调用，接收数据
 * 由 USART2 中断写入 128 字节静态 StreamBuffer。一个任务读、一个任务写。
 */
class Esp8266 {
  public:
    static void Init ();
    static size_t Read (uint8_t *data, size_t size);
    static size_t TryWrite (const uint8_t *data, size_t size);
};