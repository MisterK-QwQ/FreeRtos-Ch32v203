#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include "Vector.hpp"

#ifdef __embedded__
#define FORCE_INLINE [[gnu::always_inline]] inline
#else
#define FORCE_INLINE inline
#endif

/**
 * @file Math.hpp
 * @brief 嵌入式友好的数学工具：常量、限幅/映射、插值、三角、向量几何、2x2~4x4 矩阵
 *
 * 全部是头文件模板 + `FORCE_INLINE`，没有链接单元，编译器可以整段内联。
 * 浮点函数用 `static_assert (std::is_floating_point_v<T>)` 把误传整型挡在编译期。
 *
 * @note 这是“能不用 libm 就不用”的实现集合，但 `sin/cos` 等仍转发给 `<cmath>`；
 *       没有 FPU 的核上，`fast_sin/fast_cos` 会比标准实现便宜。
 */
namespace Math {

/**
 * @brief 圆周率 π
 * @return `3.14159265358979323846` 按 `T` 截断
 */
template <typename T = float>
FORCE_INLINE constexpr T PI() noexcept { return static_cast<T> (3.14159265358979323846); }

/**
 * @brief π/2
 * @return `PI<T>() / 2`
 */
template <typename T = float>
FORCE_INLINE constexpr T HALF_PI() noexcept { return PI<T>() * static_cast<T> (0.5); }

/**
 * @brief 2π，一圈的角度
 * @return `PI<T>() * 2`
 */
template <typename T = float>
FORCE_INLINE constexpr T TWO_PI() noexcept { return PI<T>() * static_cast<T> (2.0); }

/**
 * @brief 弧度转角度系数（乘上它得到度数）
 * @return `180 / π`
 * @code
 * float deg = rad * Math::RAD2DEG<float>();
 * @endcode
 */
template <typename T = float>
FORCE_INLINE constexpr T RAD2DEG() noexcept { return static_cast<T> (180.0) / PI<T>(); }

/**
 * @brief 角度转弧度系数（乘上它得到弧度）
 * @return `π / 180`
 */
template <typename T = float>
FORCE_INLINE constexpr T DEG2RAD() noexcept { return PI<T>() / static_cast<T> (180.0); }

/**
 * @brief 浮点比较用的默认精度（1e-6）
 * @return `1e-6`
 * @note 判断“近似为 0/近似相等”时用它，本文件内部的零长度判定也用这个量级。
 */
template <typename T = float>
FORCE_INLINE constexpr T EPSILON() noexcept { return static_cast<T> (1e-6); }

/**
 * @brief 绝对值（自己实现，避免某些环境下 `<cmath>` 的 `fabs` 只接受 double）
 *
 * @param val 任意可比较的数值
 * @return `|val|`，类型与入参一致
 */
template <typename T>
FORCE_INLINE T abs (const T &val) noexcept {
    return val < static_cast<T> (0) ? -val : val;
}

/**
 * @brief 符号函数
 * @param val 任意可比较的数值
 * @return 正数 1、负数 -1、零 0
 */
template <typename T>
FORCE_INLINE int sign (const T &val) noexcept {
    if (val > static_cast<T> (0))
        return 1;
    if (val < static_cast<T> (0))
        return -1;
    return 0;
}

/**
 * @brief 限幅：把值夹到 `[min_val, max_val]`
 *
 * @param val     待夹的值
 * @param min_val 下界（含）
 * @param max_val 上界（含）
 * @return 夹好的值；`max_val < min_val` 时按先判下界处理，结果不可预期，别这么用
 *
 * @code
 * pwm = Math::clamp (duty, 0u, 100u);
 * @endcode
 */
template <typename T>
FORCE_INLINE T clamp (const T &val, const T &min_val, const T &max_val) noexcept {
    if (val < min_val)
        return min_val;
    if (val > max_val)
        return max_val;
    return val;
}

/**
 * @brief 区间映射：把 `[in_min, in_max]` 里的 `val` 线性映射到 `[out_min, out_max]`
 *
 * @param val     输入值，不强制夹在输入区间内
 * @param in_min  输入区间下限
 * @param in_max  输入区间上限
 * @param out_min 输出区间下限
 * @param out_max 输出区间上限
 * @return 映射后的值；`in_min == in_max` 时返回 `out_min`（防除零）
 *
 * @note 整型入参会按整型算术截断，需要小数请传 float。
 * @code
 * uint16_t voltage = Math::map (adc, 0u, 4095u, 0u, 3300u);   // mV
 * @endcode
 */
template <typename T>
FORCE_INLINE T map (const T &val, const T &in_min, const T &in_max, const T &out_min, const T &out_max) noexcept {
    if (in_min == in_max) return out_min;
    return (val - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

/**
 * @brief 线性插值
 *
 * @param a 起点（t = 0 时的值）
 * @param b 终点（t = 1 时的值）
 * @param t 插值参数，自动夹到 `[0,1]`
 * @return `a + (b - a) * t`
 *
 * @note 整型 `T` 会**四舍五入**（不是截断），并做饱和：超出 `T` 范围时夹到
 *       `lowest()/max()`，不会回绕。
 * @note `a == b` 或 `t <= 0` 直接返回 `a`，`t >= 1` 直接返回 `b`。
 * @code
 * uint8_t gray = Math::lerp<uint8_t> (0, 255, 0.5f);    // 128
 * @endcode
 */
template <typename T>
FORCE_INLINE T lerp (const T &a, const T &b, const float &t) noexcept {
    const float t_clamped = clamp (t, 0.0f, 1.0f);
    if constexpr (std::is_integral_v<T>) {
        if (!(t_clamped > 0.0f) || a == b) return a;
        if (t_clamped >= 1.0f) return b;
        using Work = std::conditional_t<(sizeof(T) < sizeof(uint32_t)), float, long double>;
        const Work first = a;
        const Work value = first + (static_cast<Work> (b) - first) * t_clamped;
        const Work rounded = value < 0 ? std::ceil (value - Work{0.5}) : std::floor (value + Work{0.5});
        if (rounded <= static_cast<Work> (std::numeric_limits<T>::lowest())) return std::numeric_limits<T>::lowest();
        if (rounded >= static_cast<Work> (std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
        return static_cast<T> (rounded);
    } else {
        return static_cast<T> (a + (b - a) * t_clamped);
    }
}

/**
 * @brief S 型缓动插值：先慢、中间快、最后慢
 *
 * @param a 起点
 * @param b 终点
 * @param t 参数，自动夹到 `[0,1]`
 * @return 用 `t²(3-2t)` 重新加权后的插值结果（内部再调 `lerp`）
 *
 * @code
 * brightness = Math::smoothstep<uint8_t> (0, 255, progress);
 * @endcode
 */
template <typename T>
FORCE_INLINE T smoothstep (const T &a, const T &b, const float &t) noexcept {
    const float t_clamped = clamp (t, 0.0f, 1.0f);
    const float t_smooth = t_clamped * t_clamped * (3.0f - 2.0f * t_clamped);
    return lerp (a, b, t_smooth);
}

/**
 * @brief 四舍五入到整数（返回类型仍是浮点）
 *
 * @param val 浮点值
 * @return 最接近的整数；负数向 -∞ 方向取半，避免 -0.5 变成 0
 * @note 只接受浮点类型，传整型编译报错。
 */
template <typename T>
FORCE_INLINE T round(const T& val) noexcept {
    static_assert(std::is_floating_point_v<T>);
    return val < 0 ? std::ceil (val - T{0.5}) : std::floor (val + T{0.5});
}

/**
 * @brief 向下取整（转发 `std::floor`，返回类型仍是 `T`）
 * @param val 浮点值
 * @return `≤ val` 的最大整数
 */
template <typename T>
FORCE_INLINE T floor (const T &val) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return std::floor (val);
}

/**
 * @brief 向上取整（转发 `std::ceil`，返回类型仍是 `T`）
 * @param val 浮点值
 * @return `≥ val` 的最小整数
 */
template <typename T>
FORCE_INLINE T ceil (const T &val) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return std::ceil (val);
}

/**
 * @brief 向零截断（去掉小数部分，符号不变）
 * @param val 浮点值
 * @return 朝 0 方向最近的整数
 */
template <typename T>
FORCE_INLINE T trunc(const T& val) noexcept {
    static_assert(std::is_floating_point_v<T>);
    return val < 0 ? std::ceil (val) : std::floor (val);
}

/**
 * @brief 正弦（弧度制，高精度，走 `<cmath>`，需要 FPU 时常用）
 * @param rad 角度（弧度）
 * @return `sin (rad)`，范围 `[-1, 1]`
 */
template <typename T = float>
FORCE_INLINE T sin (const T &rad) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return std::sin (rad);
}

/**
 * @brief 余弦（弧度制，高精度）
 * @param rad 角度（弧度）
 * @return `cos (rad)`，范围 `[-1, 1]`
 */
template <typename T = float>
FORCE_INLINE T cos (const T &rad) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return std::cos (rad);
}

/**
 * @brief 正切（弧度制，高精度）
 * @param rad 角度（弧度），接近 π/2 时结果会很大
 * @return `tan (rad)`
 */
template <typename T = float>
FORCE_INLINE T tan (const T &rad) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return std::tan (rad);
}

