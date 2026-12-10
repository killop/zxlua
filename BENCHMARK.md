# ZXLua 性能基准报告（IL2CPP Release 实测）

本报告记录 **ZXLua**（基于 [ZLua v1.2.0](https://github.com/focus-creative-games/zlua) 二次开发，内置独立 C++ 虚拟机 `ZLuaVM` 与完整 xLua 兼容层）在真实 **Unity 2022.3.60f1 IL2CPP Win64 Release** 环境下，相对满配 **GenWrap xLua** 的端到端 23 项性能对比结果。

---

## 一、核心结论（vs 满配 GenWrap xLua，23 / 23 全胜、全项 0.0 B GC）

| 交互方向 | 用例数 | 改造前 ZXLua（Lua 5.3 + FastMT） | `ZLuaVM` 纯 AOT 增强解释器（`JIT=0`，iOS / WebGL / 主机） | `ZLuaVM` 嵌入式 Native JIT（`JIT=1`，PC / macOS / Android） |
| :--- | :---: | :---: | :---: | :---: |
| **Lua → C#**（字段 / 属性 / 结构体 / 方法 / 构造 / 运算符 / 数组 / `List` / `Dict` / 事件 / `CS.*`） | 18 | **3.81×** | **8.23×** | **96.99×** |
| **C# → Lua**（委托 `Func<int,int,int>` / `Func<Vec3,Vec3>` / `LuaTable` / `LuaFunction`） | 5 | **4.34×** | **7.08×** | **11.97×** |
| **全部 23 项几何平均加速比** | **23** | **3.92×** | **7.96×** | **61.55×** |
| **GC 分配（全部 23 项）** | **23** | **全项 0.0 B/op** | **全项 0.0 B/op** | **全项 0.0 B/op** |

> 对照基线 `xLua (GenWrap)` 在全部 23 项中已启用完整 `[LuaCallCSharp]` / `[CSharpCallLua]` / `[GCOptimize]` 代码生成（`GenWrap`），其中第 16 项 `Dict<string,int>` 仍产生 **7.4 B/op** 托管 GC；ZXLua 三个阶段全部 **23 / 23 项均为 0.0 B/op GC**。

---

## 二、测试环境与方法学

- **引擎与后端**：Unity `2022.3.60f1`，Scripting Backend = **IL2CPP**，Win64 **Release**（`/O2`），x86-64 实机独立 Player（`BenchZXLua.exe` vs `BenchXLua.exe`）。
- **Lua ABI 版本**：对照双方均运行于 **Lua 5.3** 语义与 C API 之上（`ZLuaVM` 100% 兼容 Lua 5.3 C API，同时仓库保留切换回标准 Lua 5.1–5.5 / LuaJIT 的完整能力）。
- **零作弊约束**：
  - 全部用例在预热完成后运行高迭代循环，每次迭代均执行真实对象字段读写、真实数组/`List`/`Dict` 边界检查与真实 IL2CPP 方法调用，并将累加结果回写校验以杜绝死代码消除（DCE）。
  - 同次实机运行同步执行功能与精确 Deopt 断言，确保极致性能不牺牲任何正确性：
    - 兼容与边缘断言：`CHECK|vx=5|hit=77|list0=100|dicthp=500|type=BenchTarget|edge=v2=6,9,12 arr=true oob=true arity=true dmiss=true ovi=11 ovs=3 null=true obj=42 dset=true|csEdge=True`
    - JIT 精确语义与 Deopt 断言：`JIT_CHECK|exact=true oob=true rel=true dyn=true exc=true ovf=true`（覆盖精确数值、越界、释放对象、动态变更、C# 异常与 `int32` 溢出回退）。

---

## 三、23 项实机逐项明细对比（单位：`ns/op`）

> `×` 倍率为 `xLua (GenWrap) / ZXLua`（数值越大代表 ZXLua 越快）；除标注外，其余项 GC 均为 `0.0 B/op`。

| # | 基准场景 | xLua (GenWrap) | 改造前 ZXLua | `ZLuaVM` 纯 AOT (`JIT=0`) | `ZLuaVM` Native JIT (`JIT=1`) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 01 | Lua→C# Instance Field Get (`int`) | 65.1 ns | 11.2 ns (5.8×) | 5.8 ns (11.2×) | **0.2 ns (325.5×)** |
| 02 | Lua→C# Instance Field Set (`int`) | 52.7 ns | 11.2 ns (4.7×) | 4.2 ns (12.5×) | **0.2 ns (263.5×)** |
| 03 | Lua→C# Instance Property Get (`int`) | 63.1 ns | 14.4 ns (4.4×) | 6.1 ns (10.3×) | **0.2 ns (315.5×)** |
| 04 | Lua→C# Instance Property Set (`int`) | 52.0 ns | 13.8 ns (3.8×) | 4.2 ns (12.4×) | **0.2 ns (260.0×)** |
| 05 | Lua→C# Struct Field Get (`Vec3`) | 184.9 ns | 60.0 ns (3.1×) | 11.6 ns (15.9×) | **0.8 ns (231.1×)** |
| 06 | Lua→C# Static Field Get (`int`) | 41.1 ns | 12.6 ns (3.3×) | 5.9 ns (7.0×) | **0.3 ns (137.0×)** |
| 07 | Lua→C# Instance Method (`int,int->int`) | 59.8 ns | 20.7 ns (2.9×) | 15.2 ns (3.9×) | **2.6 ns (23.0×)** |
| 08 | Lua→C# Instance Method (`class` param) | 94.8 ns | 20.7 ns (4.6×) | 13.9 ns (6.8×) | **2.6 ns (36.5×)** |
| 09 | Lua→C# Instance Method (`Vec3->Vec3`) | 120.7 ns | 53.1 ns (2.3×) | 17.4 ns (6.9×) | **4.9 ns (24.6×)** |
| 10 | Lua→C# Static Method (`int,int->int`) | 30.5 ns | 20.3 ns (1.5×) | 14.8 ns (2.1×) | **2.7 ns (11.3×)** |
| 11 | Lua→C# Overloaded Method (`int`) | 62.1 ns | 21.7 ns (2.9×) | 13.9 ns (4.5×) | **2.9 ns (21.4×)** |
| 12 | Lua→C# Construct Struct `Vec3(1,2,3)` | 172.3 ns | 57.8 ns (3.0×) | 17.9 ns (9.6×) | **0.7 ns (246.1×)** |
| 13 | Lua→C# Struct Operator `+` (`v1 + v2`) | 231.5 ns | 52.9 ns (4.4×) | 7.2 ns (32.2×) | **0.2 ns (1157.5×)** |
| 14 | Lua→C# Array Get+Set (`arr[0]`) | 224.9 ns | 14.5 ns (15.5×) | 9.2 ns (24.4×) | **0.4 ns (562.3×)** |
| 15 | Lua→C# `List<int>` Indexer Get (`list[0]`) | 163.0 ns | 13.6 ns (12.0×) | 6.5 ns (25.1×) | **0.3 ns (543.3×)** |
| 16 | Lua→C# `Dict<string,int>` Indexer Get | 124.3 ns *(7.4 B GC)* | 42.5 ns *(0.0 B)* (2.9×) | 33.4 ns *(0.0 B)* (3.7×) | **25.4 ns *(0.0 B)* (4.9×)** |
| 17 | Lua→C# Event Add+Remove (`'+'/'-'`) | 553.2 ns | 181.7 ns (3.0×) | 167.7 ns (3.3×) | **113.8 ns (4.9×)** |
| 18 | Lua `CS.Bench.BenchTarget.StaticInt` | 50.1 ns | 22.0 ns (2.3×) | 13.4 ns (3.7×) | **0.2 ns (250.5×)** |
| 19 | C#→Lua Delegate `Func<int,int,int>` | 29.0 ns | 20.7 ns (1.4×) | 19.1 ns (1.5×) | **6.0 ns (4.8×)** |
| 20 | C#→Lua Delegate `Func<Vec3,Vec3>` | 93.6 ns | 62.0 ns (1.5×) | 20.2 ns (4.6×) | **8.2 ns (11.4×)** |
| 21 | C#→Lua `LuaTable.Get<int>` | 188.7 ns | 17.8 ns (10.6×) | 9.4 ns (20.1×) | **9.8 ns (19.3×)** |
| 22 | C#→Lua `LuaTable.Set<int>` | 170.3 ns | 17.0 ns (10.0×) | 8.9 ns (19.1×) | **9.4 ns (18.1×)** |
| 23 | C#→Lua `LuaFunction.Func<int,int,int>` | 172.5 ns | 25.1 ns (6.9×) | 26.2 ns (6.6×) | **13.5 ns (12.8×)** |
| **—** | **几何平均加速比（23 项全部 0.0 B GC）** | **1.00×** | **3.92×** | **7.96×** | **61.55×** |

---

## 四、各平台执行层与合规边界

| 目标平台 | 默认运行层 | Native JIT 开关与内存机制 | 典型性能定位 |
| :--- | :--- | :--- | :--- |
| **Windows x86-64** | Layer 2（嵌入式 Native JIT） | `VirtualAlloc(RW)` → `VirtualProtect(RX)` + `FlushInstructionCache`（Win64 ABI） | **~61.5×**（相对 GenWrap xLua） |
| **macOS Apple Silicon (ARM64)** | Layer 2（嵌入式 Native JIT） | 单区 `MAP_JIT` + 线程硬件 W^X `pthread_jit_write_protect_np` + `sys_icache_invalidate`（未授 `allow-jit` 时自动静默回退 Layer 1） | **Native ARM64 NEON 4S** |
| **macOS Intel / Linux x86-64** | Layer 2（嵌入式 Native JIT） | System V AMD64 ABI + W^X `mmap`/`mprotect`（macOS 支持 `MAP_JIT` 与 `sys_icache_invalidate`） | **Native x86-64 SysV** |
| **Android / Linux ARM64** | Layer 2（嵌入式 Native JIT） | AAPCS64 + NEON 4S + `mmap(RW)` → `mprotect(RX)` + `__builtin___clear_cache` | **Native ARM64 NEON 4S** |
| **iOS / tvOS / visionOS / WebGL / UWP / 主机** | Layer 1（纯 AOT 增强解释器） | **编译期硬门控 `ZLUA_VM_NATIVE_JIT = 0`**，零 JIT 代码与 W^X 符号编入二进制，完全符合 App Store 与主机审核要求 | **~7.96×**（相对 GenWrap xLua，0 B GC） |

---

## 五、四步核心架构优化说明

1. **Step 1 — 独立离线 C++ 虚拟机 `ZLuaVM` 与零开销 C++ EH**：内置 `ZLua~/zlua-vm/`，启用零开销 C++ 异常处理（非抛异常路径消除 `setjmp` 保存开销）、64 槽 GC 安全固定 `Il2CppString* -> TString*` 键缓存与 `zlua_fast_call_event` 事件直调快路径。
2. **Step 2 — 字节码内联缓存（IC）与 Table Shape 版本控制**：在 `OP_GETTABUP`/`OP_GETTABLE`/`OP_SETTABUP`/`OP_SETTABLE`/`OP_SELF`/`OP_CALL` 接入共享每 PC 64 字节 `ZLuaICSlot`（含精确 `Il2CppClass*`、`Udata::len`、`Table::zlua_shape_ver` 与全局 `zlua_ic_epoch` 守卫），直通 Roslyn 自动属性、`SZARRAY`、`List<T>` 及 1-hop 异常安全 AOT 方法调用，Clang/GCC 启用 computed-goto 分发。
3. **Step 3 — 16 字节零膨胀非 GC 内联 `Vec2`/`Vec3` `TValue`**：复用 64 位 `TValue` 尾部 4 字节对齐填充位存放 `float z_`（`sizeof(TValue)` 严格保持 16 字节），对标准纯数学向量（`UnityEngine.Vector2/3`、`System.Numerics.Vector2/3`、`Unity.Mathematics.float2/3`）实现零 Lua `Udata` 分配、零 GC 检查的 `+`/`-`/`-v`/`.x/.y/.z`/构造器与委托直传。
4. **Step 4 — 嵌入式零依赖 W^X Native JIT 与精确 Deopt**：复用解释器 IC 采集的类型反馈，将热点数值循环（OSR）与热点纯数值/`Vec3` C#→Lua 委托编译为原生 x86-64（SSE2）/ ARM64（NEON 4S）机器码；任意守卫失败、调试钩子挂载、重入回调或 C# 异常均经异常安全跳板精确回写现场并 Deopt 回解释器对应字节码 PC。

完整变更与两轮全量代码审核修复记录见 [CHANGELOG.md](CHANGELOG.md) 与 [CODE_REVIEW.md](CODE_REVIEW.md)。
