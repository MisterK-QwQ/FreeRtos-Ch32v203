#pragma once

#include <cmath>
#include <type_traits>

#ifdef __embedded__
#define FORCE_INLINE [[gnu::always_inline]] inline
#else
#define FORCE_INLINE inline
#endif

/**
 * @file Vector.hpp
 * @brief 2~4 维向量模板 `Vec<N, T>`，零依赖、可常量初始化
 *
 * 三套名字共用一份内存：`data[i]` / `x,y,z,w` / `r,g,b,a`。
 * 写坐标用 `x/y`，写颜色用 `r/g/b`。运算全部逐元素，不分配内存。
 *
 * @code
 * Vec2 p{1.0f, 2.0f};          // explicit 构造，注意要写花括号
 * float len = p.length();      // √5 ≈ 2.236
 * Vec2 q = p * 2.0f;           // 数乘
 * float d = p.dot (q);         // 点积
 * @endcode
 *
 * @warning union 里的 `x/y/z/w`、`r/g/b/a` 固定按 4 个成员排版，数组却只有 `N` 个；
 *          对 `Vec2`/`Vec3` 读写不存在的 `.z/.w` 会越界且编译器不报错。
 */
template <size_t N, typename T = float>
struct Vec {
    static_assert (N >= 2 && N <= 4, "Vector dimension must be 2, 3 or 4");

    union {
        T data[N];

        struct {
            T x;
            T y;
            T z;
            T w;
        };

        struct {
            T r;
            T g;
            T b;
            T a;
        };
    };

    /**
     * @brief 默认构造：所有分量置 0
     */
    FORCE_INLINE Vec() noexcept : data{} { }

    /**
     * @brief 按分量构造，参数个数必须正好是 `N`，且都能隐式转成 `T`
     *
     * @tparam Args 各分量
     * @note `explicit`：不能写 `Vec2 v = {1, 2};`，要写 `Vec2 v{1, 2};`
     */
    template <typename... Args,
              std::enable_if_t<sizeof...(Args) == N && (std::is_convertible_v<Args, T> && ...), int> = 0>
    FORCE_INLINE explicit Vec (Args &&...args) noexcept : data{static_cast<T> (args)...} {}

    /**
     * @brief 从长度为 `N` 的数组构造
     * @param arr 源数组，读前面 `N` 个元素
     */
    FORCE_INLINE explicit Vec (const T *arr) noexcept {
        for (size_t i = 0; i < N; ++i)
            data[i] = arr[i];
    }

    /**
     * @brief 下标访问（可写）
     * @param idx 0..N-1，不检查越界
     * @return 分量引用
     */
    FORCE_INLINE T &operator[] (size_t idx) noexcept { return data[idx]; }

    /**
     * @brief 下标访问（只读）
     * @param idx 0..N-1
     * @return 分量常量引用
     */
    FORCE_INLINE const T &operator[] (size_t idx) const noexcept { return data[idx]; }