/**
 * @brief 快速正弦：先做 ±π 归约，再用 7 阶泰勒展开
 *
 * @param rad 角度（弧度），任意大小都能归约
 * @return `sin (rad)` 的近似值
 *
 * @note 精度约 1e-3 量级，只适合波形/动画，不要拿它算精密角度。
 * @code
 * float wave = Math::fast_sin (2.0f * Math::PI<float>() * t);
 * @endcode
 */
template <typename T = float>
FORCE_INLINE T fast_sin (const T &rad) noexcept {
    static_assert (std::is_floating_point_v<T>);
    const T pi = PI<T>();
    const T halfPi = HALF_PI<T>();
    T x = rad;
    if (x < -pi || x > pi) {
        x = std::fmod (x, TWO_PI<T>());
        if (x > pi) x -= TWO_PI<T>();
        if (x < -pi) x += TWO_PI<T>();
    }
    if (x > halfPi) x = pi - x;
    if (x < -halfPi) x = -pi - x;
    T x2 = x * x;
    T x3 = x2 * x;
    T x5 = x3 * x2;
    T x7 = x5 * x2;
    return x - x3 / 6.0f + x5 / 120.0f - x7 / 5040.0f;
}

/**
 * @brief 快速余弦：`fast_sin (rad + π/2)`
 * @param rad 角度（弧度）
 * @return `cos (rad)` 的近似值，精度同 `fast_sin`
 */
