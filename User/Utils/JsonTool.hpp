#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @file JsonTool.hpp
 * @brief 固定内存、无递归的轻量 JSON 工具，面向串口/HTTP 小报文的收发
 *
 * 两个功能可以分别裁掉：
 *   - 解析：`JSON_TOOL_ENABLE_PARSE`，默认 1
 *   - 序列化：`JSON_TOOL_ENABLE_WRITE`，默认 0，在 platformio.ini 的
 *     `build_flags` 里加 `-DJSON_TOOL_ENABLE_WRITE=1` 打开
 *
 * 能力边界：只支持**顶层扁平对象**（`{ "a": 1, "b": "x" }`）。
 * 嵌套对象、数组、深度递归都不支持；字符串里的转义序列原样保留，不解码。
 * 全程不使用堆，切片都借用调用方的缓冲区。
 */

#ifndef JSON_TOOL_ENABLE_PARSE
    #define JSON_TOOL_ENABLE_PARSE 1
#endif

#ifndef JSON_TOOL_ENABLE_WRITE
    #define JSON_TOOL_ENABLE_WRITE 0
#endif

namespace JsonTool {

/**
 * @brief 一段文本的只读视图（指针 + 长度），不拥有内存
 *
 * 解析器把 key / value 都摘成 Slice，不复制、不转义。
 * 生命周期跟随来源缓冲区：只在解析回调执行期间、或输入缓冲区未被改写前有效。
 */
struct Slice {
    const char *data;  ///< 起始地址，可以是 nullptr（表示空切片）
    size_t length;     ///< 字节长度，不含结尾 NUL
};

#if JSON_TOOL_ENABLE_PARSE

/**
 * @brief 解析回调看到的字段类型
 *
 * - `String`：值以 `"` 包裹，`Slice` 指向引号内的原文（**保留反斜杠转义**）
 * - `Number`：值是一个 JSON 数字，原文可能带 `-`、小数点和指数
 * - `Literal`：值为 `true` / `false` / `null` 三者之一，靠 `Slice` 内容区分
 */
enum class Type : uint8_t { String, Number, Literal };

/**
 * @brief 字段回调原型
 * @param context 调用 `ParseObject` 时传入的透传指针
 * @param key     字段名（不含引号，保留转义）
 * @param type    值的类型
 * @param value   值的原文切片
 */
using FieldVisitor = void (*) (void *context, Slice key, Type type, Slice value);

/**
 * @brief 解析一个扁平 JSON 对象，按字段逐个回调
 *
 * @param input   待解析文本，通常来自 LineTool 切出来的一行
 * @param visitor 每遇到一个字段调用一次；同一帧内字段顺序与输入一致
 * @param context 原样透传给 `visitor`
 *
 * @return true 解析成功；false 表示格式非法，原因包括：
 *         - `input.data == nullptr`、`input.length == 0`、`visitor == nullptr`
 *         - 不是以 `{` 开头，或缺少 `:` `,` `}`
 *         - 字段名不是合法字符串、值中出现 `< 0x20` 的控制字符
 *         - 对象闭合后还有多余字符（严格校验，不容忍尾随垃圾）
 *
 * @note 回调里拿到的切片是**借用**的，别存起来；要保留请自己拷贝。
 * @note 空对象 `{}` 合法，一次回调都不会发生。
 *
 * @code
 * void OnField (void *ctx, JsonTool::Slice key, JsonTool::Type type, JsonTool::Slice value);
 *
 * if (!JsonTool::ParseObject ({line.data(), line.size()}, OnField, &myContext)) {
 *     // 帧格式不对，换下一帧
 * }
 * @endcode
 */
[[nodiscard]] bool ParseObject (Slice input, FieldVisitor visitor, void *context);

/**
 * @brief 把十进制文本转成 u32，用于读取 Number 类型的字段
 *
 * @param value  通常是回调里拿到的 value 切片
 * @param number 成功时写入解析结果
 *
 * @return true 转换成功；false 表示空串、含 `-`、小数点、指数、空格或溢出 u32。
 *
 * @note `Number` 切片不会自动转成整数，需要调用方按需转换。
 * @code
 * uint32_t stations = 0;
 * if (JsonTool::ReadUint (value, stations) && stations <= 255) { ... }
 * @endcode
 */
[[nodiscard]] bool ReadUint (Slice value, uint32_t &number);

#endif

#if JSON_TOOL_ENABLE_WRITE

/**
 * @brief 在调用方提供的缓冲区里，就地拼一个扁平 JSON 对象
 *
 * 逐字段追加，每次成功都会留一个**始终合法、以 NUL 结尾**的对象；
 * 追加失败（容量不足、key/value 非法）会回滚到上一次成功的状态，可以继续追加小字段。
 *
 * @code
 * char buf[128];
 * JsonTool::ObjectWriter out{buf, sizeof buf};
 * out.AddString ({"ev", 2}, {"sta", 3});
 * out.AddUint   ({"num", 3}, 3);
 * Serial::Str (out.View().data);   // {"ev":"sta","num":3}
 * @endcode
 */
class ObjectWriter {
  public:
    /**
     * @brief 构造并在缓冲区里写入一个空对象
     * @param buffer   调用方持有、生命周期必须长于 writer 的字符缓冲区
     * @param capacity 缓冲区总字节数，至少要放得下 `{}` 加 NUL
     * @param pretty   true 时输出多行缩进格式，便于人读：
     *                 `{\r\n  "k": v,\r\n  "k2": v2\r\n}`
     */
    ObjectWriter (char *buffer, size_t capacity, bool pretty = false);
    ObjectWriter (const ObjectWriter &) = delete;
    ObjectWriter &operator= (const ObjectWriter &) = delete;