    /**
     * @brief 逐元素相加
     * @param other 另一个同维向量
     * @return 新向量
     */
    FORCE_INLINE Vec operator+ (const Vec &other) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] + other.data[i];
        return res;
    }

    /**
     * @brief 逐元素相减
     * @param other 另一个同维向量
     * @return 新向量
     */
    FORCE_INLINE Vec operator- (const Vec &other) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] - other.data[i];
        return res;
    }

    /**
     * @brief 数乘
     * @param scalar 标量
     * @return 每个分量乘以 `scalar`
     */
    FORCE_INLINE Vec operator* (T scalar) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] * scalar;
        return res;
    }

    /**
     * @brief 数除
     * @param scalar 标量；为 0 时按 IEEE 规则得到 inf/nan，不额外检查
     * @return 每个分量除以 `scalar`
     */
    FORCE_INLINE Vec operator/ (T scalar) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] / scalar;
        return res;
    }

    /**
     * @brief 就地加
     * @param other 另一个同维向量
     * @return 自身引用，可链式调用
     */
    FORCE_INLINE Vec &operator+= (const Vec &other) noexcept {
        for (size_t i = 0; i < N; ++i)
            data[i] += other.data[i];
        return *this;
    }

    /**
     * @brief 就地减
     * @param other 另一个同维向量
     * @return 自身引用
     */
    FORCE_INLINE Vec &operator-= (const Vec &other) noexcept {
        for (size_t i = 0; i < N; ++i)
            data[i] -= other.data[i];
        return *this;
    }

    /**
     * @brief 就地数乘
     * @param scalar 标量
     * @return 自身引用
     */
    FORCE_INLINE Vec &operator*= (T scalar) noexcept {
        for (size_t i = 0; i < N; ++i)
            data[i] *= scalar;
        return *this;
    }

    /**
     * @brief 就地数除
     * @param scalar 标量
     * @return 自身引用
     */
    FORCE_INLINE Vec &operator/= (T scalar) noexcept {
        for (size_t i = 0; i < N; ++i)
            data[i] /= scalar;
        return *this;
    }

    /**
     * @brief 点积
     * @param other 另一个同维向量
     * @return 各分量乘积之和
     */
    FORCE_INLINE T dot (const Vec &other) const noexcept {
        T res = 0;
        for (size_t i = 0; i < N; ++i)
            res += data[i] * other.data[i];
        return res;
    }

    /**
     * @brief 模长（欧氏长度）
     * @return `sqrt (dot (self, self))`
     * @note 只比大小用 `length_sq()`，省一次开方。
     */
    FORCE_INLINE T length() const noexcept {
        return std::sqrt (dot (*this));
    }

    /**
     * @brief 模长平方
     * @return `dot (self, self)`，比 `length()` 省一次 sqrt
     */
    FORCE_INLINE T length_sq() const noexcept {
        return dot (*this);
    }

    /**
     * @brief 归一化成单位向量
     * @return 长度约为 1 的新向量；长度小于 1e-8 时返回零向量（不会除零）
     */
    FORCE_INLINE Vec normalized() const noexcept {
        T len = length();
        if (len < 1e-8f)
            return Vec{};
        return *this / len;
    }

    /**
     * @brief 取反
     * @return 每个分量取负的新向量
     */
    FORCE_INLINE Vec operator-() const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = -data[i];
        return res;
    }

    /**
     * @brief 逐元素乘（Hadamard 积），与 `operator* (T scalar)` 重载区分
     * @param other 另一个同维向量
     * @return 逐分量相乘的结果
     */
    FORCE_INLINE Vec operator* (const Vec &other) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] * other.data[i];
        return res;
    }

    /**
     * @brief 逐元素除
     * @param other 另一个同维向量
     * @return 逐分量相除的结果（除数为 0 时按 IEEE 规则）
     */
    FORCE_INLINE Vec operator/ (const Vec &other) const noexcept {
        Vec res;
        for (size_t i = 0; i < N; ++i)
            res.data[i] = data[i] / other.data[i];
        return res;
    }
};

using Vec2 = Vec<2, float>;   ///< 2D 浮点：坐标、尺寸
using Vec3 = Vec<3, float>;   ///< 3D 浮点：颜色、位置
using Vec4 = Vec<4, float>;   ///< 4D 浮点
using Vec2i = Vec<2, int>;    ///< 2D 整型：像素坐标
using Vec3i = Vec<3, int>;    ///< 3D 整型
using Vec4i = Vec<4, int>;    ///< 4D 整型

/**
 * @brief 三维叉积（只对 `Vec<3, T>` 有意义）
 *
 * @param a 向量 a
 * @param b 向量 b
 * @return `a × b`，方向按右手定则
 * @code
 * Vec3 n = cross (u, v);      // 由两条边求平面法线
 * @endcode
 */
FORCE_INLINE Vec3 cross (const Vec3 &a, const Vec3 &b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x};
}

/**
 * @brief 标量在左侧的数乘，让 `2.0f * v` 也成立
 * @param scalar 标量
 * @param vec    向量
 * @return 数乘结果
 */
template <size_t N, typename T>
FORCE_INLINE Vec<N, T> operator* (T scalar, const Vec<N, T> &vec) noexcept {
    return vec * scalar;
}

/**
 * @brief 相等比较
 * @param a 向量 a
 * @param b 向量 b
 * @return 浮点分量按 1e-6 容差逐个比较，整型精确比较
 */
template <size_t N, typename T>
FORCE_INLINE bool operator== (const Vec<N, T> &a, const Vec<N, T> &b) noexcept {
    if constexpr (std::is_floating_point_v<T>) {
        constexpr T epsilon = 1e-6f;
        for (size_t i = 0; i < N; ++i) {
            if (std::abs (a[i] - b[i]) > epsilon)
                return false;
        }
    } else {
        for (size_t i = 0; i < N; ++i) {
            if (a[i] != b[i])
                return false;
        }
    }
    return true;
}

/**
 * @brief 不等比较
 * @param a 向量 a
 * @param b 向量 b
 * @return `!(a == b)`
 */
template <size_t N, typename T>
FORCE_INLINE bool operator!= (const Vec<N, T> &a, const Vec<N, T> &b) noexcept {
    return !(a == b);
}
