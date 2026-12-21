#pragma once

/**
 * @file FnTraits.hpp
 * @brief 从 "void (*)(T*)" 形式的入口函数取出参数类型 T
 *
 * `Task::Storage::Start` 和 `Gpio::RegisterFunc` 都需要这条推导，
 * 统一放在这里，避免各自维护一份同样的 traits。只支持单指针参数的自由函数。
 *
 * @code
 * void Run (MyContext *ctx);                 // 入口签名
 * using Ctx = Utils::ParameterOf<&Run>;      // Ctx == MyContext
 * @endcode
 */
namespace Utils {

/**
 * @brief 主模板（故意只声明不定义：非单指针签名的函数会在此处编译报错）
 * @tparam Function 函数类型，例如 `void (*)(MyContext*)`
 */
template <typename Function>
struct Parameter;

/**
 * @brief 单指针参数的特化：把 `void (*)(T*)` 拆出 `T`
 * @tparam T 参数指向的类型
 */
template <typename T>
struct Parameter<void (*) (T *)> {
    using Type = T;
};

/**
 * @brief 便捷别名：直接从函数指针常量取出参数类型
 * @tparam Function 函数指针常量，例如 `&Run`
 * @code
 * using Ctx = Utils::ParameterOf<&Telemetry::Run>;    // Telemetry::Context
 * @endcode
 */
template <auto Function>
using ParameterOf = typename Parameter<decltype (Function)>::Type;

}  // namespace Utils
