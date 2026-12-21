#pragma once

#include <stddef.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "Math.hpp"

/**
 * @file DisplayGfx.hpp
 * @brief 通用绘图基类 + 脏矩形刷新 + RGB565 颜色，配合任意面板驱动使用
 *
 * 用法是 CRTP：写一个面板类继承 `Surface<面板类>`（需要脏区就继承
 * `DirtySurface<面板类>`），然后在面板类里实现四个纯虚“钩子”：
 *
 * | 钩子 | 作用 |
 * |---|---|
 * | `uint16_t Width()` | 面板宽度（像素） |
 * | `uint16_t Height()` | 面板高度（像素） |
 * | `FillRectFast(x, y, w, h, color)` | 真正刷一块矩形（裁剪已由基类做完） |
 * | `DrawPixel(x, y, color)` | 画一个点（线/圆用） |
 *
 * @code
 * class St7789 : public Display::DirtySurface<St7789> {
 *   public:
 *     uint16_t Width()  { return 240; }
 *     uint16_t Height() { return 320; }
 *     void FillRectFast (int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t c) { ... }
 *     void DrawPixel    (int16_t x, int16_t y, uint16_t c) { ... }
 * };
 *
 * panel.FillRect (10, 10, 100, 40, Display::Color565::Blue);
 * panel.InvalidateRect (0, 0, 240, 40);      // 只重画这一条
 * panel.FlushDirty ([] (St7789 &p, const Display::Rect &r) { p.Push (r); });
 * @endcode
 */
namespace Display {

/**
 * @brief 一个点（像素坐标）
 */
struct Point {
    int16_t x = 0;   ///< 水平坐标，右为正
    int16_t y = 0;   ///< 垂直坐标，下为正
};

/**
 * @brief 一个矩形：左上角 + 宽高
 */
struct Rect {
    int16_t x = 0;    ///< 左上角 X
    int16_t y = 0;    ///< 左上角 Y
    uint16_t w = 0;   ///< 宽度（像素）
    uint16_t h = 0;   ///< 高度（像素）
};

/**
 * @brief 矩形右边界（不含）
 * @param rect 矩形
 * @return `x + w`，用 `int32_t` 返回避免溢出
 */
FORCE_INLINE constexpr int32_t RectRight(const Rect& rect) noexcept {
    return static_cast<int32_t> (rect.x) + rect.w;
}

/**
 * @brief 矩形下边界（不含）
 * @param rect 矩形
 * @return `y + h`，用 `int32_t` 返回避免溢出
 */
FORCE_INLINE constexpr int32_t RectBottom(const Rect& rect) noexcept {
    return static_cast<int32_t> (rect.y) + rect.h;
}

/**
 * @brief 矩形是否为空（宽或高为 0）
 * @param rect 矩形
 * @return true 宽或高为 0，不需要画
 */
FORCE_INLINE constexpr bool RectEmpty(const Rect& rect) noexcept {
    return rect.w == 0 || rect.h == 0;
}

/**
 * @brief 两个矩形是否有重叠面积
 * @param a 矩形 a
 * @param b 矩形 b
 * @return true 有重叠；仅边贴边不算
 */
FORCE_INLINE constexpr bool RectIntersects(const Rect& a, const Rect& b) noexcept {
    return a.x < RectRight (b) && RectRight (a) > b.x &&
           a.y < RectBottom (b) && RectBottom (a) > b.y;
}

/**
 * @brief 两个矩形是否相邻或重叠（**含贴边**）
 * @param a 矩形 a
 * @param b 矩形 b
 * @return true 重叠或边/角相接
 * @note 脏区合并用它：贴边的两块区域合成一块更划算。
 */
FORCE_INLINE constexpr bool RectTouches(const Rect& a, const Rect& b) noexcept {
    return a.x <= RectRight (b) && RectRight (a) >= b.x &&
           a.y <= RectBottom (b) && RectBottom (a) >= b.y;
}

/**
 * @brief 求两个矩形的最小外接矩形
 * @param a 矩形 a
 * @param b 矩形 b
 * @return 能同时包住 a 和 b 的矩形
 */
FORCE_INLINE constexpr Rect RectUnion(const Rect& a, const Rect& b) noexcept {
    const int16_t x0 = a.x < b.x ? a.x : b.x;
    const int16_t y0 = a.y < b.y ? a.y : b.y;
    const int32_t x1 = RectRight (a) > RectRight (b) ? RectRight (a) : RectRight (b);
    const int32_t y1 = RectBottom (a) > RectBottom (b) ? RectBottom (a) : RectBottom (b);
    return Rect{x0, y0, static_cast<uint16_t> (x1 - x0), static_cast<uint16_t> (y1 - y0)};
}

/**
 * @brief 一组“待重画”的矩形，自动合并以减少传输量
 *
 * 策略：新矩形先跟已有的做贴边合并；超出上限时，挑一个“合并后面积增量最小”的
 * 矩形吞并，再做一次全量整理。适合 SPI 屏这种“每块矩形都要一次窗口命令”的场景。
 *
 * @tparam MaxRects 最多保留几块脏区，默认 8；越大越省带宽、越占 RAM
 */
template <size_t MaxRects = 8>
class DirtyRects {
    static_assert (MaxRects > 0, "Dirty rectangle storage must not be empty");
  public:
    /**
     * @brief 清空所有脏区
     */
    void Clear() {
        count_ = 0;
    }

