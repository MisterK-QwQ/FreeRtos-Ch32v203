#include "Esp8266.hpp"

#include "Cfg.hpp"

#include "FreeRTOS.h"
#include "stream_buffer.h"
#include "Io/PinClaim.hpp"
#include "Utils/Fault.hpp"
#include "Utils/Module.hpp"
#include "ch32v20x_conf.h"

namespace {

constexpr size_t kRxCapacity = 128;
StaticStreamBuffer_t rxControl{};
uint8_t rxStorage[kRxCapacity + 1]{};
StreamBufferHandle_t rx = nullptr;

}  // namespace

void Esp8266::Init () {
    PinClaim::Claim (GPIOA, GPIO_Pin_2 | GPIO_Pin_3, "ESP8266EX UART");
    PinClaim::ClaimPeripheral (USART2, "ESP8266EX UART");
    rx = xStreamBufferCreateStatic (sizeof rxStorage, 1, rxStorage, &rxControl);
    if (rx == nullptr) Fault::Panic (Fault::BadArg, __LINE__);

    RCC_APB2PeriphClockCmd (RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd (RCC_APB1Periph_USART2, ENABLE);
    GPIO_InitTypeDef tx{GPIO_Pin_2, GPIO_Speed_50MHz, GPIO_Mode_AF_PP};
    GPIO_InitTypeDef input{GPIO_Pin_3, GPIO_Speed_50MHz, GPIO_Mode_IPU};
    GPIO_Init (GPIOA, &tx);
    GPIO_Init (GPIOA, &input);

    USART_InitTypeDef serial{};
    USART_StructInit (&serial);
    serial.USART_BaudRate = Cfg::Esp8266Baud;
    USART_Init (USART2, &serial);
    USART_Cmd (USART2, ENABLE);
    USART_ITConfig (USART2, USART_IT_RXNE, ENABLE);
    NVIC_SetPriority (USART2_IRQn, 0xF0);
    NVIC_EnableIRQ (USART2_IRQn);
}

size_t Esp8266::Read (uint8_t *data, size_t size) {
    if (rx == nullptr || data == nullptr || size == 0) return 0;
    return xStreamBufferReceive (rx, data, size, 0);
}

size_t Esp8266::TryWrite (const uint8_t *data, size_t size) {
    if (rx == nullptr || data == nullptr) return 0;
    size_t sent = 0;
    while (sent < size && (USART2->STATR & USART_FLAG_TXE) != 0) {
        USART_SendData (USART2, data[sent++]);
    }
    return sent;
}

extern "C" void USART2_IRQHandler() __attribute__((interrupt()));

extern "C" void USART2_IRQHandler() {
    const uint16_t status = USART2->STATR;
    const uint8_t value = static_cast<uint8_t> (USART2->DATAR);
    if ((status & USART_FLAG_RXNE) != 0 && (status & (USART_FLAG_FE | USART_FLAG_NE)) == 0) {
        BaseType_t shouldYield = pdFALSE;
        xStreamBufferSendFromISR (rx, &value, 1, &shouldYield);
        portYIELD_FROM_ISR (shouldYield);
    }
}

MODULE_REGISTER (Esp8266, 20);