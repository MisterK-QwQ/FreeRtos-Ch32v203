#pragma once

#ifndef LINE_TOOL_ENABLE
    #define LINE_TOOL_ENABLE 1
#endif

#if LINE_TOOL_ENABLE

#include <stddef.h>
#include <string_view>

/**
 * @file LineTool.hpp
 * @brief 逐字节分行：把串口字节流切成 LF 或 CRLF 结束的“行”
 *
 * 用法固定是“有一个字节就喂一个字节”，不用自己拼换行、不用管行首 CR：
 *
 * @code
 * char line_buffer[160]{};
 * LineTool::Reader reader{line_buffer, sizeof line_buffer};
 *
 * for (size_t i = 0; i < count; ++i) {
 *     std::string_view line;
 *     if (reader.Push (bytes[i], line) == LineTool::Result::Line) {
 *         Handle (line);     // line 有效到下次 Push 写入缓冲区
 *     }
 * }
 * @endcode
 *
 * 想整体关掉：`-DLINE_TOOL_ENABLE=0`（Telemetry 会停止分行，但仍给看门狗喂狗）。
 */
namespace LineTool {

/**
 * @brief `Push` 的三种结果
 */
enum class Result {
    Incomplete,  ///< 还没遇到行尾，继续喂字节
    Line,        ///< 收到完整一行（可能为空行，看 `line.size()`）
    Overflow     ///< 本行超长已丢弃，只在遇到 LF 时返回一次
};

/**
 * @brief 行切分器：缓冲区由调用方提供，对象本身不分配内存
 */
class Reader {
  public:
    /**
     * @brief 绑定一行所用的缓冲区
     *
     * @param buffer   调用方持有的字符缓冲区，生命周期要长于 reader
     * @param capacity 缓冲区容量；传 nullptr 时按 0 处理（什么都不收）
     *
     * @note 不可拷贝：两行共用一块缓冲会导致视图互相踩。
     */
    Reader (char *buffer, size_t capacity)
        : buffer_ (buffer), capacity_ (buffer != nullptr ? capacity : 0) {}

    Reader (const Reader &) = delete;
    Reader &operator= (const Reader &) = delete;

    /**
     * @brief 喂入一个字节，必要时输出刚拼好的一行
     *
     * @param byte 串口收到的原始字节
     * @param line 输出参数：`Result::Line` 时指向 `buffer_` 里的本行内容（不含 CR/LF）
     *
     * @return
     *   - `Incomplete`：还没到行尾
     *   - `Line`：凑满一行；`line` 有效到下一次 `Push` 写缓冲区为止；
     *     空行时 `line` 是 `{nullptr/空, 0}`，靠 `size()` 判断
     *   - `Overflow`：本行超过 `capacity`，已整行丢弃，且**只在遇到 LF 时返回一次**
     *
     * @note 行尾 `\r` 会被剥掉；`\r\n` 和单独 `\n` 都认。
     * @note 超长行的中间字节一律返回 `Incomplete`，不会刷屏。
     * @warning `line` 是借用视图，别存起来跨帧使用。
     */
    [[nodiscard]] Result Push (char byte, std::string_view &line) {
        line = {};
        if (byte == '\n') {
            if (discard_) {
                discard_ = false;
                used_ = 0;
                return Result::Overflow;
            }
            if (used_ != 0 && buffer_[used_ - 1] == '\r') --used_;
            if (used_ != 0) line = {buffer_, used_};
            used_ = 0;
            return Result::Line;
        }
        if (used_ == capacity_) {
            discard_ = true;
        } else {
            buffer_[used_++] = byte;
        }
        return Result::Incomplete;
    }

  private:
    char *buffer_;
    size_t capacity_;
    size_t used_ = 0;
    bool discard_ = false;
};

}  // namespace LineTool

#endif