    /**
     * @brief 是否还有待刷新的区域
     * @return true 没有脏区
     */
    bool Empty() const {
        return count_ == 0;
    }

    /**
     * @brief 当前脏区数量
     * @return 0..MaxRects
     */
    size_t Count() const {
        return count_;
    }

    /**
     * @brief 按下标取脏区（只读）
     * @param index 0..Count()-1，不检查越界
     * @return 矩形常量引用
     */
    const Rect& operator[](size_t index) const {
        return rects_[index];
    }

    /**
     * @brief 登记一块需要重画的区域
     *
     * @param rect 待重画矩形；空矩形（宽或高为 0）直接忽略
     *
     * @return 无返回值
     * @note 会自动与已有脏区做贴边合并；满了就挑面积增量最小的那个吞并。
     */
    void Add(Rect rect) {
        if (RectEmpty (rect)) return;

        size_t i = 0;
        while (i < count_) {
            if (RectTouches (rects_[i], rect)) {
                rect = RectUnion (rects_[i], rect);
                RemoveAt (i);
                i = 0;
                continue;
            }
            ++i;
        }

        if (count_ < MaxRects) {
            rects_[count_++] = rect;
            return;
        }

        size_t best_index = 0;
        uint32_t best_cost = 0xFFFFFFFFu;
        for (size_t idx = 0; idx < count_; ++idx) {
            const Rect merged = RectUnion (rects_[idx], rect);
            const uint32_t old_area = static_cast<uint32_t> (rects_[idx].w) * rects_[idx].h;
            const uint32_t new_area = static_cast<uint32_t> (merged.w) * merged.h;
            const uint32_t cost = new_area - old_area;
            if (cost < best_cost) {
                best_cost = cost;
                best_index = idx;
            }
        }
        rects_[best_index] = RectUnion (rects_[best_index], rect);
        MergeAll();
    }

  private:
    void RemoveAt(size_t index) {
        if (index >= count_) return;
        for (size_t i = index + 1; i < count_; ++i) {
            rects_[i - 1] = rects_[i];
        }
        --count_;
    }

    void MergeAll() {
        for (size_t i = 0; i < count_; ++i) {
            size_t j = i + 1;
            while (j < count_) {
                if (RectTouches (rects_[i], rects_[j])) {
                    rects_[i] = RectUnion (rects_[i], rects_[j]);
                    RemoveAt (j);
                    j = i + 1;
                    continue;
                }
                ++j;
            }
        }
    }