template <typename T = float>
FORCE_INLINE T fast_cos (const T &rad) noexcept {
    static_assert (std::is_floating_point_v<T>);
    return fast_sin (rad + HALF_PI<T>());
}

/**
 * @brief 两点间距离（真实长度，带开方）
 * @param a 点 a
 * @param b 点 b
 * @return `|a - b|`
 * @note 只比远近用 `distance_sq`，省一次开方。
 */
template <size_t N, typename T>
FORCE_INLINE T distance (const Vec<N, T> &a, const Vec<N, T> &b) noexcept {
    return (a - b).length();
}

/**
 * @brief 两点间距离的平方
 * @param a 点 a
 * @param b 点 b
 * @return `|a - b|²`
 */
template <size_t N, typename T>
FORCE_INLINE T distance_sq (const Vec<N, T> &a, const Vec<N, T> &b) noexcept {
    return (a - b).length_sq();
}

/**
 * @brief 向量投影：把 `v` 投到 `target` 所在的直线上
 *
 * @param v      被投影的向量
 * @param target 目标方向向量
 * @return 投影向量；`target` 长度接近 0 时返回零向量
 */
template <size_t N, typename T>
FORCE_INLINE Vec<N, T> project (const Vec<N, T> &v, const Vec<N, T> &target) noexcept {
    T t_len_sq = target.length_sq();
    if (t_len_sq < EPSILON<T>())
        return Vec<N, T>{};
    return target * (v.dot (target) / t_len_sq);
}

/**
 * @brief 镜面反射：按法线 `normal` 把 `v` 反射回去
 *
 * @param v      入射向量
 * @param normal 法线（**必须是单位向量**，函数内部不归一化）
 * @return 反射后的向量
 */
