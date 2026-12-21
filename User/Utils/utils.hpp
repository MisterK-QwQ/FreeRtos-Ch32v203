#pragma once
#include "ch32v20x_conf.h"
#include "Math.hpp"
#include "TimerUtil.hpp"
#ifndef FORCE_INLINE
    #if defined(__ARMCC_VERSION)
        #define FORCE_INLINE __forceinline
    #elif defined(__GNUC__)
        #define FORCE_INLINE inline __attribute__((always_inline))
    #else
        #define FORCE_INLINE inline
    #endif
#endif


/**
 * @file utils.hpp
 * @brief 信号处理小工具：滑动均值、中值、一阶指数滤波，以及带缓动的数值过渡
 *
 * 三个滤波器接口完全一致：`Update (sample)` 输入一个样本，返回滤波后的值。
 * 注意它们是**有状态对象**，每路信号必须各持一个实例：
 *
 * @code
 * Utils::MovingAverage<uint16_t, 8> adc1;      // 8 点滑动均值
 * Utils::MedianFilter<uint16_t, 3>  adc2;      // 3 点中值
 * uint16_t v1 = adc1.Update (raw1);
 * uint16_t v2 = adc2.Update (raw2);
 * @endcode
 *
 * @warning 内部数组初值全是 0，上电后前 `Window` 个样本的均值/中值会被 0 拉低，
 *          真实读数之前先灌几次样本预热，或忽略前几个结果。
 */
namespace Utils {

/**
 * @brief 滑动（移动）平均值滤波
 *
 * 用环形缓冲 + 增量求和，每个样本只做一次加、一次减，O(1)。
 *
 * @tparam T      样本类型，默认 `uint16_t`；整型要求不超过 4 字节
 * @tparam Window 窗口长度，必须大于 0；越大越平滑、响应越慢
 *
 * @note 整型时累加器自动选 `int32_t`（T ≤ 2 字节）或 `int64_t`（T 为 4 字节），
 *       不会在 65535 求和时溢出。
 * @note 除法是 C 的截断取整，不四舍五入。
 * @code
 * Utils::MovingAverage<uint16_t, 8> avg;
 * for (;;) { uint16_t out = avg.Update (ADC_Read()); }
 * @endcode
 */
template <typename T = uint16_t, size_t Window = 8>
class MovingAverage {
    using Sum = std::conditional_t<!std::is_integral_v<T>, T,
        std::conditional_t<(sizeof (T) <= 2), int32_t, int64_t>>;
    static_assert (Window > 0, "Moving-average window must be positive");
    static_assert (!std::is_integral_v<T> || sizeof (T) <= 4,
                   "Integral samples must be at most 32 bits");

  public:
    /**
     * @brief 送进一个样本，返回当前窗口的平均值
     *
     * @param sample 新样本，单位由业务决定（原始 ADC 码值、毫伏等）
     * @return 最近 `Window` 个样本的算术平均（截断取整）
     *
     * @note 前 `Window` 次调用时窗口里还混着初始 0，结果偏低。
     */
    T Update (T sample) noexcept {
        sum_ -= samples_[index_];
        sum_ += sample;
        samples_[index_] = sample;
        index_ = (index_ + 1) % Window;
        return static_cast<T> (sum_ / static_cast<Sum> (Window));
    }

  private:
    T samples_[Window] = {};
    size_t index_ = 0;
    Sum sum_ = 0;
};

/**
 * @brief 中值滤波：能干净地剔掉单个尖峰，代价是排序开销
 *
 * @tparam T      样本类型，默认 `uint16_t`
 * @tparam Window 窗口长度，**必须是奇数**（否则取不到唯一中值）
 *
 * @note 每次 `Update` 都对窗口副本做插入排序，复杂度 O(Window²)，窗口别开大。
 * @note 前 `Window` 次调用的窗口里混着初始 0，中值可能直接是 0。
 * @code
 * Utils::MedianFilter<uint16_t, 3> med;     // 去掉单点毛刺
 * uint16_t stable = med.Update (ADC_Read());
 * @endcode
 */
template <typename T = uint16_t, size_t Window = 3>
class MedianFilter {
    static_assert (Window % 2 == 1, "Median-filter window must be odd");

