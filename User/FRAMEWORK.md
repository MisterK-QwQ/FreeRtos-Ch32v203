# 框架使用说明

本文介绍工程的启动链、板级装配方式，以及如何添加业务模块、GPIO 设备驱动和任务。返回项目总览见 [README](../README.md)。

## 目录

- [1 从哪里开始](#1-从哪里开始)
- [2 工程约定](#2-工程约定)
- [3 板级装配 Board.cpp](#3-板级装配-boardcpp)
- [4 添加一个普通 C++ 模块](#4-添加一个普通-c-模块)
- [5 接入使用 GPIO 的设备](#5-接入使用-gpio-的设备)
- [6 任务延时与看门狗](#6-任务延时与看门狗)
- [7 ESP8266EX 与 JSON 遥测](#7-esp8266ex-与-json-遥测)
- [8 通用工具一览](#8-通用工具一览)
- [9 绘图与脏区刷新](#9-绘图与脏区刷新)
- [10 故障通道与码表](#10-故障通道与码表)
- [11 配置项](#11-配置项)
- [12 常见问题](#12-常见问题)

## 1 从哪里开始

1. 在包含 [platformio.ini](../platformio.ini) 的项目目录运行 `pio run`，或在 VS Code 中使用 PlatformIO 的 **Build**。构建输出位于 `.pio/build/ch32v203/`。
2. 启动链：D6 复位入口准备 `.data`、`.bss`，调用 `SystemInit()` 配置 96 MHz 时钟，再调用 `RuntimeInit()` 执行 C++ 初始化表（`__preinit_array` / `__init_array`），最后进入 `main()`。[复位入口](../Startup/startup_ch32v20x_D6.S) · [C++ 初始化](RuntimeInit.cpp)
   > 启动文件不链接 CRT，全局对象的构造函数正是在 `RuntimeInit()` 里执行的，此时调度器尚未启动，不能使用 RTOS 延时。
3. `main()` 调用 `Board::Init()` 和 `Board::StartTasks()`，然后启动 FreeRTOS；调度器若意外返回，报告故障码 `9`。[启动入口](../main.cpp) · [板级装配](Io/Board.cpp)
4. 默认固件运行 USART2 状态接收任务（`Status`）和 IWDG 看门狗任务（`IWDG`）。USART1 的 PA9 输出启动日志与故障信息，波特率 115200。需要在启动时打印引脚和外设占用，将 `Cfg::VerboseBoot` 改为 `true`。[Cfg.hpp](Cfg.hpp)
5. 接线、烧录与默认引脚占用见 [README](../README.md#默认引脚占用)。

## 2 工程约定

| 约定 | 说明 |
| --- | --- |
| 仅静态分配 | `configSUPPORT_DYNAMIC_ALLOCATION = 0`，`portable/MemMang` 不参与编译。任务用 `Task::Storage<N>`，队列用 `xQueueCreateStatic()`，流缓冲/信号量用对应的 Static 接口 |
| 无异常 / 无 RTTI | 由 [tools/cpp_flags.py](../tools/cpp_flags.py) 追加 `-std=c++17 -fabi-version=0 -fno-exceptions -fno-rtti -fno-threadsafe-statics` |
| 栈以字为单位 | 当前内核 `StackType_t` 为 4 字节，`Task::Storage<512>` 即 2048 字节；`configMINIMAL_STACK_SIZE` 为 128 字 |
| tick 与优先级 | tick 1000 Hz，优先级范围 0..7；任务名上限 8 字节（含结尾 NUL，实际最长 7 个字符） |
| 软件定时器 | 默认关闭；需要时在 [FreeRTOSConfig.h](FreeRTOSConfig.h) 启用 `configUSE_TIMERS`，使用 `xTimerCreateStatic()`，定时器任务内存由 `Task.cpp` 中的静态区提供 |
| 编码 | 源码与注释为 GB18030（VS Code 已通过 `.vscode/settings.json` 指定），Markdown 文档为 UTF-8 |
| 大对象 | 任务栈按字核算，较大的缓冲区、解析器、显示对象放全局或 `static`（`.bss`），不要放在任务栈上 |

## 3 板级装配 Board.cpp

[Io/Board.cpp](Io/Board.cpp) 是整个工程的装配点，只做三件事：

- 在匿名命名空间声明模块实例、任务存储（`Task::Storage<N>`）和任务上下文；
- 在 `Board::Init()` 中按依赖顺序初始化硬件：NVIC 分组 → `SystemCoreClockUpdate()` → `Delay_Init()` → `Serial::Init()` → 设备初始化 → 启动自检日志；
- 在 `Board::StartTasks()` 中创建随调度器启动的任务，并把需要的句柄放进上下文传给任务。

当前默认的初始化顺序：

1. `Serial::Init(115200)`：USART1 PA9 作为诊断输出，登记 `Serial.tx` 与 `USART1`；
2. `Watchdog::Init()`（`Cfg::EnableWatchdog` 为真时）：开启 LSI，检查上次是否为 IWDG 复位（故障码 `17`）；
3. `Esp8266::Init()`：配置 USART2（PA2 TX / PA3 RX）并使能 RXNE 中断，接收数据进入 128 字节静态 StreamBuffer；
4. `PinClaim::Report()` 与（可选的）`GpioManager::Report()`：仅在 `Cfg::VerboseBoot` 为真时输出。

任务创建顺序：`IWDG`（优先级 7，栈 192 字）→ `Status`（优先级 6，栈 512 字）。`Watchdog::Run` 的句柄存入 `Telemetry::Context::watchdogTask`，供状态任务发通知喂狗。

> 设备对象与任务存储都必须比引用它们的任务活得久，放在匿名命名空间即可。构造函数只保存配置和绑定回调，寄存器操作放在初始化入口；依赖 RTOS 延时的动作放到所属任务入口。

## 4 添加一个普通 C++ 模块

以下计数模块无需 GPIO。将它保存到 `User/App/Counter.hpp`。

```cpp
#pragma once
#include <cstdint>
#include "Utils/Task.hpp"

class Counter {
public:
    void Init() { value_ = 0; }
    void Step() { ++value_; }

    static void Run(Counter *self) {
        TickType_t wake = xTaskGetTickCount();
        for (;;) {
            self->Step();
            vTaskDelayUntil(&wake, pdMS_TO_TICKS(100));
        }
    }

private:
    uint32_t value_ = 0;
};
```

在 `Io/Board.cpp` 包含 `App/Counter.hpp` 和 `Utils/Task.hpp`。在匿名命名空间声明模块和任务存储，在 `Board::Init()` 中调用 `counter.Init()`，再从 `Board::StartTasks()` 创建任务。

```cpp
// Board.cpp 的匿名命名空间
Counter counter;
Task::Storage<128> counterTask;

// Board::StartTasks() 的函数体
counterTask.Start<Counter::Run>("Counter", &counter, 3);
```

`128` 是以字为单位的栈深度，在当前目标上等于 512 字节。`3` 是 FreeRTOS 优先级。每个任务独占一份 `Task::Storage`，其中包含栈和 TCB，由链接器计入 RAM。`Start()` 返回任务句柄，可用 `uxTaskGetStackHighWaterMark()` 在运行中检查余量（单位同样是字）。FreeRTOS 动态分配已关闭，新增队列时使用 `xQueueCreateStatic()` 并提供缓冲区。对于只在收到数据时执行的模块，可以从现有任务直接调用 `Step()`。

## 5 接入使用 GPIO 的设备

1. 在 `User/Io/Expands/` 编写驱动。继承 `Gpio`，并在构造函数保存 GPIO 配置。需要额外初始化时，定义 `static void oninit(MyDevice*)` 并在构造函数中调用 `RegisterFunc<&MyDevice::oninit>()`。
2. 在 `Board.cpp` 保存设备对象，在 `Board::Init()` 调用 `GpioManager::Init(device, "Device")`。框架在设置 GPIO 前登记设备主引脚。额外引脚和独占外设由驱动通过 `PinClaim::Claim()` 和 `ClaimPeripheral()` 登记。共享总线由板级先配置，再传给使用它的设备。
3. 应用通过具体设备调用驱动函数。需要兼容按 ID 或引脚查询的代码时，可以额外调用 `GpioManager::Add()`（或宏 `REG_GPIO(device, "名字")`），再用 `Get<MyDevice>()` 查询。登记和查询都使用设备的具体类型。这套注册表也支持旧的批量初始化入口。

最小示例：

```cpp
#include "Io/Gpio.hpp"

class Led : public Gpio {
public:
    Led() : Gpio(GPIOA, GPIO_InitTypeDef{GPIO_Pin_5, GPIO_Speed_50MHz, GPIO_Mode_Out_PP}) {
        RegisterFunc<&Led::oninit>();
    }
    static void oninit(Led *self) {
        GPIO_WriteBit(self->Periph, self->def.GPIO_Pin, Bit_RESET);
    }
};
```

`GpioManager` 常用接口：

| 接口 | 作用 |
| --- | --- |
| `GpioManager::Add(obj, name, autoInit)` / `REG_GPIO(obj, "名字")` | 登记设备并记录具体类型；同一对象重复登记返回原句柄；`autoInit = false` 时不参加批量初始化 |
| `GpioManager::Init(gpio, name)` | 立即初始化单个设备：登记主引脚 → 开 GPIO 时钟 → `GPIO_Init()` → 调用 `initCallback` |
| `GpioManager::Init()` | 批量初始化所有 `autoInit` 且尚未初始化的设备（先统一登记引脚，再逐个初始化） |
| `GpioManager::Get<T>(id)` / `Get<T>(port, pin)` | 按句柄或按「端口 + 引脚」查询具体类型的设备，类型不符返回 `nullptr` |
| `GpioManager::Count()` / `At(id)` / `Report()` | 遍历注册表、打印自检信息 |
| `PinClaim::Claim(port, pins, owner)` / `PinClaim::ClaimPeripheral(base, owner)` | 登记引脚/外设占用，冲突或表满时触发故障 |

设备对象要比引用它的任务活得久。构造函数保存配置和绑定回调，初始化入口负责寄存器操作。依赖 RTOS 延时的动作可以放在所属任务入口。注册表与登记表容量见 [Cfg.hpp](Cfg.hpp)，超出时分别报告故障码 `7`、`10`、`11`，引脚或外设冲突报告 `5`、`6`。

## 6 任务延时与看门狗

**任务**（[Utils/Task.hpp](Utils/Task.hpp)）：用 `Task::Storage<栈字数>` 声明静态任务存储，再通过 `Start<Entry>(name, context, priority)` 创建任务。入口签名必须是 `void Entry(T*)`，`T` 由函数签名自动推导，`context` 传 `nullptr` 或 `T*`。每份存储只能启动一次，重复启动或优先级越界报告故障码 `8`，创建失败报告 `4`。任务入口通常循环等待或延时，需要结束时调用 `vTaskDelete(nullptr)`，入口直接返回会报告故障码 `14`。栈溢出时先打印 `[stack] overflow task=<名字> free=<剩余字数>`，再报告故障码 `2`，可以据此定位是哪个任务。

**延时与计时**（[Utils/TimerUtil.hpp](Utils/TimerUtil.hpp)）：任务延时用 `vTaskDelay(pdMS_TO_TICKS(ms))`，固定周期用 `vTaskDelayUntil()`。当前计时基准为 FreeRTOS 的 1 kHz tick，`TimerUtil` 只是对 `xTaskGetTickCount()` 的封装，不额外占用定时器。WCH 的 `Delay_Ms()` 和 `Delay_Us()` 与 FreeRTOS 共用 SysTick，只能在调度器启动前（如 `Board::Init()`）使用。

`TimerUtil` 提供四组互不干扰的基准：

| 方法 | 说明 |
| --- | --- |
| `getCurrentMs()`（静态） | 开机以来的毫秒数，约 49.7 天回绕 |
| `hasTimedElapsed(ms, reset)` | 距上次命中/重置是否已过 `ms` 毫秒；`reset = true` 时命中后自动重装，适合定周期 |
| `hasTimePassed(ms)` / `resetTimeWindow()` / `getWindowElapsedTime()` | 手动管理的时间窗口 |
| `isBaseTimeElapsed(ms)` / `getBaseElapsedTime()` / `resetBaseTime()` | 一次性长计时 |
| `resetDiffStart()` / `getDifference()` / `setDifference(ms)` | 任意区间的差值计时 |

**看门狗与状态任务**：

- **IWDG** 默认启用。`Board::Init()` 准备 LSI，调度器启动后 `Watchdog::Run` 任务配置 IWDG（预分频 64、重装值 1249，按 40 kHz LSI 约 2 秒，实际随 LSI 频率变化）。`Status` 任务每 500 ms 完成一轮工作后通过 `xTaskNotifyGive()` 通知看门狗任务，看门狗收到通知才喂狗。IWDG 初始化失败打印故障码 `16`，IWDG 复位后的下次启动打印 `17`。通过 `Cfg::EnableWatchdog` 可关闭。
- **任务间通信**：当前使用任务通知（`xTaskNotifyGive` / `ulTaskNotifyTake`）。需要队列或信号量时用 `xQueueCreateStatic()` / `xSemaphoreCreateBinaryStatic()` 等静态接口，缓冲区与控制块放在 `.bss`。多个任务共用的数据由应用负责同步。

## 7 ESP8266EX 与 JSON 遥测

- **接线**：USART2（PA2 TX，PA3 RX），两边共地，3.3 V 逻辑电平，115200 8N1。当前 ESP 固件从 **UART1 的 GPIO2** 发送状态消息，接 CH32 **PA3（RX）**；CH32 **PA2（TX）** 可接 ESP 的 UART0 RX（GPIO3），发送接口为 `Esp8266::TryWrite()`，默认固件未主动发送数据。
- **接收路径**：[Esp8266.cpp](Io/Expands/Esp8266.cpp) 在 `USART2_IRQHandler` 中把字节写入 128 字节静态 StreamBuffer（帧错误/噪声标志置位时丢弃）；`Status` 任务每 5 ms 调用 `Esp8266::Read()` 取出数据。
- **状态消息**：CH32 按换行接收 ESP 消息，每帧最多 128 字节（含可选的 CR）。USART1（PA9，115200 8N1）上的输出：合法帧原样回显 `[esp8266] json=<对象>`；收到 `{"ev":"boot","board":"ESP8266"}` 时额外打印 `[esp8266] boot`；收到 `{"ev":"sta","num":N}` 时打印 `[esp8266] stations=N`，并回复 `{"ev":"sta","num":N}`；其它未知事件类型只回显不处理。无法解析、字段重复或回显缓冲区不足的帧计入拒绝计数，每 500 毫秒汇总打印一次 `[esp8266] rejected_json=<帧数>`。
- **旧版兼容**：旧版 ESP 固件从 GPIO1（UART0）发送的 `[STA] stations: <数量>` 仍可用于读取连接数。新版状态 JSON 走 GPIO2（UART1）。
- **轻量 JSON**：[JsonTool.hpp](Utils/JsonTool.hpp) 提供两项可独立编译的功能。在 PlatformIO 的 `build_flags` 里设置 `-DJSON_TOOL_ENABLE_PARSE=0` 可关闭解析和 ESP 状态解码，设置 `-DJSON_TOOL_ENABLE_WRITE=1` 可启用构建并序列化对象。默认开启解析、关闭写入；本工程的 `platformio.ini` 已加上 `-DJSON_TOOL_ENABLE_WRITE=1`，Telemetry 通过 `ObjectWriter` 回显 ESP 帧，不再手工拼 JSON。
- **范围**：解析器支持扁平对象、字段换序、空白、字符串、数字、布尔值和 `null`。字符串切片引用输入缓冲区并保留转义。写入器使用调用方提供的缓冲区，支持字符串、32 位整数、布尔值和 `null`，空间不足时保留上一次成功的结果。两项功能均使用固定内存和无递归调用。

## 8 通用工具一览

以下工具均为头文件为主、无堆分配，可直接在业务模块中组合使用。

| 模块 | 头文件 | 编译开关 | 说明 |
| --- | --- | --- | --- |
| 静态任务 | [Task.hpp](Utils/Task.hpp) | — | `Task::Storage<N>` 提供栈与 TCB，`Start<Entry>()` 创建任务 |
| 计时 | [TimerUtil.hpp](Utils/TimerUtil.hpp) | — | 基于 FreeRTOS tick 的毫秒计时与周期判定 |
| 串口输出 | [Serial.hpp](Utils/Serial.hpp) | — | USART1 PA9 只发不收，`Init/Str/Dec/Hex/Put`，约 300 B |
| 故障通道 | [Fault.hpp](Utils/Fault.hpp) | `FAULT_POLICY_RESET` | `Report` 只记录，`Panic` 停机 |
| 字节工具 | [ByteTool.hpp](Utils/ByteTool.hpp) | `BYTE_TOOL_ENABLE` | `EncodeHex`、`DecodeHex`、`ToPrintableText`、大小端整数读写 |
| 文本工具 | [TextTool.hpp](Utils/TextTool.hpp) | `TEXT_TOOL_ENABLE` | 前缀比较、`ReadUint` / `ReadInt` 十进制解析（带范围检查） |
| 串口分行 | [LineTool.hpp](Utils/LineTool.hpp) | `LINE_TOOL_ENABLE` | `LineTool::Reader` 逐字节输入，遇 LF / CRLF 返回一行 |
| JSON | [JsonTool.hpp](Utils/JsonTool.hpp) | `JSON_TOOL_ENABLE_PARSE` / `JSON_TOOL_ENABLE_WRITE` | 扁平对象解析与 `ObjectWriter` 序列化 |
| 滤波与缓动 | [utils.hpp](Utils/utils.hpp) | — | `Utils::MovingAverage<>`、`MedianFilter<>`、`ExponentialFilter<>`，以及 `LerpValue` 等过渡工具 |
| 数学 | [Math.hpp](Utils/Math.hpp) | — | 常量、限幅/映射、插值、`fast_sin/fast_cos`、向量几何、`Mat2/Mat3/Mat4` |
| 向量 | [Vector.hpp](Utils/Vector.hpp) | — | `Vec<N, T>`（2~4 维，`x/y/z/w` 与 `r/g/b/a` 共用存储） |
| 绘图 | [DisplayGfx.hpp](Utils/DisplayGfx.hpp) | — | `Surface` / `DirtySurface` 通用绘图与脏矩形刷新 |
| 点阵字体 | [Font6x8.hpp](Utils/Font6x8.hpp) | — | 6x8 字形数据（`' '`..`'Z'`） |

开关方式：在 `platformio.ini` 的 `build_flags` 中添加 `-D...=0` 或 `-D...=1`。字节、文本和分行工具默认启用，都使用调用方提供的缓冲区或文本视图：HEX 编码输出无空格的大写字符，文本转换将非可打印 ASCII 字节替换为 `.`；`ReadUint` / `ReadInt` 会检查范围，JSON 的整数转换也使用同一实现；`LineTool::Reader` 超长行在换行处复位，关闭后 ESP 状态任务停止分行解析，仍向看门狗发送通知。

> 滤波器和旧的 `adc_filter_*` 函数的行为差异：早先的 `adc_filter_*` 函数同一模板实例共享历史，适用于单路；多路采样时每路保留独立的 `MovingAverage<>`、`MedianFilter<>` 或 `ExponentialFilter<>` 对象，通过 `Update(sample)` 输入数据。

## 9 绘图与脏区刷新

[DisplayGfx.hpp](Utils/DisplayGfx.hpp) 是面板无关的通用绘图基类，采用 CRTP：面板驱动继承 `Display::Surface<面板类>` 或 `Display::DirtySurface<面板类>`，并实现四个钩子：

| 钩子 | 作用 |
| --- | --- |
| `uint16_t Width()` / `uint16_t Height()` | 面板像素尺寸 |
| `void FillRectFast(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t color)` | 真正填充一块矩形（裁剪由基类完成） |
| `void DrawPixel(int16_t x, int16_t y, uint16_t color)` | 画一个点（线、圆等使用） |

`Surface` 提供 `Clear`、`DrawHLine`、`DrawVLine`、`FillRect`、`DrawRect`、`DrawLine`、`DrawCircle`、`FillCircle`、`DrawFrame`、`DrawGradientV/H`；`DirtySurface` 增加 `InvalidateRect`、`InvalidateFull`、`ClearDirty`、`FlushDirty(renderer)`，内部用 `DirtyRects<MaxRects = 8>` 合并脏区，只重画变化的矩形。`Display::Color565` 提供常用 RGB565 颜色常量，`ColorWipe` / `FadeFill` 可用于刷新与过渡效果。`Font6x8` 只提供字模数据，画字符由面板驱动负责。

```cpp
class St7789 : public Display::DirtySurface<St7789> {
public:
    uint16_t Width()  { return 240; }
    uint16_t Height() { return 320; }
    void FillRectFast(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t c) { /* ... */ }
    void DrawPixel(int16_t x, int16_t y, uint16_t c) { /* ... */ }
};

panel.FillRect(10, 10, 100, 40, Display::Color565::Blue);
panel.InvalidateRect(0, 0, 240, 40);
panel.FlushDirty([](St7789 &p, const Display::Rect &r) { p.Push(r); });
```

## 10 故障通道与码表

`Fault` 只传递「故障码 + 行号」，不携带字符串，单个故障点只占几字节。[Fault.hpp](Utils/Fault.hpp)

- `Fault::Report(code, line)`：打印 `[fault <码> at <行号>]` 后继续运行，用于只记录不停机的场景（如 IWDG 复位）。
- `Fault::Panic(code, line)`：关中断 → 打印 → 记录 → 停机。重入时直接死循环不再打印。默认原地停机方便调试器接管；在 `build_flags` 中加入 `-DFAULT_POLICY_RESET=1` 改为 `NVIC_SystemReset()`，适合现场无人值守。
- `Fault::LastCode()`：返回最近一次 `Panic` 的故障码，不打印时也能通过调试器读取。
- `configASSERT`（[FreeRTOSConfig.h](FreeRTOSConfig.h)）通过 C 入口 `Fault_Panic()` 汇入同一通道，故障码为 `1`。`ch32v20x_it.c` 中的 NMI / HardFault 也已接入，硬编码了 `12` 和 `13`。

| 码 | 枚举 | 含义 |
| --- | --- | --- |
| 0 | `None` | 无故障 |
| 1 | `Assert` | 断言失败（`configASSERT` / `ASSERT`） |
| 2 | `StackOverflow` | 任务栈溢出（`vApplicationStackOverflowHook`） |
| 3 | `MallocFailed` | `vApplicationMallocFailedHook`（静态分配下不触发） |
| 4 | `TaskCreate` | `xTaskCreateStatic()` 返回空 |
| 5 | `PinConflict` | 引脚被重复占用 |
| 6 | `PeriphConflict` | 外设被重复占用 |
| 7 | `RegistryFull` | `Gpio` 注册表满（`Cfg::MaxGpioPins`） |
| 8 | `BadArg` | 非法参数（空指针、优先级越界、重复启动任务等） |
| 9 | `SchedulerFailed` | `vTaskStartScheduler()` 意外返回 |
| 10 | `ClaimTableFull` | 引脚登记表满（`Cfg::MaxPinClaims`） |
| 11 | `PeriphTableFull` | 外设登记表满（`Cfg::MaxPeripheralClaims`） |
| 12 | `HardFault` | `HardFault_Handler`：访存/指令异常 |
| 13 | `Nmi` | `NMI_Handler`：不可屏蔽中断 |
| 14 | `TaskReturned` | 任务入口直接 return |
| 16 | `WatchdogInit` | IWDG 或 LSI 初始化失败 |
| 17 | `WatchdogReset` | 上次复位来自 IWDG（正常记录，不停机） |

新增故障只追加枚举，不要再塞字符串。

## 11 配置项

[Cfg.hpp](Cfg.hpp)：

| 配置 | 默认值 | 说明 |
| --- | --- | --- |
| `VerboseBoot` | `true` | 启动日志、`PinClaim::Report()` 与 `GpioManager` 注册表打印 |
| `EnableWatchdog` | `true` | 是否创建 IWDG 看门狗任务 |
| `Esp8266Baud` | `115200` | USART2 波特率 |
| `MaxGpioPins` | `12` | `GpioManager` 注册表容量（每项 4 字节） |
| `MaxPinClaims` | `12` | 引脚占用登记表容量 |
| `MaxPeripheralClaims` | `4` | 外设占用登记表容量 |

[platformio.ini](../platformio.ini) 中值得关注的项：平台固定提交、`board_build.f_cpu = 96000000L`、`board_build.clock_source = hse+pll`、`build_src_filter`（决定哪些源码参与编译，`FreeRTOS/portable/MemMang` 与 `User/Utils/cJSON-1.7.19` 被排除）、`build_flags` 中的 `-DJSON_TOOL_ENABLE_WRITE=1`。

## 12 常见问题

**为什么不用 `printf` / `std::cout`？**
newlib 的 `printf` 链路在这颗片子上约 6.5 KB（`_vfprintf_r`、`__udivdi3`、stdio 缓冲等），`Serial` 只做字符串和整数输出，约 300 B。确实需要格式化打印时，可以把 `Serial::Init` 换成 `Debug` 里的 `USART_Printf_Init` 并直接使用 `printf`，代价是固件体积增加。`Serial` 是阻塞式且非线程安全的，不要在中断里调用，多任务同时打印会串字符。

**任务里调用 `Delay_Ms()` 后卡死或调度异常？**
WCH 的 `Delay_Ms()` / `Delay_Us()` 会改写 SysTick，与 FreeRTOS 时基冲突。只能在调度器启动之前（如 `Board::Init()` 中）使用；任务内改用 `vTaskDelay()` / `vTaskDelayUntil()`。

**任务栈多大才够？**
栈以字为单位，默认帧里的局部变量、大型临时对象都算在内。参考默认值：`Status` 512 字（其中行缓冲与 JSON 回显缓冲已移到 `.bss`）、`IWDG` 192 字。运行中用 `uxTaskGetStackHighWaterMark()` 查看余量；出现故障码 `2` 时串口会先打印 `[stack] overflow task=<名字> free=<剩余字数>`。

**中文注释乱码？**
源码统一为 GB18030，不要用默认 UTF-8 的编辑器另存。VS Code 打开本项目会自动应用 `.vscode/settings.json` 的 `files.encoding = gb18030`。

**编译报缺少 `platformio.local.ini`？**
不会报错，PlatformIO 会自动跳过不存在的覆盖配置，使用 `platformio.ini` 中固定的在线平台与工具链。只有在离线或需要复用本机已有工具包时才创建它。

**换了芯片型号或板子？**
同步修改 `platformio.ini` 的 `board`、时钟相关项、启动文件（`Startup/` 中的 D6 / D8 / D8W）以及 [Ld/Link.ld](../Ld/Link.ld) 的 FLASH / RAM 大小。默认链接脚本按 64 KiB Flash + 20 KiB RAM 配置，主栈 2 KiB（`__stack_size`）。

**启动就报引脚/外设冲突（故障码 5、6）？**
两个模块登记了同一引脚或外设。打开 `Cfg::VerboseBoot` 查看 `PinClaim::Report()` 的占用表，确认驱动只登记自己实际使用的引脚与独占总线。

**ESP8266EX 没有输出？**
依次检查：ESP GPIO2（UART1 TX）是否接到 PA3、是否共地、波特率是否为 `Cfg::Esp8266Baud`、`build_flags` 是否关闭了 `LINE_TOOL_ENABLE` / `JSON_TOOL_ENABLE_PARSE`、`Status` 任务是否正常运行（它同时负责喂狗，若异常会触发看门狗复位）。

**看门狗不断复位（故障码 17）？**
`Status` 任务必须至少每 2 秒喂一次狗，默认 500 ms 一次。某个高优先级任务长时间阻塞或死循环会导致喂狗中断，先排查阻塞点或临时将 `Cfg::EnableWatchdog` 设为 `false` 定位问题。