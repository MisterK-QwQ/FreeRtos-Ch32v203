# FreeRtos-Ch32v203

![MCU](https://img.shields.io/badge/MCU-CH32V203K8T6-1f6feb)
![RTOS](https://img.shields.io/badge/RTOS-FreeRTOS-3fb950)
![C%2B%2B](https://img.shields.io/badge/Language-C%2B%2B17-00599c)
![PlatformIO](https://img.shields.io/badge/Build-PlatformIO-orange)

基于 **CH32V203**、**FreeRTOS** 与 **ISO C++17** 的嵌入式项目框架，使用 PlatformIO 构建。目标是提供一个结构清晰、全部静态分配、能快速上手写业务模块的工程起点。

- 任务栈与 TCB 全部静态分配（位于 `.bss`），关闭 FreeRTOS 动态内存
- C++17 关闭异常、RTTI 与线程安全静态初始化：`-fabi-version=0 -fno-exceptions -fno-rtti -fno-threadsafe-statics`
- 模块自动注册：新建一个类 + 一行 `MODULE_REGISTER(类名, 顺序)` 即可自动完成初始化和建任务，无需修改 `Board.cpp`
- 设备类型即 C++ 类型：`GpioManager::Get<T>()` 按类型查询，不需要维护类型枚举
- 板级装配集中在 [User/Io/Board.cpp](User/Io/Board.cpp)：只保留核心初始化，模块按 `order` 自动执行
- GPIO 设备注册表 + 引脚/外设占用登记，重复占用在启动时直接报故障码
- 统一故障通道：只输出「故障码 + 行号」，HardFault、NMI、栈溢出、断言全部接入
- 轻量工具库：串口输出、JSON 解析/写出、串口分行、字节/文本处理、滤波、数学、绘图与脏区刷新
- 默认固件：IWDG 看门狗 + ESP8266EX 状态帧解析

> 框架用法、如何添加模块与驱动见 [User/FRAMEWORK.md](User/FRAMEWORK.md)。

## 硬件与工具链

| 项目 | 说明 |
| --- | --- |
| MCU | CH32V203K8T6，32 引脚，64 KiB Flash，20 KiB RAM |
| 内核 | 青稞 V4B，RV32IMACXW（`-march=rv32imacxw -mabi=ilp32`） |
| 主频 | 96 MHz，外部晶振 HSE + PLL |
| RTOS | FreeRTOS（V202112.00），tick 1 kHz，仅静态分配 |
| 编译器 | WCH GCC 8（`riscv-none-embed-gcc` 8.2.0） |
| 构建系统 | PlatformIO，平台锁定在 `Community-PIO-CH32V/platform-ch32v` 的固定提交 |
| 烧录/调试 | WCH-Link(E)，需处于 RISC-V 模式 |

参考占用（release 构建，默认配置，代码增减后会变化）：

| 区域 | 已用 | 总量 | 占比 |
| --- | --- | --- | --- |
| RAM | 7192 B | 20480 B | 35.1% |
| Flash | 14756 B | 65536 B | 22.5% |

## 默认引脚占用

| 引脚 | 外设/功能 | 配置 | 说明 |
| --- | --- | --- | --- |
| PA9 | USART1_TX | 复用推挽 50 MHz | 诊断串口 `Serial`，115200 8N1，输出启动日志与故障码 |
| PA2 | USART2_TX | 复用推挽 50 MHz | 接 ESP8266EX，115200 8N1（当前固件只保留发送接口 `Esp8266::TryWrite`） |
| PA3 | USART2_RX | 上拉输入 | 接 ESP8266EX 的 UART1 TX（GPIO2），中断接收 |

IWDG 使用内部 LSI，不占用引脚。其余引脚未配置，留给应用模块。

ESP8266EX 接线要点：两边共地，3.3 V 逻辑电平，115200 8N1。ESP 的 **GPIO2（UART1 TX）→ CH32 PA3**；CH32 **PA2 → ESP 的 GPIO3（UART0 RX）**。旧版 ESP 固件从 GPIO1（UART0 TX）发出的 `[STA] stations: <N>` 文本同样兼容。

## 快速开始

需要 [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)（命令行 `pio`）或 VS Code + PlatformIO IDE 插件。首次构建会拉取锁定提交的平台、WCH GCC 8 工具链与烧录/调试工具包。

```bash
# 编译
pio run

# 烧录（WCH-Link(E) 需处于 RISC-V 模式）
pio run -t upload

# 查看 USART1（PA9，115200 8N1）输出
pio device monitor
```

- 构建产物位于 `.pio/build/ch32v203/`（`firmware.elf` / `.bin` / `.hex`）。
- 烧录前核对芯片完整丝印；更换型号时需同步调整 `platformio.ini` 的 board、启动文件与 [Ld/Link.ld](Ld/Link.ld) 的内存配置。
- `platformio.ini` 通过 `extra_configs = platformio.local.ini` 引用本机覆盖配置，该文件已被忽略，不存在时 PlatformIO 会自动跳过。离线环境或想复用本机已安装的 MounRiver GCC 8 / 调试工具包时，再自行创建：

```ini
[env:ch32v203]
platform_packages =
    toolchain-riscv @ symlink://C:/Users/<你>/.platformio/ch32v203-local-packages/toolchain-riscv
    tool-openocd-riscv-wch @ file://C:/Users/<你>/.platformio/ch32v203-local-packages/tool-openocd-riscv-wch.zip
    tool-wlink @ file://C:/Users/<你>/.platformio/ch32v203-local-packages/tool-wlink.zip
    tool-minichlink @ file://C:/Users/<你>/.platformio/ch32v203-local-packages/tool-minichlink.zip
```

## 默认固件做什么

启动链：复位入口（[Startup/startup_ch32v20x_D6.S](Startup/startup_ch32v20x_D6.S)）准备 `.data`/`.bss` → `SystemInit()` 配 96 MHz 时钟 → `RuntimeInit()` 执行 C++ 初始化表（同时登记所有 `MODULE_REGISTER` 模块）→ `main()` → `Board::Init()` → `Board::StartTasks()` → 启动 FreeRTOS。

`Board::Init()` 只做核心初始化：NVIC 分组、时钟更新、`Delay_Init()`、USART1 初始化并登记 PA9，然后调用 `Module::InitAll()` 按 `order` 初始化各模块（默认：`Watchdog` order 10、`Esp8266` order 20），最后打印引脚占用表和模块清单。`Board::StartTasks()` 调用 `Module::StartAll()`，为带 `Run()` 的模块创建静态任务。

默认固件注册了 3 个模块：

| 模块类 | order | `Init()` | 任务名 | 优先级 | 栈 | 职责 |
| --- | --- | --- | --- | --- | --- | --- |
| `Watchdog` | 10 | 有 | `IWDG` | 7 | 192 字（768 B） | 配置 IWDG（预分频 64、重装值 1249，按 40 kHz LSI 约 2 s），收到通知才喂狗 |
| `Esp8266` | 20 | 有 | — | — | — | 初始化 USART2 与中断接收，128 字节静态 StreamBuffer |
| `Telemetry` | 30 | 无 | `Status` | 6 | 512 字（2048 B） | 每 5 ms 轮询 ESP 串口并按行解析；每 500 ms 调用 `Watchdog::Kick()` 并汇总拒绝帧数 |

USART1 输出示例（`Cfg::VerboseBoot = true` 时）：

```text
boot
[pin] 2 pin, 2 peripheral
  port=40010800 mask=0200 Serial.tx
  port=40010800 mask=000C ESP8266EX UART
  periph=40013800 Serial
  periph=40004400 ESP8266EX UART
[module] 3 module(s), capacity 16
  #0 Watchdog order=10 init=1 task=IWDG
  #1 Esp8266 order=20 init=1 task=-
  #2 Telemetry order=30 init=0 task=Status
```

`Status` 任务对 ESP 帧的处理：

- 合法的扁平 JSON 帧：回显 `[esp8266] json=<对象>`；`{"ev":"boot","board":"ESP8266"}` 额外打印 `[esp8266] boot`；`{"ev":"sta","num":N}` 打印 `[esp8266] stations=N` 并回复 `{"ev":"sta","num":N}`。
- 旧版文本行 `[STA] stations: N`：同样打印 `[esp8266] stations=N` 并回复 `{"ev":"sta","num":N}`。
- 无法解析、字段重复或回显缓冲区不足的帧计入拒绝计数，每 500 ms 打印一次 `[esp8266] rejected_json=N`。

常用开关在 [User/Cfg.hpp](User/Cfg.hpp)：`VerboseBoot`（启动日志与占用表）、`EnableWatchdog`（IWDG）、`Esp8266Baud`。

## 故障码

故障统一输出到 USART1：`[fault <码> at <行号>]`，默认停机等待调试器接管；在 `build_flags` 中加 `-DFAULT_POLICY_RESET=1` 可改为 `NVIC_SystemReset()`。

| 码 | 枚举 | 含义 |
| --- | --- | --- |
| 0 | `None` | 无故障（`LastCode()` 初值） |
| 1 | `Assert` | 断言失败（FreeRTOS `configASSERT` / `ASSERT`） |
| 2 | `StackOverflow` | 任务栈溢出（先打印 `[stack] overflow task=<名字> free=<剩余字数>`） |
| 3 | `MallocFailed` | 内存分配失败钩子（静态分配下不会触发） |
| 4 | `TaskCreate` | `xTaskCreateStatic()` 返回空 |
| 5 | `PinConflict` | 引脚被重复占用 |
| 6 | `PeriphConflict` | 外设被重复占用 |
| 7 | `RegistryFull` | GPIO 注册表已满（`Cfg::MaxGpioPins`） |
| 8 | `BadArg` | 非法参数（空指针、优先级越界、重复启动任务等） |
| 9 | `SchedulerFailed` | `vTaskStartScheduler()` 意外返回 |
| 10 | `ClaimTableFull` | 引脚登记表已满（`Cfg::MaxPinClaims`） |
| 11 | `PeriphTableFull` | 外设登记表已满（`Cfg::MaxPeripheralClaims`） |
| 12 | `HardFault` | HardFault 异常 |
| 13 | `Nmi` | 不可屏蔽中断 |
| 14 | `TaskReturned` | 任务入口函数直接 return（应死循环或 `vTaskDelete`） |
| 16 | `WatchdogInit` | IWDG 或 LSI 初始化失败 |
| 17 | `WatchdogReset` | 上次复位来自 IWDG（只记录，不停机） |
| 18 | `ModuleTableFull` | 模块注册表已满（`Cfg::MaxModules`，在 `Module::InitAll()` 中报告） |

## 目录结构

```text
.
├── main.cpp                  # 入口：Board::Init → Board::StartTasks → vTaskStartScheduler
├── platformio.ini            # PlatformIO 主配置（平台固定提交、板卡、源码过滤、宏）
├── platformio.local.ini      # 本机包覆盖（已忽略，可选）
├── tools/cpp_flags.py        # 追加 C++17 / -fno-exceptions / -fno-rtti 等编译选项
├── Core/                     # WCH 内核支持（core_riscv.c/h）
├── Debug/                    # WCH 调试延时与 printf 支持（debug.c/h）
├── Peripheral/               # WCH CH32V20x 外设库（inc/src）
├── Startup/                  # 启动文件（默认使用 startup_ch32v20x_D6.S）
├── Ld/Link.ld                # 链接脚本：64 KiB Flash + 20 KiB RAM，主栈 2 KiB
├── FreeRTOS/                 # FreeRTOS 内核源码与 GCC RISC-V 端口
└── User/
    ├── Cfg.hpp               # 工程配置项
    ├── FreeRTOSConfig.h      # FreeRTOS 配置（静态分配、1 kHz tick、断言接入故障通道）
    ├── RuntimeInit.cpp       # 手动执行 C++ 初始化表
    ├── system_ch32v20x.c/h   # 系统时钟初始化
    ├── ch32v20x_it.c/h       # NMI / HardFault 进入故障通道
    ├── FRAMEWORK.md          # 框架使用说明
    ├── App/                  # 应用模块（默认 Telemetry，以 MODULE_REGISTER 注册）
    ├── Io/
    │   ├── Board.cpp/hpp     # 板级装配：核心初始化 + Module::InitAll / StartAll
    │   ├── Gpio.hpp          # 设备基类
    │   ├── GpioManager.cpp/hpp # GPIO 设备注册表与批量初始化
    │   ├── PinClaim.cpp/hpp  # 引脚/外设占用登记
    │   └── Expands/          # 设备驱动模块（Esp8266、Watchdog）
    └── Utils/                # 通用工具（Module、Task、TimerUtil、Serial、Fault、JsonTool、
                              #   LineTool、ByteTool、TextTool、utils、Math、Vector、
                              #   DisplayGfx、Font6x8）
```

## 配置项速查

[User/Cfg.hpp](User/Cfg.hpp)：

| 配置 | 默认值 | 说明 |
| --- | --- | --- |
| `VerboseBoot` | `true` | 启动日志、引脚占用表与 IO 注册表打印 |
| `EnableWatchdog` | `true` | 是否启用 IWDG 看门狗任务 |
| `Esp8266Baud` | `115200` | USART2 波特率 |
| `MaxModules` | `16` | `Module` 注册表容量（`MODULE_REGISTER` 数量上限） |
| `MaxGpioPins` | `12` | `GpioManager` 注册表容量 |
| `MaxPinClaims` | `12` | 引脚占用登记表容量 |
| `MaxPeripheralClaims` | `4` | 外设占用登记表容量 |

[User/FreeRTOSConfig.h](User/FreeRTOSConfig.h)：tick 1000 Hz、8 级优先级（0..7）、最小栈 128 字、任务名上限 8 字节（含结尾 NUL）、仅静态分配、开启互斥量与递归互斥量、软件定时器默认关闭、栈溢出检查级别 2。

## 开发约定

- 源码、头文件与注释使用 **GB18030** 编码（GBK 的超集），[.vscode/settings.json](.vscode/settings.json) 已指定 `files.encoding = gb18030`。用其他编辑器修改时请保持编码，避免中文注释损坏；Markdown 文档使用 UTF-8。
- 不使用异常、RTTI 与线程安全静态局部变量；需要全局对象时放在匿名命名空间或 `static` 存储区。
- 任务栈以**字**（4 字节）为单位；较大的缓冲区与对象放 `.bss`，不要放在任务栈上。
- 修改 `platformio.ini` 的 `build_src_filter` 时，注意新增目录是否需要加入编译列表。

## 第三方组件

- **FreeRTOS** 内核（`FreeRTOS/`，端口为 `portable/GCC/RISC-V`，芯片扩展 `RV32I_PFIC_no_extensions`）
- **WCH CH32V20x 外设库、内核支持与启动文件**（`Core/`、`Debug/`、`Peripheral/`、`Startup/`）
- **[Community-PIO-CH32V/platform-ch32v](https://github.com/Community-PIO-CH32V/platform-ch32v)**（PlatformIO 构建平台）

以上组件遵循各自原有的许可协议。