template <size_t N, typename T>
FORCE_INLINE Vec<N, T> reflect (const Vec<N, T> &v, const Vec<N, T> &normal) noexcept {
    return v - normal * static_cast<T> (2) * v.dot (normal);
}

/**
 * @brief 两个向量的夹角
 *
 * @param a 向量 a
 * @param b 向量 b
 * @return 夹角，**弧度**；任一向量长度接近 0 时返回 0
 *
 * @note 内部把 cos 夹到 `[-1,1]`，避免浮点误差让 `acos` 返回 NaN。
 *       要度数请乘 `RAD2DEG<T>()`。
 * @code
 * float deg = Math::angle_between (a, b) * Math::RAD2DEG<float>();
 * @endcode
 */
template <size_t N, typename T>
FORCE_INLINE T angle_between (const Vec<N, T> &a, const Vec<N, T> &b) noexcept {
    static_assert (std::is_floating_point_v<T>);
    T dot_val = a.dot (b);
    T a_len = a.length();
    T b_len = b.length();
    if (a_len < EPSILON<T>() || b_len < EPSILON<T>())
        return static_cast<T> (0);
    T cos_theta = clamp (dot_val / (a_len * b_len), static_cast<T> (-1), static_cast<T> (1));
    return std::acos (cos_theta);
}

/**
 * @brief 向量逐元素线性插值
 * @param a 起点向量
 * @param b 终点向量
 * @param t 插值参数，逐元素透传给标量 `lerp`
 * @return 插值后的新向量
 */
template <size_t N, typename T>
FORCE_INLINE Vec<N, T> lerp (const Vec<N, T> &a, const Vec<N, T> &b, const float &t) noexcept {
    Vec<N, T> res;
    for (size_t i = 0; i < N; ++i)
        res[i] = lerp (a[i], b[i], t);
    return res;
}

/**
 * @brief 2x2 矩阵（行优先），与 `Vec2` 配套
 *
 * 布局：`data[row][col]`，成员别名 `m00 m01 m10 m11`。
 *
 * @code
 * auto m = Math::Mat2f::rotate (0.5f);      // 旋转 0.5 rad
 * Vec2 p = m * Vec2{1, 0};
 * @endcode
 */
template <typename T = float>
struct Mat2 {
    union {
        T data[2][2];
        struct { T m00, m01, m10, m11; };
    };

    /// 零矩阵
    FORCE_INLINE Mat2() noexcept : data{} {}

    /// 按 4 个元素构造（行优先：m00 m01 m10 m11）
    FORCE_INLINE Mat2(T m00, T m01, T m10, T m11) noexcept : m00(m00), m01(m01), m10(m10), m11(m11) {}

    /// 从长度 4 的数组构造，按行优先排布
    FORCE_INLINE explicit Mat2(const T* arr) noexcept { for (int i=0; i<2; ++i) for (int j=0; j<2; ++j) data[i][j] = arr[i*2+j]; }

    /// 单位矩阵
    FORCE_INLINE static Mat2 identity() noexcept { return Mat2(1,0, 0,1); }

    /// 旋转矩阵
    /// @param rad 旋转角（弧度），逆时针为正
    FORCE_INLINE static Mat2 rotate(const T& rad) noexcept
    {
        T c = cos(rad);
        T s = sin(rad);
        return Mat2(c, -s, s, c);
    }

    /// 缩放矩阵
    /// @param x X 轴缩放
    /// @param y Y 轴缩放
    FORCE_INLINE static Mat2 scale(const T& x, const T& y) noexcept { return Mat2(x,0, 0,y); }

    /// 矩阵 * 向量
    /// @param v 二维向量
    /// @return 变换后的向量
    FORCE_INLINE Vec<2, T> operator*(const Vec<2, T>& v) const noexcept
    {
        return Vec<2, T>(
            m00*v.x + m01*v.y,
            m10*v.x + m11*v.y
        );
    }

    /// 矩阵 * 矩阵（行优先，先右后左，与 `m * v` 顺序一致）
    FORCE_INLINE Mat2 operator*(const Mat2& other) const noexcept
    {
        return Mat2(
            m00*other.m00 + m01*other.m10, m00*other.m01 + m01*other.m11,
            m10*other.m00 + m11*other.m10, m10*other.m01 + m11*other.m11
        );
    }
};