    Rect rects_[MaxRects] = {};
    size_t count_ = 0;
};

/**
 * @brief RGB565 颜色工具：常量、打包/拆包、线性混合
 */
namespace Color565 {
static constexpr uint16_t Black = 0x0000;    ///< 黑
static constexpr uint16_t White = 0xFFFF;    ///< 白
static constexpr uint16_t Red   = 0xF800;    ///< 红
static constexpr uint16_t Green = 0x07E0;    ///< 绿
static constexpr uint16_t Blue  = 0x001F;    ///< 蓝
static constexpr uint16_t Yellow = 0xFFE0;   ///< 黄
static constexpr uint16_t Cyan   = 0x07FF;   ///< 青
static constexpr uint16_t Magenta = 0xF81F;  ///< 品红

/**
 * @brief 把 8-8-8 的 RGB 压成 RGB565（低 3/2/3 位被丢弃）
 * @param r 红 0..255
 * @param g 绿 0..255
 * @param b 蓝 0..255
 * @return 16 位颜色值，高字节在前
 * @code
 * auto orange = Display::Color565::Pack (255, 128, 0);
 * @endcode
 */
FORCE_INLINE constexpr uint16_t Pack(uint8_t r, uint8_t g, uint8_t b) noexcept {
    return static_cast<uint16_t> (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/**
 * @brief 取 RGB565 的红分量（已扩展到 8 位的高 5 位，低 3 位为 0）
 * @param color RGB565 颜色
 * @return 0..248
 */
FORCE_INLINE constexpr uint8_t R(uint16_t color) noexcept { return static_cast<uint8_t> ((color >> 8) & 0xF8); }

/**
 * @brief 取 RGB565 的绿分量（6 位扩到 8 位，低 2 位为 0）
 * @param color RGB565 颜色
 * @return 0..252
 */
FORCE_INLINE constexpr uint8_t G(uint16_t color) noexcept { return static_cast<uint8_t> ((color >> 3) & 0xFC); }

/**
 * @brief 取 RGB565 的蓝分量（5 位扩到 8 位，低 3 位为 0）
 * @param color RGB565 颜色
 * @return 0..248
 */
FORCE_INLINE constexpr uint8_t B(uint16_t color) noexcept { return static_cast<uint8_t> ((color << 3) & 0xF8); }

/**
 * @brief 两个颜色按比例混合（逐通道）
 * @param from 起点颜色（t = 0）
 * @param to   终点颜色（t = 1）
 * @param t    混合比例，自动夹到 [0,1]
 * @return 混合后的颜色，渐变填充就靠它
 */
FORCE_INLINE uint16_t Lerp(uint16_t from, uint16_t to, float t) noexcept {
    const uint8_t r = Math::lerp<uint8_t> (R (from), R (to), t);
    const uint8_t g = Math::lerp<uint8_t> (G (from), G (to), t);
    const uint8_t b = Math::lerp<uint8_t> (B (from), B (to), t);
    return Pack (r, g, b);
}
}  // namespace Color565

/**
 * @brief 绘图基类（CRTP）：所有形状都会先裁剪再调用面板的 `DrawPixel/FillRectFast`
 *
 * @tparam TPanel 派生类类型，必须提供 `Width()`、`Height()`、`FillRectFast()`、`DrawPixel()`
 *
 * @note 越界部分自动裁掉，完全在屏幕外的图元静默返回，不产生总线动作。
 */
template <typename TPanel>
class Surface {
  public:
    /**
     * @brief 点是否落在面板内
     * @param x 横坐标
     * @param y 纵坐标
     * @return true 在 `[0, Width) × [0, Height)` 内
     */
    FORCE_INLINE bool Contains(int16_t x, int16_t y) const noexcept {
        return x >= 0 && y >= 0 && x < static_cast<int16_t> (Self().Width()) && y < static_cast<int16_t> (Self().Height());
    }

    /**
     * @brief 把矩形裁到面板范围内
     * @param rect 原始矩形
     * @return 裁剪后的矩形；完全在屏幕外时返回空矩形（宽或高为 0）
     */
    Rect ClipRectToSurface(const Rect& rect) const noexcept {
        if (RectEmpty (rect)) return {};

        const int16_t x0 = rect.x < 0 ? 0 : rect.x;
        const int16_t y0 = rect.y < 0 ? 0 : rect.y;
        const int32_t x1 = RectRight (rect) > static_cast<int16_t> (Self().Width()) ? static_cast<int16_t> (Self().Width()) : RectRight (rect);
        const int32_t y1 = RectBottom (rect) > static_cast<int16_t> (Self().Height()) ? static_cast<int16_t> (Self().Height()) : RectBottom (rect);

        if (x0 >= x1 || y0 >= y1) return {};
        return {x0, y0, static_cast<uint16_t> (x1 - x0), static_cast<uint16_t> (y1 - y0)};
    }

    /**
     * @brief 同上，但直接改写调用方的四个变量
     * @param x 横坐标（输入输出）
     * @param y 纵坐标（输入输出）
     * @param w 宽（输入输出）
     * @param h 高（输入输出）
     * @return true 裁剪后仍非空；false 完全在屏幕外（四个变量不保证有意义）
     */
    bool ClipRectToSurface(int16_t& x, int16_t& y, uint16_t& w, uint16_t& h) const noexcept {
        const Rect clipped = ClipRectToSurface ({x, y, w, h});
        if (RectEmpty (clipped)) return false;
        x = clipped.x;
        y = clipped.y;
        w = clipped.w;
        h = clipped.h;
        return true;
    }

    /**
     * @brief 整屏填充
     * @param color RGB565 颜色
     */
    void Clear(uint16_t color) {
        Self().FillRectFast (0, 0, Self().Width(), Self().Height(), color);
    }

    /**
     * @brief 画一条水平线（自动裁剪左右越界部分）
     * @param x 左端 X
     * @param y Y 坐标
     * @param w 长度（像素），`<= 0` 不画
     * @param color RGB565 颜色
     */
    void DrawHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
        if (w <= 0 || y < 0 || y >= static_cast<int16_t> (Self().Height())) return;
        if (x < 0) {
            w += x;
            x = 0;
        }
        const int16_t max_w = static_cast<int16_t> (Self().Width()) - x;
        if (w <= 0 || max_w <= 0) return;
        if (w > max_w) w = max_w;
        Self().FillRectFast (x, y, static_cast<uint16_t> (w), 1, color);
    }

    /**
     * @brief 画一条垂直线（自动裁剪上下越界部分）
     * @param x X 坐标
     * @param y 上端 Y
     * @param h 高度（像素），`<= 0` 不画
     * @param color RGB565 颜色
     */
    void DrawVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
        if (h <= 0 || x < 0 || x >= static_cast<int16_t> (Self().Width())) return;
        if (y < 0) {
            h += y;
            y = 0;
        }
        const int16_t max_h = static_cast<int16_t> (Self().Height()) - y;
        if (h <= 0 || max_h <= 0) return;
        if (h > max_h) h = max_h;
        Self().FillRectFast (x, y, 1, static_cast<uint16_t> (h), color);
    }

