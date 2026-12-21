#pragma once

#include <stddef.h>
#include <stdint.h>

namespace Esp8266 {

// USART2, PA2 TX and PA3 RX. One task reads and one task writes.
void Init();
size_t Read (uint8_t *data, size_t size);
size_t TryWrite (const uint8_t *data, size_t size);

}  // namespace Esp8266
