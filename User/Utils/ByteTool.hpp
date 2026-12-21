#pragma once

#ifndef BYTE_TOOL_ENABLE
    #define BYTE_TOOL_ENABLE 1
#endif

#if BYTE_TOOL_ENABLE

#include <stddef.h>
#include <stdint.h>
#include <type_traits>

/**
 * @file ByteTool.hpp
 * @brief 字节层小工具：HEX 编解码、可打印化、按字节序读写整数
 *
 * 全部是“调用方给缓冲区”的纯函数，不分配内存、不用异常。
 * 失败一律返回 `false` 且**不写坏**调用方的缓冲区（`DecodeHex` 是先校验再写）。
 *
 * 想整体关掉：在 `build_flags` 里加 `-DBYTE_TOOL_ENABLE=0`。
 *
 * @code
 * uint8_t frame[] = {0x01, 0x02, 0xFF};
 * char hex[7];
 * ByteTool::EncodeHex (frame, 3, hex, sizeof hex);     // "0102FF"
 *
 * uint32_t window;
 * ByteTool::ReadUInt<ByteTool::Endian::Big> (frame, 4, window);   // 大端取 u32
 * @endcode
 */
namespace ByteTool {

/**
 * @brief 字节序选择，用在 `ReadUInt` / `WriteUInt` 的模板参数上
 * @code
 * ByteTool::ReadUInt<ByteTool::Endian::Little> (buf, len, value);
 * @endcode
 */
enum class Endian { Little, Big };

namespace Detail {

/**
 * @brief 单个十六进制字符转数值
 * @param digit '0'-'9' / 'A'-'F' / 'a'-'f'
 * @return 0..15；非法字符返回 -1
 */
constexpr int HexValue (char digit) {
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    return -1;
}

}  // namespace Detail

/**
 * @brief 把字节数组编成大写、无空格、以 NUL 结尾的 HEX 字符串
 *
 * @param data     源字节数组；`length == 0` 时允许为 nullptr
 * @param length   字节数
 * @param output   目标缓冲区，写入 `2 * length` 个字符 + 1 个 NUL
 * @param capacity 目标缓冲区总字节数，至少 `2 * length + 1`
 *
 * @return true 成功；false 表示 `output == nullptr`、`capacity == 0`、
 *         容量不够、或 `data` 为空但 `length != 0`（此时缓冲区不动）
 *
 * @code
 * char hex[16];
 * if (ByteTool::EncodeHex (buf, 4, hex, sizeof hex)) Serial::Str (hex);   // "0A1B2C3D"
 * @endcode
 */
[[nodiscard]] inline bool EncodeHex (const uint8_t *data, size_t length,
                                    char *output, size_t capacity) {
    if (output == nullptr || capacity == 0 || length > (capacity - 1) / 2
        || (data == nullptr && length != 0)) return false;

    constexpr char digits[] = "0123456789ABCDEF";
    for (size_t index = 0; index < length; ++index) {
        output[index * 2] = digits[data[index] >> 4];
        output[index * 2 + 1] = digits[data[index] & 0x0Fu];
    }
    output[length * 2] = '\0';
    return true;
}

/**
 * @brief 把连续成对的 HEX 文本解码成字节数组（大小写都认）
 *
 * @param text     源文本，必须严格是 `2 * n` 个十六进制字符，不能有空格或 0x
 * @param length   文本字节数，必须是偶数
 * @param output   目标字节缓冲区
 * @param capacity 目标缓冲区容量（字节数），至少 `length / 2`
 *
 * @return true 成功；false 表示长度为奇数、含非法字符、容量不足、指针为空。
 *         **失败时 `output` 保持不变**（先整体校验，再写）。
 *
 * @note `length == 0` 直接返回 true，缓冲区不动。
 * @code
 * uint8_t bytes[8];
 * if (ByteTool::DecodeHex ("0A1B", 4, bytes, sizeof bytes)) { ... }   // bytes[0]=0x0A
 * @endcode
 */
[[nodiscard]] inline bool DecodeHex (const char *text, size_t length,
                                    uint8_t *output, size_t capacity) {
    if (length == 0) return true;
    if (text == nullptr || output == nullptr || length % 2 != 0 || length / 2 > capacity) {
        return false;
    }
    for (size_t index = 0; index < length; ++index) {
        if (Detail::HexValue (text[index]) < 0) return false;
    }
    for (size_t index = 0; index < length; index += 2) {
        const int high = Detail::HexValue (text[index]);
        const int low = Detail::HexValue (text[index + 1]);
        output[index / 2] = static_cast<uint8_t> ((high << 4) | low);
    }
    return true;
}

/**
 * @brief 把字节数组转成可读文本：可打印 ASCII 原样保留，其余替换成 `.`
 *
 * 用来把原始帧打进日志：`00 01 FF 41` → `..A`，一眼能看出可见字符。
 *
 * @param data     源字节数组；`length == 0` 时允许为 nullptr
 * @param length   字节数
 * @param output   目标缓冲区，写入 `length` 个字符 + 1 个 NUL
 * @param capacity 目标缓冲区总字节数，必须 `> length`（要留 NUL）
 *
 * @return true 成功；false 表示容量不够或参数非法
 *
 * @code
 * char text[64];
 * if (ByteTool::ToPrintableText (buf, n, text, sizeof text)) Serial::Str (text);
 * @endcode
 */
[[nodiscard]] inline bool ToPrintableText (const uint8_t *data, size_t length,
                                          char *output, size_t capacity) {
    if (output == nullptr || length >= capacity || (data == nullptr && length != 0)) {
        return false;
    }
    for (size_t index = 0; index < length; ++index) {
        const uint8_t byte = data[index];
        output[index] = byte >= 0x20u && byte <= 0x7Eu ? static_cast<char> (byte) : '.';
    }
    output[length] = '\0';
    return true;
}

/**
 * @brief 从字节流里按指定字节序读出一个无符号整数
 *
 * @tparam Order 字节序，`Endian::Little` 或 `Endian::Big`
 * @tparam UInt  无符号整型（`uint8_t/16/32/64_t`；`bool` 不允许）
 *
 * @param data   源缓冲区
 * @param length 可用字节数，至少 `sizeof (UInt)`
 * @param value  成功时写入读出结果
 *
 * @return true 成功；false 表示 `data == nullptr` 或字节数不够（`value` 不变）
 *
 * @code
 * uint32_t total;
 * if (ByteTool::ReadUInt<ByteTool::Endian::Little> (frame, 4, total)) { ... }
 * @endcode
 */
template <Endian Order, typename UInt>
[[nodiscard]] bool ReadUInt (const uint8_t *data, size_t length, UInt &value) {
    static_assert (std::is_integral_v<UInt> && std::is_unsigned_v<UInt>
                   && !std::is_same_v<UInt, bool>);
    if (data == nullptr || length < sizeof (UInt)) return false;
    UInt result = 0;
    for (size_t index = 0; index < sizeof (UInt); ++index) {
        const size_t offset = Order == Endian::Little ? index : sizeof (UInt) - 1 - index;
        result |= static_cast<UInt> (data[index]) << (offset * 8);
    }
    value = result;
    return true;
}

/**
 * @brief 按指定字节序把一个无符号整数写进字节流
 *
 * @tparam Order 字节序，`Endian::Little` 或 `Endian::Big`
 * @tparam UInt  无符号整型（`uint8_t/16/32/64_t`；`bool` 不允许）
 *
 * @param value    待写入的整数
 * @param output   目标缓冲区，写入 `sizeof (UInt)` 个字节
 * @param capacity 目标缓冲区容量，至少 `sizeof (UInt)`
 *
 * @return true 成功；false 表示 `output == nullptr` 或容量不足（缓冲区不动）
 *
 * @note 不会维护 NUL，这是二进制帧，不是字符串。
 * @code
 * uint8_t frame[8];
 * ByteTool::WriteUInt<ByteTool::Endian::Big> (0x1234u, frame, sizeof frame);   // 12 34
 * @endcode
 */
template <Endian Order, typename UInt>
[[nodiscard]] bool WriteUInt (UInt value, uint8_t *output, size_t capacity) {
    static_assert (std::is_integral_v<UInt> && std::is_unsigned_v<UInt>
                   && !std::is_same_v<UInt, bool>);
    if (output == nullptr || capacity < sizeof (UInt)) return false;
    for (size_t index = 0; index < sizeof (UInt); ++index) {
        const size_t offset = Order == Endian::Little ? index : sizeof (UInt) - 1 - index;
        output[index] = static_cast<uint8_t> (value >> (offset * 8));
    }
    return true;
}

}  // namespace ByteTool

#endif