    /**
     * @brief 填充矩形（负坐标和越界部分自动裁剪）
     * @param x 左上角 X，可为负
     * @param y 左上角 Y，可为负
     * @param w 宽，`<= 0` 不画
     * @param h 高，`<= 0` 不画
     * @param color RGB565 颜色
     */
    void FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
        if (w <= 0 || h <= 0) return;
        if (x < 0) {
            w += x;
            x = 0;
        }
        if (y < 0) {
            h += y;
            y = 0;
        }
        if (w <= 0 || h <= 0) return;
        if (x >= static_cast<int16_t> (Self().Width()) || y >= static_cast<int16_t> (Self().Height())) return;
        if (x + w > static_cast<int16_t> (Self().Width())) w = static_cast<int16_t> (Self().Width()) - x;
        if (y + h > static_cast<int16_t> (Self().Height())) h = static_cast<int16_t> (Self().Height()) - y;
        Self().FillRectFast (x, y, static_cast<uint16_t> (w), static_cast<uint16_t> (h), color);
    }

    /**
     * @brief 画矩形边框（四条线，不填充）
     * @param x 左上角 X
     * @param y 左上角 Y
     * @param w 宽
     * @param h 高
     * @param color RGB565 颜色
     */
    void DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
        if (w <= 0 || h <= 0) return;
        DrawHLine (x, y, w, color);
        DrawHLine (x, y + h - 1, w, color);
        DrawVLine (x, y, h, color);
        DrawVLine (x + w - 1, y, h, color);
    }

    /**
     * @brief 任意两点画线（Bresenham，逐点，含两端）
     * @param x0 起点 X
     * @param y0 起点 Y
     * @param x1 终点 X
     * @param y1 终点 Y
     * @param color RGB565 颜色
     * @note 屏幕外的点会被跳过，但循环次数按原始坐标算。
     */
    void DrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
        const int32_t dx = Math::abs<int32_t> (static_cast<int32_t> (x1) - x0);
        const int16_t sx = x0 < x1 ? 1 : -1;
        const int32_t dy = -Math::abs<int32_t> (static_cast<int32_t> (y1) - y0);
        const int16_t sy = y0 < y1 ? 1 : -1;
        int32_t err = dx + dy;

        while (true) {
            if (Contains (x0, y0)) Self().DrawPixel (x0, y0, color);
            if (x0 == x1 && y0 == y1) break;
            const int32_t e2 = err * 2;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }

    /**
     * @brief 画圆环（中点画圆，1 像素宽）
     * @param x0 圆心 X
     * @param y0 圆心 Y
     * @param radius 半径（像素），负数不画
     * @param color RGB565 颜色
     */
    void DrawCircle(int16_t x0, int16_t y0, int16_t radius, uint16_t color) {
        if (radius < 0) return;
        int16_t x = radius;
        int16_t y = 0;
        int16_t err = 1 - radius;

        while (x >= y) {
            PlotCirclePoints (x0, y0, x, y, color);
            ++y;
            if (err < 0) {
                err += 2 * y + 1;
            } else {
                --x;
                err += 2 * (y - x) + 1;
            }
        }
    }

    /**
     * @brief 填充实心圆
     * @param x0 圆心 X
     * @param y0 圆心 Y
     * @param radius 半径（像素），负数不画
     * @param color RGB565 颜色
     * @note 内部用横线拼，比逐点快得多。
     */
    void FillCircle(int16_t x0, int16_t y0, int16_t radius, uint16_t color) {
        if (radius < 0) return;
        int16_t x = radius;
        int16_t y = 0;
        int16_t err = 1 - radius;

        while (x >= y) {
            DrawHLine (x0 - x, y0 + y, 2 * x + 1, color);
            DrawHLine (x0 - x, y0 - y, 2 * x + 1, color);
            DrawHLine (x0 - y, y0 + x, 2 * y + 1, color);
            DrawHLine (x0 - y, y0 - x, 2 * y + 1, color);
            ++y;
            if (err < 0) {
                err += 2 * y + 1;
            } else {
                --x;
                err += 2 * (y - x) + 1;
            }
        }
    }

    /**
     * @brief 画多像素宽的边框（向内一圈圈画）
     * @param rect 外框
     * @param color RGB565 颜色
     * @param thickness 边框厚度，默认 1
     */
    void DrawFrame(const Rect& rect, uint16_t color, uint8_t thickness = 1) {
        for (uint8_t i = 0; i < thickness; ++i) {
            DrawRect (rect.x + i, rect.y + i, rect.w - (i * 2), rect.h - (i * 2), color);
        }
    }

    /**
     * @brief 垂直渐变填充（上 → 下）
     * @param x 左上角 X
     * @param y 左上角 Y
     * @param w 宽
     * @param h 高
     * @param top 顶部颜色
     * @param bottom 底部颜色
     * @note 逐行算一次插值，行数多时会比较耗时。
     */
    void DrawGradientV(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t top, uint16_t bottom) {
        if (w <= 0 || h <= 0) return;
        for (int16_t row = 0; row < h; ++row) {
            const float t = h <= 1 ? 1.0f : static_cast<float> (row) / static_cast<float> (h - 1);
            DrawHLine (x, y + row, w, Color565::Lerp (top, bottom, t));
        }
    }

    /**
     * @brief 水平渐变填充（左 → 右）
     * @param x 左上角 X
     * @param y 左上角 Y
     * @param w 宽
     * @param h 高
     * @param left 左侧颜色
     * @param right 右侧颜色
     */
    void DrawGradientH(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t left, uint16_t right) {
        if (w <= 0 || h <= 0) return;
        for (int16_t col = 0; col < w; ++col) {
            const float t = w <= 1 ? 1.0f : static_cast<float> (col) / static_cast<float> (w - 1);
            DrawVLine (x + col, y, h, Color565::Lerp (left, right, t));
        }
    }

  protected:
    /// 取派生类引用（CRTP 下行转换）
    FORCE_INLINE const TPanel& Self() const noexcept { return *static_cast<const TPanel*> (this); }
    /// 取派生类引用（CRTP 下行转换，非 const）
    FORCE_INLINE TPanel& Self() noexcept { return *static_cast<TPanel*> (this); }

    /// 画圆的 8 个对称点（中点算法内部用）
    void PlotCirclePoints(int16_t x0, int16_t y0, int16_t x, int16_t y, uint16_t color) {
        if (Contains (x0 + x, y0 + y)) Self().DrawPixel (x0 + x, y0 + y, color);
        if (Contains (x0 - x, y0 + y)) Self().DrawPixel (x0 - x, y0 + y, color);
        if (Contains (x0 + x, y0 - y)) Self().DrawPixel (x0 + x, y0 - y, color);
        if (Contains (x0 - x, y0 - y)) Self().DrawPixel (x0 - x, y0 - y, color);
        if (Contains (x0 + y, y0 + x)) Self().DrawPixel (x0 + y, y0 + x, color);
        if (Contains (x0 - y, y0 + x)) Self().DrawPixel (x0 - y, y0 + x, color);
        if (Contains (x0 + y, y0 - x)) Self().DrawPixel (x0 + y, y0 - x, color);
        if (Contains (x0 - y, y0 - x)) Self().DrawPixel (x0 - y, y0 - x, color);
    }
};

