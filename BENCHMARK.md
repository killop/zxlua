# ZXLua 性能基准报告（IL2CPP Release 四端 40 项实测）

本报告记录在真实 **Unity `2022.3.62f2` IL2CPP Win64 Release** 环境下，同一套 **40 项端到端基准套件**（统一 **Lua 5.3** 语义与 C API）的四端实机横评结果：

1. **xLua (GenWrap)**：Tencent [xLua](https://github.com/Tencent/xLua)，全量开启 `[LuaCallCSharp]` / `[CSharpCallLua]` / `[GCOptimize]`（含 `Vector3`、`Transform`、`List<int>`、`List<Vector3>`、`Dictionary<string,int>`、`Bench.Vec3` 与 `[CSharpCallLua]` 接口代理）。
2. **原版 ZLua v1.2.0**：未修改的上游 [focus-creative-games/zlua](https://github.com/focus-creative-games/zlua) (`lua-5.3.5`)，全项采用原版最快原生写法（`CSharp['Assembly-CSharp']['Bench.BenchTarget']`、`arr:get/set`、`list:get_Item`、`Vector3.op_Addition`、`add_OnHit/remove_OnHit` 预缓存委托）。
3. **ZXLua 纯 AOT（`ZLuaVM`, `JIT=0`）**：本仓库纯 AOT 增强解释器模式（iOS / WebGL / 主机合规配置，编译期硬门控 `ZLUA_VM_NATIVE_JIT = 0`）。
4. **ZXLua Native JIT（`ZLuaVM`, `JIT=1`）**：本仓库默认嵌入式 W^X Native JIT 模式（PC / macOS / Android 配置）。

---

## 一、核心结论：分维度几何平均加速比（ZXLua 全量 40/40 项均为 `0.0 B` GC）

> 加速比均以中位耗时 `ns/op` 计算，数值越大代表越快。

| 评测维度 | 用例范围 | 原版 ZLua vs xLua | ZXLua AOT vs xLua | ZXLua JIT vs xLua | ZXLua AOT vs 原版 ZLua | ZXLua JIT vs 原版 ZLua |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **1. 基础成员与命名空间**（字段 / 属性 / 字符串 / 静态 / `CS.*`） | 01–07 (7项) | 2.19× | **8.34×** | **170.97×** | **3.80×** | **77.97×** |
| **2a. 标准 `UnityEngine.Vector3` & `Transform.position`** | 08–12 (5项) | 2.13× | **10.03×** | **90.02×** | **4.71×** | **42.26×** |
| **2b. 普通自定义 `struct`（`Bench.Vec3`，非内联白名单）** | 13–16 (4项) | 2.07× | **2.87×** | **2.74×** | **1.39×** | **1.32×** |
| **3. 方法调用、容器与事件**（方法 / 重载 / `out` / 数组 / `List` / `Dict` / 事件） | 17–27 (11项) | 2.09× | **4.65×** | **15.95×** | **2.22×** | **7.62×** |
| **4a. C# → Lua 委托调用**（`int` / `Vector3` / `Bench.Vec3` / `string`） | 28–31 (4项) | 1.26× | **2.14×** | **3.85×** | **1.70×** | **3.06×** |
| **4b. C# → Lua xLua 兼容 API**（`LuaTable` / `LuaFunction` / 接口代理） | 32–35 (4项) | N/A *(不支持)* | **8.21×** | **9.56×** | N/A | N/A |
| **5. 纯 Lua 计算 & 真实游戏综合负载**（算术 / 递归 / 1000 实体更新 / 战斗管线） | 36–40 (5项) | 1.47× | **3.04×** | **10.96×** | **2.07×** | **7.46×** |
| **全部 Lua → C# 跨语言交互汇总** | **01–27 (27项)** | **2.12×** | **5.81×** | **31.31×** | **2.74×** | **14.75×** |
| **四端共有 36 项综合几何平均** | **36 项** | **1.90×** | **4.75×** | **21.44×** | **2.50×** | **11.27×** |
| **全量 40 项综合几何平均（xLua vs ZXLua）** | **40 项** | — | **5.02×** | **19.78×** | — | — |

---

## 二、冷启动、GC 与产物体积对比

| 工程指标 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :--- | :---: | :---: | :---: | :---: |
| **冷启动耗时**（VM 初始化 + 首脚本加载） | 14.48 ms | **1.33 ms** *(10.9×)* | **2.02 ms** *(7.2×)* | **1.83 ms** *(7.9×)* |
| **高频 `string` / `Dict` 托管 GC** | 12.3 B / 6.6 B | 6.6 B / 3.3 B | **0.0 B / 0.0 B** | **0.0 B / 0.0 B** |
| **0.0 B GC 用例占比** | 37 / 40 | 34 / 36 | **40 / 40（全项 0 GC）** | **40 / 40（全项 0 GC）** |
| **IL2CPP `GameAssembly.dll` + 额外插件** | 8.95 + 0.51 = **9.46 MB** | **8.40 MB** *(0 额外 DLL)* | **9.53 MB** *(0 额外 DLL)* | **9.61 MB** *(0 额外 DLL)* |
| **xLua 业务代码兼容度** | 100% | 不支持 `CS.*` / `arr[0]` / `list[0]` / `+` / `LuaTable` / 接口代理 | **完整兼容（含 AOT 接口代理）** | **完整兼容（含 AOT 接口代理）** |

> **实测发现的原版 ZLua v1.2.0 生产陷阱**：原版 `DelegateMarshal::Pop` 每次传 Lua closure 都会新建 `Action<int>` 对象（无身份缓存），直接 `add_OnHit(cb)` / `remove_OnHit(cb)` 会退订失败并在高频循环中引发 O(N²) 监听器泄漏卡死；下表第 26–27 项中已为原版 ZLua 改为预缓存 C# `Action<int>` 测其最快合法路径，而 `ZXLua` 已通过委托身份缓存彻底修复，支持直接传 Lua 函数零泄漏退订。

---

## 三、40 项实机逐项明细对比（单位：`ns/op`，#38/#39 为每次/每帧总耗时）

> 括号内为托管 GC 分配 `B/op`（未标注均为 `0.0 B`；ZXLua 全部 40/40 项均为 `0.0 B`）；倍率格式为 `vs xLua / vs 原版 ZLua`。

### Category 1：Lua → C# 基础成员与命名空间（01–07）

| # | 基准场景 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 01 | Instance Field Get (`int`) | 65.8 ns | 22.4 ns | 6.2 ns *(10.6× / 3.6×)* | **0.2 ns** *(329.0× / 112.0×)* |
| 02 | Instance Field Set (`int`) | 52.0 ns | 24.6 ns | 5.3 ns *(9.8× / 4.6×)* | **0.2 ns** *(260.0× / 123.0×)* |
| 03 | Instance Property Get (`int`) | 65.6 ns | 23.2 ns | 6.8 ns *(9.6× / 3.4×)* | **0.2 ns** *(328.0× / 116.0×)* |
| 04 | Instance Property Set (`int`) | 50.0 ns | 24.9 ns | 5.1 ns *(9.8× / 4.9×)* | **0.2 ns** *(250.0× / 124.5×)* |
| 05 | Instance String Field Get | 119.5 ns | 44.0 ns | **9.4 ns** *(12.7× / 4.7×)* | 10.0 ns *(12.0× / 4.4×)* |
| 06 | Static Field Get (`int`) | 42.1 ns | 24.4 ns | 6.3 ns *(6.7× / 3.9×)* | **0.2 ns** *(210.5× / 122.0×)* |
| 07 | Namespace Path Static Get (`CS.*` / `CSharp[...]`) | 48.4 ns | 32.8 ns | 14.4 ns *(3.4× / 2.3×)* | **0.2 ns** *(242.0× / 164.0×)* |

### Category 2：标准 `UnityEngine.Vector3`、`Transform.position` 与自定义 `struct`（08–16）

| # | 基准场景 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 08 | `UnityEngine.Vector3` Field Get | 198.7 ns | 84.5 ns | 11.9 ns *(16.7× / 7.1×)* | **0.7 ns** *(283.9× / 120.7×)* |
| 09 | `UnityEngine.Vector3` Construct `(1,2,3)` | 183.1 ns | 116.1 ns | 17.8 ns *(10.3× / 6.5×)* | **0.7 ns** *(261.6× / 165.9×)* |
| 10 | `UnityEngine.Vector3` Operator `+` | 260.4 ns | 79.3 ns | 7.2 ns *(36.2× / 11.0×)* | **0.2 ns** *(1302.0× / 396.5×)* |
| 11 | `UnityEngine.Vector3` Method (`v->v`) | 122.2 ns | 73.8 ns | 18.8 ns *(6.5× / 3.9×)* | **5.0 ns** *(24.4× / 14.8×)* |
| 12 | `UnityEngine.Transform.position` Get+Set | 313.5 ns | 144.1 ns | **124.4 ns** *(2.5× / 1.2×)* | 125.3 ns *(2.5× / 1.2×)* |
| 13 | Custom Struct Field Get (`Bench.Vec3`) | 182.2 ns | 85.0 ns | **59.0 ns** *(3.1× / 1.4×)* | 59.4 ns *(3.1× / 1.4×)* |
| 14 | Custom Struct Construct `Bench.Vec3(1,2,3)` | 173.4 ns | 115.0 ns | **72.4 ns** *(2.4× / 1.6×)* | 77.4 ns *(2.2× / 1.5×)* |
| 15 | Custom Struct Operator `+` (`Bench.Vec3`) | 260.8 ns | 79.6 ns | **58.3 ns** *(4.5× / 1.4×)* | 60.7 ns *(4.3× / 1.3×)* |
| 16 | Custom Struct Method (`Bench.Vec3->Vec3`) | 125.4 ns | 72.3 ns | **61.1 ns** *(2.1× / 1.2×)* | 65.8 ns *(1.9× / 1.1×)* |

> 注：为避免带副作用的用户自定义结构体被误优化，`ZLuaVM` 的 16B 非 GC 内联向量严格限定白名单为标准数学向量（`UnityEngine.Vector2/3`、`System.Numerics.Vector2/3`、`Unity.Mathematics.float2/3`）；普通自定义结构体（#13–16）走标准 0-GC `ByVal` 通道，仍领先 xLua `1.9×~4.5×`、领先原版 ZLua `1.1×~1.6×`。

### Category 3：方法调用、容器与事件（17–27）

| # | 基准场景 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 17 | Instance Method (`int,int->int`) | 62.9 ns | 38.0 ns | 16.8 ns *(3.7× / 2.3×)* | **3.0 ns** *(21.0× / 12.7×)* |
| 18 | Instance Method (`class` param) | 107.0 ns | 36.9 ns | 16.8 ns *(6.4× / 2.2×)* | **2.6 ns** *(41.2× / 14.2×)* |
| 19 | Instance Method (`string->int`) | 180.8 ns *(12.3 B)* | 83.1 ns *(6.6 B)* | **21.0 ns** *(0 B · 8.6× / 4.0×)* | 22.0 ns *(0 B · 8.2× / 3.8×)* |
| 20 | Static Method (`int,int->int`) | 31.0 ns | 37.2 ns | 15.3 ns *(2.0× / 2.4×)* | **2.9 ns** *(10.7× / 12.8×)* |
| 21 | Overloaded Method (`int`) | 60.7 ns | 52.8 ns | 14.8 ns *(4.1× / 3.6×)* | **3.7 ns** *(16.4× / 14.3×)* |
| 22 | Method with `out` param (`int->int,out`) | 62.7 ns | **46.3 ns** | 52.1 ns *(1.20× / 0.89×)* | 52.3 ns *(1.20× / 0.89×)* |
| 23 | Array Get+Set (`int[] arr[0]` / `arr:get/set`) | 253.9 ns | 58.7 ns | 10.9 ns *(23.3× / 5.4×)* | **0.4 ns** *(634.8× / 146.8×)* |
| 24 | `List<int>` Indexer Get | 178.5 ns | 33.6 ns | 7.5 ns *(23.8× / 4.5×)* | **0.4 ns** *(446.3× / 84.0×)* |
| 25 | `Dict<string,int>` Indexer Get | 120.2 ns *(6.6 B)* | 86.9 ns *(3.3 B)* | 39.0 ns *(0 B · 3.1× / 2.2×)* | **26.1 ns** *(0 B · 4.6× / 3.3×)* |
| 26 | Event Add+Remove | 580.3 ns *(0.8 B)* | 112.3 ns *(预缓存委托)* | 168.3 ns *(0 B · 3.4× / 0.67×)* | **116.5 ns** *(0 B · 5.0× / 0.96×)* |
| 27 | Event Fire (C# invokes Lua) | 88.6 ns | 58.0 ns | **49.2 ns** *(1.8× / 1.2×)* | 50.5 ns *(1.8× / 1.1×)* |

### Category 4：C# → Lua 跨语言调用（28–35）

| # | 基准场景 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 28 | Delegate `Func<int,int,int>` | 31.6 ns | 35.1 ns | 21.3 ns *(1.5× / 1.6×)* | **6.0 ns** *(5.3× / 5.9×)* |
| 29 | Delegate `Func<Vector3,Vector3>` | 94.0 ns | 69.7 ns | 23.9 ns *(3.9× / 2.9×)* | **7.4 ns** *(12.7× / 9.4×)* |
| 30 | Delegate `Func<Bench.Vec3,Vec3>` | 93.8 ns | **71.8 ns** | 75.2 ns *(1.2× / 0.95×)* | 77.6 ns *(1.2× / 0.93×)* |
| 31 | Delegate `Func<string,int>` | 81.9 ns | 51.9 ns | **28.2 ns** *(2.9× / 1.8×)* | 30.1 ns *(2.7× / 1.7×)* |
| 32 | `LuaTable.Get<int>` | 185.1 ns | N/A | 9.4 ns *(19.7×)* | **7.6 ns** *(24.4×)* |
| 33 | `LuaTable.Set<int>` | 166.6 ns | N/A | **9.7 ns** *(17.2×)* | 11.6 ns *(14.4×)* |
| 34 | `LuaFunction.Func<int,int,int>` | 169.3 ns | N/A | 27.5 ns *(6.2×)* | **15.6 ns** *(10.9×)* |
| 35 | `[CSharpCallLua]` Interface Proxy | 100.3 ns | N/A | 45.9 ns *(2.2× · 0 B)* | **45.6 ns** *(2.2× · 0 B)* |

### Category 5：纯 Lua 计算与真实游戏综合负载（36–40）

| # | 基准场景 | xLua (GenWrap) | 原版 ZLua v1.2.0 | ZXLua 纯 AOT (`JIT=0`) | ZXLua Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 36 | Pure Lua Int Arithmetic Loop (`i//2`, per iter) | 8.6 ns | 9.6 ns | 9.2 ns *(0.93× / 1.04×)* | **0.5 ns** *(17.2× / 19.2×)* |
| 37 | Pure Lua Float Math Loop (per iter) | 5.3 ns | 6.2 ns | 6.5 ns *(0.82× / 0.95×)* | **2.6 ns** *(2.0× / 2.4×)* |
| 38 | Pure Lua Recursive `Fib(24)` (per call) | 2.494 ms | **2.456 ms** | 2.672 ms *(0.93× / 0.92×)* | 2.592 ms *(0.96× / 0.95×)* |
| 39 | **Real Game: 1000-Entity `Vector3` Update** (per frame) | 999.3 μs | 282.0 μs | 17.9 μs *(55.8× / 15.7×)* | **1.37 μs** *(729.1× / 205.7×)* |
| 40 | **Real Game: RPG Combat Damage Pipeline** (per hit) | 266.2 ns | 107.2 ns | **40.7 ns** *(6.5× / 2.6×)* | 41.5 ns *(6.4× / 2.6×)* |

---

## 四、各平台执行层与合规边界

| 目标平台 | 默认运行层 | Native JIT 与内存机制 |
| :--- | :--- | :--- |
| **Windows x86-64** | Layer 2（嵌入式 Native JIT） | `VirtualAlloc(RW)` → `VirtualProtect(RX)` + `FlushInstructionCache`（Win64 ABI） |
| **macOS Apple Silicon (ARM64)** | Layer 2（嵌入式 Native JIT） | 单区 `MAP_JIT` + `pthread_jit_write_protect_np` + `sys_icache_invalidate`（无 `allow-jit` 自动降级 Layer 1） |
| **macOS Intel / Linux x86-64** | Layer 2（嵌入式 Native JIT） | System V AMD64 ABI + W^X `mmap`/`mprotect` |
| **Android / Linux ARM64** | Layer 2（嵌入式 Native JIT） | AAPCS64 + NEON 4S + `mmap(RW)` → `mprotect(RX)` + `__builtin___clear_cache` |
| **iOS / tvOS / visionOS / WebGL / UWP / 主机** | Layer 1（纯 AOT 增强解释器） | **编译期硬门控 `ZLUA_VM_NATIVE_JIT = 0`**，零 JIT 代码与 W^X 符号编入二进制 |

> 测试条件：Unity `2022.3.62f2`，IL2CPP Win64 Release（`/O2`），同机静默 CPU 顺序执行 4 个独立 Player（`-batchmode -nographics`），每项预热后 5 轮取中位数，并在计时前统一执行 `CHECK|OK` 正确性校验。完整历史变更与代码审核见 [CHANGELOG.md](CHANGELOG.md) 与 [CODE-REVIEW.md](CODE-REVIEW.md)。
