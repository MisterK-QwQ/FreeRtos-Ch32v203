#pragma once
#include "ch32v20x.h"
#include "ch32v20x_gpio.h"
#include "Utils/FnTraits.hpp"

/**
 * @file Gpio.hpp
 * @brief 设备基类：一只（或一组）引脚 + 一份 `GPIO_InitTypeDef` + 一个初始化回调
 *
 * `GpioManager` 负责登记、查重、上时钟、调 `GPIO_Init`，本类只存“我是谁、我占哪只脚”。
 *
 * @code
 * class Led : public Gpio {
 *   public:
 *     Led() : Gpio (GPIOA, GPIO_InitTypeDef{GPIO_Pin_5, GPIO_Speed_50MHz, GPIO_Mode_Out_PP}) {
 *         RegisterFunc<&Led::oninit>();
 *     }
 *     static void oninit (Led *self) { GPIO_ResetBits (self->Periph, self->def.GPIO_Pin); }
 * };
 * @endcode
 */
namespace GpioManager::Detail {
struct Registry;
}

/**
 * @brief 设备分类，仅作应用侧标记（框架不按它做任何判断）
 */
enum class GpioType : uint8_t {
    Generic = 0,   ///< 未分类
    Wwdg = 2,      ///< 窗口看门狗
    LED = 3,       ///< 指示灯
    TouchKey = 4,  ///< 触摸按键
    Wheel = 5,     ///< 编码器/轮子
    ESP8266,       ///< Wi-Fi 模组
};

/**
 * @brief 设备的公共描述：引脚、初始化模板、回调、运行状态
 */
class Gpio {
  public:
    /**
     * @brief 初始化回调，由 `RegisterFunc` 写入，`init()` 时调用
     * @note 签名固定 `void (*)(Gpio*)`，内部会转成派生类的真实类型
     */
    void (*initCallback) (Gpio *) = nullptr;

    /// 是否已经完成初始化（`GpioManager::Init` 会跳过已初始化的对象）
    bool initialized = false;

  private:
    friend struct GpioManager::Detail::Registry;
    bool autoInit_ = true;      ///< 是否参加 `GpioManager::Init()` 批量初始化
    bool pinsClaimed_ = false;  ///< 引脚是否已登记到 `PinClaim`，避免重复登记报警

  public:
    /// 设备名，出现在启动日志和引脚冲突提示里（最长 8 字符内最省事）
    const char *Name = "";
    /// 应用侧分类标记
    GpioType type = GpioType::Generic;
    /// 端口基地址，如 `GPIOA`
    GPIO_TypeDef *Periph = nullptr;
    /// 引脚配置模板，交给 `GPIO_Init`
    GPIO_InitTypeDef def = {0};

    Gpio() = default;

    /**
     * @brief 禁止拷贝：同名设备对象若被复制，会出现两个对象抢同一组引脚、
     *        且第二次 `oninit` 重复执行的隐患
     */
    Gpio (const Gpio &) = delete;
    Gpio &operator= (const Gpio &) = delete;

    /**
     * @brief 用“端口 + 配置模板”构造，`name` 可事后由 `GpioManager` 补上
     * @param m_Periph 端口基地址
     * @param m_def    引脚配置（引脚号、速度、模式）
     */
    Gpio (GPIO_TypeDef *m_Periph, GPIO_InitTypeDef m_def)
        : Periph (m_Periph), def (m_def) {}

    /**
     * @brief 触发初始化回调（寄存器级操作写在这里）
     *
     * @return 无返回值；没注册回调时什么也不做
     * @note 只挂 GPIO 默认电平、配复用之类；用到 RTOS 延时的动作应放到任务里。
     */
    void init() {
        if (initCallback != nullptr) initCallback (this);
    }

    /**
     * @brief 注册初始化回调：写 `RegisterFunc<&Xxx::oninit>();`
     *
     * @tparam Func 静态成员函数指针，签名必须是 `void Func (T *self)`，
     *              `T` 是派生类类型（由签名自动推导）
     *
     * @return 无返回值
     * @note 会比“把 `void(*)(T*)` 强转成 `void(*)(void*)`”安全得多：
     *       这里用模板生成一个签名正确的 thunk，参数类型不会被抹掉。
     * @code
     * Led() { RegisterFunc<&Led::oninit>(); }
     * @endcode
     */
    template <auto Func>
    void RegisterFunc();

  private:
    const void *registeredType_ = nullptr;
};

namespace GpioDetail {

/**
 * @brief 把 `void Func (T *)` 包成 `void (Gpio *)`，做一次向下转换成 `T*`
 *
 * @tparam Func 目标函数
 * @tparam T    派生类类型
 */
template <auto Func, typename T>
struct Thunk {
    static void Call (Gpio *self) {
        Func (static_cast<T *> (self));
    }
};

}  // namespace GpioDetail

template <auto Func>
void Gpio::RegisterFunc() {
    using T = Utils::ParameterOf<Func>;
    initCallback = &GpioDetail::Thunk<Func, T>::Call;
}