/**
 * @brief 带脏区管理的绘图面：画完登记“哪块变了”，统一推送
 *
 * @tparam TPanel   派生类（要求同 `Surface`）
 * @tparam MaxRects 脏区上限，默认 8
 *
 * @code
 * panel.FillRect (0, 0, 240, 30, black);
 * panel.InvalidateRect (0, 0, 240, 30);
 * panel.FlushDirty ([] (St7789 &p, const Display::Rect &r) { p.Push (r); });
 * @endcode
 */
template <typename TPanel, size_t MaxRects = 8>
class DirtySurface : public Surface<TPanel> {
  public:
    /**
     * @brief 登记一块要重画的区域（自动裁剪到屏幕内）
     * @param x 左上角 X
     * @param y 左上角 Y
     * @param w 宽，`<= 0` 忽略
     * @param h 高，`<= 0` 忽略
     */
    void InvalidateRect(int16_t x, int16_t y, int16_t w, int16_t h) {
        if (w <= 0 || h <= 0) return;
        InvalidateRect ({x, y, static_cast<uint16_t> (w), static_cast<uint16_t> (h)});
    }

    /**
     * @brief 登记一块要重画的区域（矩形版）
     * @param rect 目标矩形，超出屏幕的部分会被裁掉
     */
    void InvalidateRect(const Rect& rect) {
        const Rect clipped = this->ClipRectToSurface (rect);
        if (!RectEmpty (clipped)) {
            dirty_rects_.Add (clipped);
        }
    }