  public:
    /**
     * @brief 送进一个样本，返回窗口中位数
     *
     * @param sample 新样本
     * @return 窗口内按大小排好后的中间值
     */
    T Update (T sample) noexcept {
        samples_[index_] = sample;
        index_ = (index_ + 1) % Window;
        T sorted[Window];
        for (size_t i = 0; i < Window; ++i) sorted[i] = samples_[i];

        for (size_t i = 1; i < Window; ++i) {
            const T value = sorted[i];
            size_t j = i;
            while (j > 0 && sorted[j - 1] > value) {
                sorted[j] = sorted[j - 1];
                --j;
            }
            sorted[j] = value;
        }
        return sorted[Window / 2];
    }

  private:
    T samples_[Window] = {};
    size_t index_ = 0;
};

/**
 * @brief 一阶指数滤波（低通），用一个分数当系数，全程整数运算
 *
 * 递推式：`y = α·x/Scale + (1 - α/Scale)·y_prev`，
 * 默认 `Alpha=1, Scale=10` 即 α = 0.1：越小的 α 越平滑、越滞后。
 *
 * @tparam T     样本类型，默认 `uint16_t`
 * @tparam Alpha 分子，必须小于 `Scale`
 * @tparam Scale 分母，决定精度（10 表示 0.1 步进）
 *
 * @note 整型时内部用 `int64_t` 计算，不会中途溢出。
 * @note 无需预热数组，但第一个输出是 `sample·α`，同样偏低，必要时先 `Update` 一次原值。
 * @code
 * Utils::ExponentialFilter<uint16_t, 1, 10> lpf;   // α = 0.1
 * uint16_t smooth = lpf.Update (ADC_Read());
 * @endcode
 */
template <typename T = uint16_t, size_t Alpha = 1, size_t Scale = 10>
class ExponentialFilter {
    static_assert (Alpha < Scale, "Alpha must be less than scale");

  public:
    /**
     * @brief 送进一个样本，返回滤波后的值
     * @param sample 新样本
     * @return 本次递推结果（已写回内部状态）
     */
    T Update (T sample) noexcept {
        using Value = std::conditional_t<std::is_integral_v<T>, int64_t, T>;
        const Value next = static_cast<Value> (Alpha) * sample
            + static_cast<Value> (Scale - Alpha) * previous_;
        previous_ = static_cast<T> (next / static_cast<Value> (Scale));
        return previous_;
    }

