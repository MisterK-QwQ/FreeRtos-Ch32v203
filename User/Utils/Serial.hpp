#pragma once
#include <stdint.h>

/**
 * @file Serial.hpp
 * @brief 只发不收的极简串口输出（USART1 / PA9 TX，8N1）
 *
 * 存在的理由：newlib 的 printf 链在这颗片子上要 6.5KB（`_vfprintf_r` /
 * `__udivdi3` / stdio 缓冲一整套）。这里只做“打字符串 + 打整数”，约 300B，
 * 够故障码和自检输出。
 *
 * 需要临时格式化打印时，把 `main` 里的 `Serial::Init` 换成 `USART_Printf_Init`
 * 并直接用 `printf`，代价是体积回到 15KB 档。
 *
 * 前提：APB2 分频为 1（`system_ch32v20x.c` 里 PPRE2_DIV1），`BRR` 直接用
 * `SystemCoreClock` 算；分频不为 1 时波特率会算错。
 *
 * @warning 阻塞式、非线程安全：不要在中断里调用，多任务同时打印会串字符。
 * @note 一旦某次等待 TXE 超时（约 0.5ms @96MHz），模块自锁为“离线”，
 *       后续输出全部静默丢弃，直到再次调用 `Init()` 才恢复。
 */
namespace Serial {

/**
 * @brief 初始化 USART1，把 PA9 配成复用推挽 50MHz（CFGHR bit[7:4] = 0xB）
 *
 * @param baud 目标波特率，例如 115200；传 0 表示主动关闭本模块输出
 *
 * @return 无返回值。分频值落在 16..65535 之外时置为离线：
 *         不停机也不打印，只是之后 `Put/Str/Dec/Hex` 全部变成空操作。
 *
 * @note 建议先 `PinClaim::Claim (GPIOA, GPIO_Pin_9, "Serial.tx")`，
 *       避免和其他设备抢同一只脚。
 * @code
 * Serial::Init (115200);
 * Serial::Str ("boot\r\n");
 * @endcode
 */
void Init (uint32_t baud);

/**
 * @brief 发送一个字节：先等 TXE 就绪，再写 DATAR
 *
 * @param c 要发送的字符
 * @return 无返回值；离线或等待超时时该字节被丢弃
 */
void Put (char c);

/**
 * @brief 发送以 NUL 结尾的字符串
 *
 * @param s 字符串指针；传 nullptr 直接返回，不会解引用空指针
 * @return 无返回值
 * @note 逐字节调用 `Put`，长字符串会整段阻塞
 */
void Str (const char *s);

/**
 * @brief 发送 u32 的十进制表示
 *
 * @param v 待输出的值；0 输出 `0`，无前导零、无符号
 * @return 无返回值
 * @code
 * Serial::Str ("stations=");
 * Serial::Dec (count);
 * Serial::Str ("\r\n");
 * @endcode
 */
void Dec (uint32_t v);

/**
 * @brief 发送 u32 的十六进制表示（大写，无 0x 前缀）
 *
 * @param v      待输出的值
 * @param digits 输出位数，1..8；传 0 表示不输出，超过 8 会被截到 8
 * @return 无返回值
 * @code
 * Serial::Hex ((uint32_t) (uintptr_t) GPIOA);   // 外设基地址，如 "40010800"
 * Serial::Hex (GPIO_Pin_5, 4);                  // 引脚掩码，如 "0020"
 * @endcode
 */
void Hex (uint32_t v, uint8_t digits = 8);

}  // namespace Serial