    /**
     * @brief 登记整屏重画（会先清掉已有脏区）
     */
    void InvalidateFull() {
        dirty_rects_.Clear();
        dirty_rects_.Add ({0, 0, this->Self().Width(), this->Self().Height()});
    }

    /**
     * @brief 丢弃所有未推送的脏区（例如整屏刚被硬件清掉）
     */
    void ClearDirty() {
        dirty_rects_.Clear();
    }

    /**
     * @brief 把脏区逐个交给回调去刷，刷完自动清空
     *
     * @tparam TRenderer 可调用类型，签名 `void (TPanel &, const Rect &)`
     * @param renderer   每块脏区调用一次，自己决定怎么把这块推给屏幕
     * @return 无返回值
     * @note 回调里不要再登记新脏区，否则会打乱当前快照；按需在 `FlushDirty` 之后再登记。
     */
    template <typename TRenderer>
    void FlushDirty(TRenderer renderer) {
        for (size_t i = 0; i < dirty_rects_.Count(); ++i) {
            renderer (this->Self(), dirty_rects_[i]);
        }
        dirty_rects_.Clear();
    }

  protected:
    DirtyRects<MaxRects> dirty_rects_ = {};
};

/**
 * @brief 简易动画：可以用来做开机擦屏、渐变过渡
 *
 * @note 两个函数都是阻塞的（逐帧 `vTaskDelay`），别在中断或高优先级短周期任务里调用。
 */