  private:
    T previous_ = 0;
};

// ---------------------------------------------------------------------------
// 兼容入口：给“只有一路 ADC”的老代码用
//
// @warning 这些函数内部是 `static` 实例，**同一个模板实参全程序共享历史**。
//          两路及以上必须改用上面的类各自建对象，否则两路数据互相污染。
// ---------------------------------------------------------------------------

/**
 * @brief 单路滑动均值（兼容入口）
 * @tparam T          样本类型
 * @tparam cache_size 窗口长度，默认 8
 * @param new_val     新样本
 * @return 窗口平均值
 */
template <typename T = uint16_t, size_t cache_size = 8>
FORCE_INLINE T adc_filter_moving_average (T new_val) noexcept {
    static MovingAverage<T, cache_size> filter;
    return filter.Update (new_val);
}

/**
 * @brief 单路中值滤波（兼容入口）
 * @tparam T          样本类型
 * @tparam cache_size 窗口长度（必须奇数），默认 3
 * @param new_val     新样本
 * @return 窗口中位数
 */
template <typename T = uint16_t, size_t cache_size = 3>
FORCE_INLINE T adc_filter_median (T new_val) noexcept {
    static MedianFilter<T, cache_size> filter;
    return filter.Update (new_val);
}

/**
 * @brief 单路“先中值再滑动均值”（兼容入口）
 * @tparam T          样本类型
 * @tparam median_size 中值窗口（奇数），默认 3
 * @tparam avg_size    均值窗口，默认 8
 * @param new_val     新样本
 * @return 两级滤波后的值
 */
template <typename T = uint16_t, size_t median_size = 3, size_t avg_size = 8>
FORCE_INLINE T adc_filter_median_average (T new_val) noexcept {
    return adc_filter_moving_average<T, avg_size> (adc_filter_median<T, median_size> (new_val));
}

/**
 * @brief 单路指数滤波（兼容入口）
 * @tparam T          样本类型
 * @tparam alpha_frac 分子，默认 1
 * @tparam alpha_den  分母，默认 10（即 α = 0.1）
 * @param new_val     新样本
 * @return 滤波后的值
 */
template <typename T = uint16_t, size_t alpha_frac = 1, size_t alpha_den = 10>
FORCE_INLINE T adc_filter_exponential (T new_val) noexcept {
    static ExponentialFilter<T, alpha_frac, alpha_den> filter;
    return filter.Update (new_val);
}

/**
 * @brief 带时间的数值过渡（缓动），用来做屏幕亮度、音量、动画位置
 *
 * 典型用法：目标变了就 `setTarget`，然后在循环里周期性 `update`，
 * 数值会在 `ms` 毫秒内从当前值平滑走到目标。
 *
 * @tparam T 数值类型（整型会自动四舍五入并饱和）
 *
 * @code
 * Utils::LerpValue<uint8_t> brightness{0};
 * brightness.setTarget (200, 300);      // 300ms 内从 0 渐亮到 200
 * for (;;) {
 *     Panel::SetBrightness (brightness.update());
 *     vTaskDelay (pdMS_TO_TICKS (10));
 * }
 * @endcode
 *
 * @warning 依赖 `TimerUtil::getCurrentMs()`，必须在调度器启动之后用。
 */
template <typename T>
struct LerpValue {
    T start = {};            ///< 本次过渡的起点
    T current = {};          ///< 当前值（每帧更新）
    T target = {};           ///< 目标值
    uint32_t duration_ms = 0;///< 过渡总时长，0 表示瞬时到位
    uint32_t start_ms = 0;   ///< 过渡开始的时刻（ms）
    bool active = false;     ///< 是否还在过渡中
    bool smooth = true;      ///< true 用 smoothstep（两头缓），false 用线性 lerp

    LerpValue() = default;

    /**
     * @brief 用初始值构造，起止值都设成它
     * @param initial 初始值
     */
    explicit LerpValue(T initial) : start(initial), current(initial), target(initial) {}

    /**
     * @brief 立刻把当前值、起止值都设成 `value`，取消正在进行的过渡
     * @param value 新的当前值
     */
    void reset(T value) {
        start = value;
        current = value;
        target = value;
        duration_ms = 0;
        start_ms = TimerUtil::getCurrentMs();
        active = false;
    }

    /**
     * @brief 设定新目标，从“当前值”开始计时过渡
     *
     * @param new_target     目标值
     * @param ms             过渡时长，单位毫秒；0 表示立即到位
     * @param use_smoothstep true 用 S 型缓动（默认），false 用线性插值
     *
     * @note 起止相同时直接完成，`active` 置 false。
     */
    void setTarget(T new_target, uint32_t ms, bool use_smoothstep = true) {
        start = current;
        target = new_target;
        duration_ms = ms;
        start_ms = TimerUtil::getCurrentMs();
        smooth = use_smoothstep;
        active = true;

        if (duration_ms == 0 || start == target) {
            current = target;
            active = false;
        }
    }

    /**
     * @brief 推进到“现在”对应的值并返回
     *
     * @return 当前值；已经到达目标时就是 `target`
     * @note 需要周期性调用（放在循环/动画帧里），调用频率决定动画顺滑度。
     */
    T update() {
        if (!active) return current;

        const uint32_t now = TimerUtil::getCurrentMs();
        const uint32_t elapsed = now - start_ms;

        if (elapsed >= duration_ms) {
            current = target;
            active = false;
            return current;
        }

        const float t = static_cast<float>(elapsed) / static_cast<float>(duration_ms);
        current = smooth ? Math::smoothstep<T>(start, target, t) : Math::lerp<T>(start, target, t);
        return current;
    }

    /**
     * @brief 过渡是否已经结束
     * @return true 已停在目标值；false 还在动
     */
    bool finished() const {
        return !active;
    }
};

}  // namespace Utils
