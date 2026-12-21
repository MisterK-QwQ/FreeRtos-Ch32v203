#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef TEXT_TOOL_ENABLE
    #define TEXT_TOOL_ENABLE 1
#endif

/**
 * @file TextTool.hpp
 * @brief 文本小工具：前缀判断 + 十进制整数解析（带范围检查）
 *
 * 只处理 `std::string_view`，不分配内存、不依赖 `printf`。
 * 想整体关掉公共 API：`-DTEXT_TOOL_ENABLE=0`；关掉后 `Detail` 仍保留，
 * 因为 `JsonTool::ReadUint` 靠它转换数字。
 *
 * @code
 * if (TextTool::StartsWith (line, "[STA] stations: ")) { ... }
 * int32_t uptime = 0;
 * if (TextTool::ReadInt (line, uptime)) { ... }
 * @endcode
 */
namespace TextTool::Detail {

/**
 * @brief 纯十进制文本转 u32（内部实现，两个工具共用）
 *
 * @param data   源文本
 * @param length 字节数
 * @param value  成功时写入结果
 *
 * @return true 成功；false 表示空串、含非数字字符、或超出 `UINT32_MAX`
 * @note 溢出在累乘前判断，不会回绕。
 */
[[nodiscard]] inline bool ReadDecimalUint (const char *data, size_t length, uint32_t &value) {
    if (data == nullptr || length == 0) return false;
    uint32_t number = 0;
    for (size_t index = 0; index < length; ++index) {
        const char digit = data[index];
        if (digit < '0' || digit > '9') return false;
        const uint32_t decoded = static_cast<uint32_t> (digit - '0');
        if (number > (UINT32_MAX - decoded) / 10u) return false;
        number = number * 10u + decoded;
    }
    value = number;
    return true;
}

}  // namespace TextTool::Detail

#if TEXT_TOOL_ENABLE

#include <string_view>

namespace TextTool {

/**
 * @brief 判断文本是否以指定前缀开头
 *
 * @param text   待检查文本
 * @param prefix 期望前缀
 * @return true 以 `prefix` 开头；false 前缀更长或内容不匹配
 *
 * @note `constexpr`，编译期常量也能用来做静态判断。
 * @code
 * constexpr std::string_view log = "[STA] stations: ";
 * if (TextTool::StartsWith (line, log)) line.remove_prefix (log.size());
 * @endcode
 */
[[nodiscard]] constexpr bool StartsWith (std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr (0, prefix.size()) == prefix;
}

/**
 * @brief 十进制文本转 u32
 *
 * @param text  待解析文本，例如 `"42"`；不接受前导 `+`、空格、`0x`
 * @param value 成功时写入结果
 *
 * @return true 成功；false 表示空串、含非数字、溢出
 *
 * @code
 * uint32_t stations = 0;
 * if (TextTool::ReadUint (line, stations)) { ... }
 * @endcode
 */
[[nodiscard]] inline bool ReadUint (std::string_view text, uint32_t &value) {
    return Detail::ReadDecimalUint (text.data(), text.size(), value);
}

/**
 * @brief 十进制文本转 i32，允许一个前导 `-`
 *
 * @param text  待解析文本，例如 `"-123"`
 * @param value 成功时写入结果
 *
 * @return true 成功；false 表示空串、只有 `-`、含非数字、或绝对值超过 i32 范围
 *
 * @note 边界行为：`"-2147483648"` 合法并返回 `INT32_MIN`；比它更小返回 false。
 * @code
 * int32_t delta = 0;
 * if (TextTool::ReadInt (field, delta)) { ... }
 * @endcode
 */
[[nodiscard]] inline bool ReadInt (std::string_view text, int32_t &value) {
    const bool negative = !text.empty() && text.front() == '-';
    if (negative) text.remove_prefix (1);

    uint32_t magnitude;
    const uint32_t limit = negative ? static_cast<uint32_t> (INT32_MAX) + 1u : INT32_MAX;
    if (!ReadUint (text, magnitude) || magnitude > limit) return false;

    if (magnitude > INT32_MAX) {
        value = INT32_MIN;
    } else {
        value = static_cast<int32_t> (magnitude);
        if (negative) value = -value;
    }
    return true;
}

}  // namespace TextTool

#endif