namespace Anim {
/**
 * @brief 拉幕式擦屏：一列（或一行）一列地把整屏刷成指定颜色
 *
 * @tparam TDisplay 面板类型
 * @param display   面板对象
 * @param color     目标颜色
 * @param horizontal true 按列从左到右，false 按行从上到下
 * @param step_delay 每步延时（tick），0 表示一口气刷完
 */
template <typename TDisplay>
void ColorWipe(TDisplay& display, uint16_t color, bool horizontal = true, TickType_t step_delay = 0) {
    if (horizontal) {
        for (uint16_t x = 0; x < display.Width(); ++x) {
            display.DrawVLine (static_cast<int16_t> (x), 0, display.Height(), color);
            if (step_delay > 0) vTaskDelay (step_delay);
        }
        return;
    }

    for (uint16_t y = 0; y < display.Height(); ++y) {
        display.DrawHLine (0, static_cast<int16_t> (y), display.Width(), color);
        if (step_delay > 0) vTaskDelay (step_delay);
    }
}

/**
 * @brief 整屏颜色渐变：从 `from` 一帧帧过渡到 `to`
 *
 * @tparam TDisplay 面板类型
 * @param display    面板对象
 * @param from       起始颜色
 * @param to         结束颜色
 * @param steps      中间帧数，0 表示直接变成 `to`
 * @param step_delay 每帧延时（tick），0 表示不延时（会瞬间完成）
 */
template <typename TDisplay>
void FadeFill(TDisplay& display, uint16_t from, uint16_t to, uint8_t steps, TickType_t step_delay = 0) {
    if (steps == 0) {
        display.Clear (to);
        return;
    }

    for (uint16_t i = 0; i <= steps; ++i) {
        const float t = static_cast<float> (i) / static_cast<float> (steps);
        display.Clear (Color565::Lerp (from, to, t));
        if (step_delay > 0) vTaskDelay (step_delay);
    }
}
}  // namespace Anim

}  // namespace Display