    /**
     * @brief 追加字符串字段，值会被自动加引号并转义 `"`、`\` 和控制字符
     * @return true 成功；false 容量不足或参数非法（此时对象保持上一次的状态）
     */
    [[nodiscard]] bool AddString (Slice key, Slice value);

    /**
     * @brief 追加无符号整数字段，按十进制输出，不加引号
     * @return true 成功；false 同上
     */
    [[nodiscard]] bool AddUint (Slice key, uint32_t value);

    /**
     * @brief 追加有符号整数字段，负数带 `-`，`INT32_MIN` 也能正确输出
     * @return true 成功；false 同上
     */
    [[nodiscard]] bool AddInt (Slice key, int32_t value);

    /**
     * @brief 追加布尔字段，输出 `true` / `false`
     * @return true 成功；false 同上
     */
    [[nodiscard]] bool AddBool (Slice key, bool value);

    /**
     * @brief 追加 `null` 字段
     * @return true 成功；false 同上
     */
    [[nodiscard]] bool AddNull (Slice key);

    /**
     * @brief 追加一个**已经是合法 JSON 标量**的原文，不加引号、不做转义
     *
     * 用于把解析回来的 Number / Literal 原样回显（例如 `12.5`、`true`），
     * 避免 `AddUint` 只能接受纯十进制整数。
     *
     * @warning 本函数相信调用方：传入 `abc` 会写出非法 JSON。
     * @return true 成功；false 容量不足
     */
    [[nodiscard]] bool AddRaw (Slice key, Slice value);

    /**
     * @brief 清空回 `{}`（pretty 模式是 `{\r\n}`），复用同一块缓冲区写下一帧
     * @return true 缓冲区可用；false 表示构造时的容量不够，writer 不可用
     */
    [[nodiscard]] bool Clear();

    /**
     * @brief 取当前对象文本
     * @return 以 NUL 结尾的切片；缓冲区不可用时返回 `{nullptr, 0}`
     *
     * @note 内容随后续 `Add*` 变化，别长期持有；打印用 `Serial::Str(View().data)`。
     */
    [[nodiscard]] Slice View() const;

  private:
    size_t HeadLength() const;
    size_t TailLength() const;
    bool WriteTail();
    bool Add (Slice key, Slice value, bool quote);
    bool Put (char byte);
    bool Write (Slice value, bool quote);

    char *buffer_;
    size_t capacity_;
    size_t length_ = 0;
    bool pretty_ = false;
};

#endif

}  // namespace JsonTool