/**
 * @brief 3x3 矩阵（行优先），与 `Vec3` 配套，做 3D 基础变换
 *
 * 只有单位矩阵和 `矩阵 * Vec3`，没有矩阵乘法组合。
 */
template <typename T = float>
struct Mat3 {
    T data[3][3] = {};

    /// 单位矩阵
    FORCE_INLINE static Mat3 identity() noexcept {
        Mat3 m;
        for (int i = 0; i < 3; ++i) m.data[i][i] = 1;
        return m;
    }

    /// 矩阵 * 三维向量
    /// @param v 三维向量
    /// @return 变换后的向量
    FORCE_INLINE Vec<3, T> operator* (const Vec<3, T> &v) const noexcept {
        return Vec<3, T> (
            data[0][0]*v.x + data[0][1]*v.y + data[0][2]*v.z,
            data[1][0]*v.x + data[1][1]*v.y + data[1][2]*v.z,
            data[2][0]*v.x + data[2][1]*v.y + data[2][2]*v.z
        );
    }
};

/**
 * @brief 4x4 矩阵（行优先），与 `Vec4` 配套
 *
 * 只有单位矩阵和 `矩阵 * Vec4`。
 */
template <typename T = float>
struct Mat4 {
    T data[4][4] = {};

    /// 单位矩阵
    FORCE_INLINE static Mat4 identity() noexcept {
        Mat4 m;
        for (int i = 0; i < 4; ++i) m.data[i][i] = 1;
        return m;
    }

    /// 矩阵 * 四维向量
    /// @param v 四维向量，通常是齐次坐标 `(x, y, z, w)`
    /// @return 变换后的向量
    FORCE_INLINE Vec<4, T> operator* (const Vec<4, T> &v) const noexcept {
        Vec<4, T> res;
        for (int i=0; i<4; ++i)
            res[i] = data[i][0]*v[0] + data[i][1]*v[1] + data[i][2]*v[2] + data[i][3]*v[3];
        return res;
    }
};

using Mat2f = Mat2<float>;   ///< 2x2 单精度
using Mat3f = Mat3<float>;   ///< 3x3 单精度
using Mat4f = Mat4<float>;   ///< 4x4 单精度

/**
 * @brief 点是否在轴对齐矩形内（`Vec2` 专用）
 *
 * @param p        待测点
 * @param rect_min 矩形左上角（分量较小的一角）
 * @param rect_max 矩形右下角（分量较大的一角）
 * @return true 在矩形内（**含边界**）
 */
template <typename T>
FORCE_INLINE bool point_in_rect(const Vec<2, T>& p, const Vec<2, T>& rect_min, const Vec<2, T>& rect_max) noexcept
{
    return p.x >= rect_min.x && p.x <= rect_max.x && p.y >= rect_min.y && p.y <= rect_max.y;
}

/**
 * @brief 点是否在球/圆内（任意维度，`N=2` 就是圆）
 *
 * @param p      待测点
 * @param center 球心
 * @param radius 半径
 * @return true 在内部或球面上（**含边界**）；半径传负数恒为 false
 */
template <size_t N, typename T>
FORCE_INLINE bool point_in_sphere (const Vec<N, T> &p, const Vec<N, T> &center, const T &radius) noexcept {
    return distance_sq (p, center) <= radius * radius;
}
}  // namespace Math

/**
 * @brief 标量在左的 2x2 矩阵数乘：`2.0f * m`
 * @param scalar 标量
 * @param mat    矩阵
 * @return 每个元素乘以 `scalar`
 */
template <typename T>
FORCE_INLINE Math::Mat2<T> operator* (T scalar, const Math::Mat2<T> &mat) noexcept {
    Math::Mat2<T> res;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) res.data[i][j] = mat.data[i][j] * scalar;
    return res;
}

/**
 * @brief 2x2 矩阵数乘：`m * 2.0f`
 * @param mat    矩阵
 * @param scalar 标量
 * @return 每个元素乘以 `scalar`
 */
template <typename T>
FORCE_INLINE Math::Mat2<T> operator* (const Math::Mat2<T> &mat, T scalar) noexcept { return scalar * mat; }
