# Changelog

本仓库（**ZXLua**）基于上游 [ZLua v1.2.0](https://github.com/focus-creative-games/zlua) 二次开发，核心变更包含两部分：
1. **Editor (Mono) + Player (Il2Cpp) 双端完整的 xLua 兼容层**：让现有 xLua 项目的 C# 与 Lua 代码近乎零改动迁移到 ZLua。
2. **独立 C++ 虚拟机 `ZLuaVM` 与全链路极限性能优化（Step 1–4 + IL2CPP 40 项专项调优）**：内置零依赖独立 C++ 虚拟机 `ZLua~/zlua-vm/`（100% Lua 5.3 + 标准 `lua.h` C API 兼容，支持无缝回退标准 Lua 5.1–5.5 / LuaJIT），贯穿零开销 C++ EH、字节码内联缓存（IC）、16 字节非 GC 内联 `Vec2`/`Vec3` `TValue`、以及嵌入式 W^X Native JIT（Windows x86-64 + macOS Apple Silicon / Intel / Universal + Linux x86-64 / ARM64 + Android ARM64；iOS/WebGL/主机编译期硬关零符号）。在真实 Unity 2022.3.62f2 IL2CPP Release 四端 40 项基准下实现 **40/40 全项 0.0 B GC**：相对满配 GenWrap xLua 纯 AOT 综合 **5.02×** / Native JIT 综合 **19.78×**；相对原版 ZLua v1.2.0 纯 AOT **2.50×** / Native JIT **11.27×**。

---

## [Unreleased] - 2026-12-11

### 多轮对抗审核与工作区深度复审修复（全部 P0/P1/P2/P3 清零，真机 IL2CPP UT 253 → 255/273）
- **P0 崩溃与进程异常止血（3 项）**：
  - **IL2CPP `[LuaMarshalAs(OpaqueValue)] ref/in` 委托桥（`MarshalMeta.cpp`）**：`CreateByRefParamMeta` 显式补齐 `opaqueMeta->marshalType = LuaMarshalType::OpaqueValue`，根除委托桥解引用实参值崩（SEGFAULT）及返回 8 字节越界写栈。
  - **Mono 复合表弹出保护（`CompositeMarshal.cs`、`CompositeSpecialized.cs`）**：新增 `CompositeMarshal.ProtectedGetField`（无元表走 `lua_rawget` 零开销、有元表走 `ProtectedGetTable` + `savedTop` 回滚 + `lua_checkstack`），消除 C#→Lua 委托返回抛错 `__index` 表时的 `lua_panic`/`abort()`。
  - **IL2CPP AOT 专化表弹出保护（`CompositeSpecializedCodegen.cs`）**：将生成的 `CompositeSpecializedBindings.cpp` 裸 `lua_getfield` 改为 `lua_absindex` + `lua_checkstack(L, 6)` + `LuaStackGuard` + `LuaUtil::ProtectedGetField`，消除真机 IL2CPP 委托返回抛错 `__index` 结构体表时的 `0xC0000409` 崩溃。
- **ZLuaVM、Lua 5.3.3 补丁与 IL2CPP 运行时加固**：
  - `ZLuaVM` 补齐 `debug.setuservalue` 拒绝内联 `ZVEC`、JIT 回退 PC 位宽与表版本追踪、Linux/macOS POSIX 与动态库加载宏修正；同步 `5.3.3.patch` `zlua_vm_call_getter` 的 `wasLuaCi`/`savedCiTop` 保护。
  - `MethodOverloadResolver.cpp` 支持 Lua 5.3+ 无符号 64 位整数（`UInt64.MaxValue` / `uint64.parse`）重载并保留负数 `-1` 优先命中 `long`、补齐 32 位 `IntPtr`/`UIntPtr` 裁剪及装箱宽整数 `decimal` 筛选。
  - `FastMetatable.cpp` 消除 `RefObjFieldString` 在 `catch` 内触发 `longjmp`；新增共享 `LuaUtil::ProtectedGetField`，为 `StructMarshal.cpp`/`CompositeMarshal.cpp` 补齐表判环/深度 32/受保护查表（同时严格保持 POCO `lua_rawget` 仅读自有字段约定）；`XLuaCompatInternalCalls.cpp` 与 `PrimitiveMarshal.cpp` 补齐 `lua_checkstack`；`ObjectMarshal.cpp` 补齐泛型集合公有无参构造校验；`MetaBinding.cpp` 补齐继承接口签名查找、`params` 首参类型表解包与 `TryMaterializeDefaultParam` `Class::Init`/`isExplicitNull` 防护。
  - 修复 IL2CPP 装箱宽整数 `decimal` 精度、枚举组合标志/数值字符串 `__CastFrom`、无效 UTF-8 替换 `U+FFFD`、派生属性遮蔽基类方法、GTAP/扩展方法接收者继承优先级、`GetFunction<T>` 复合缓存键与 `package.preload` 空加载器兼容、32 位指针哈希位移、及自定义加载器优先级与隔离。
- **Mono 后端、XML 热重载、Lua 脚本与 xLua 兼容层加固**：
  - `DefaultParameterUtil.cs`、`LuaArgMatchCandidate.cs`、`DynamicBridgeFactory.cs` 全量按 `LuaMarshalAsXmlRegistry` 隔离缓存，实现 `MarshalAs` XML 热重载（如 `UnpackedValues` ↔ `Table`）即时失效；`LuaMarshalAsXmlLoader`/`Registry` 与 `LuaAliasXmlLoader`/`Registry` 补齐跨程序集继承隔离、泛型声明顺序歧义拒绝及非法枚举值加载期报错。
  - `BridgeMarshaling.cs`、`InterpretedMethodInvoker.cs`、`DelegateInvokerCache.cs`、`MethodEmitter.cs` 补齐 `[LuaMarshalAs]`（`Bytes`/`UserData`/`ActualTypeUserData`）返回与委托封送、静态 `params` 传类型表防误剥及 17+ 实参 `params` 重载；`StructMarshal.cs`/`ArrayMarshal.cs`/`XLuaCompatRuntimeMono.cs` 补齐异常栈回滚、`RawObject` 解包、`BuiltinPinGc` 回调安全与多 `lua_State` 复位；`ObjectMarshal.cs` 规范化装箱 64 位整数；`MetaBinding.cs` 补齐继承接口签名查找与多层接口继承距离；统一拒绝 `bool[]`/`char[]` `to_bytes` 并放行有界 1D 数组 `to_table`。
  - `xluacompat.lua`（同步重生成 `BuiltinScripts.inc`）与 `adaptor.lua` 完善 `pairs()` 对 `IList<T>`/`IEnumerable<T>`/显式 ref 与 struct `IEnumerator<T>`/含 `"GetEnumerator()"` 键字典的遍历及 `IDisposable` 释放（含 Lua 5.4 `<close>`）、`get_runtime_type` 避开字典索引器拦截、点分隔 `Alias` 重绑同步失效已缓存局部命名空间表、无 `_ENV` 闭包 `setfenv`/`getfenv`、以及 `adaptor.lua` `CS`/非 `CS` 占位符冲突校验。
  - `XLuaTable.cs`、`XLuaFunction.cs`、`XLuaEnv.cs`、`XLuaBase.cs`、`LuaFramePump.cs`、`LuaMonoAppDomain.cs`、`LuaIl2CppAppDomain.cs` 补齐 `IntPtr` 独立 `lightuserdata` 语义、派生 `List<T>`/`Dictionary<K,V>` 表转换、`convertTables` 按 `CanProxyInterface`/1D 数组精确收窄、`CastToType` 循环深度 32 防护、空键路径读写、线程安全 `Dispose`/重试、`collectgarbage`/`_G` 劫持免疫及 `LuaFramePump` 域重置异常恢复。
- **Editor CodeGen、Installer 与构建处理器加固**：
  - `XLuaInterfaceProxyCodegen.cs` 补齐反射与 dnlib 元数据双路径隔离（排除 Editor 接口、支持条件编译/Editor 静态配置/预编译 DLL/闭合泛型接口）、排除 `IntPtr` 与派生集合/不可缓存泛型基类出缓存委托、改用 `__zlua_p{i}` 与全限定调用防参数名遮蔽、引入 `TryGetDefinitionRef` 修复 dnlib `GenericInstSig` 解析、并拒绝 C# 8/9 非公有抽象接口及非公有属性访问器。
  - `PrebuildCommand.cs` 改为先删旧标记再 staging 原子提交；`CheckGenerateAll.cs` 纳入 `Development`/Release 模式与 `Assets/`（跳过 `.`/`~`）+ 已注册 UPM 包 `link.xml` 指纹；`LocalInstaller.cs`/`HybridCLRBaseline.cs`/`SetupIl2CppEnv.cs`/`BuiltinScriptsCodegen.cs`/`AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs` 修复内容哈希安装指纹、干净 HybridCLR 基线刷新、禁用保留自定义 `UNITY_IL2CPP_PATH`、缺失内置脚本显式报错、UTF-8 统一八进制字面量与 Xcode ≥3 次重复 `ShellScript` 去重。
- **文档与全栈实机验证**：更新 [`CODE-REVIEW.md`](CODE-REVIEW.md)（重命名自 `CODE_REVIEW.md`）；IL2CPP C++ 94/94 翻译单元（FastMT 1/0）0 错 0 警，Unity 4 程序集 0 错，`5.3.3.patch` 应用并编译通过，Mono 5 版本 `XLuaCompatTestRunner` 130/130 PASS，Mono 4 版本 `R5CSharpTests` T1–T33 132/132 PASS，Editor CodeGen + Roslyn C# 9.0 反射/dnlib 双路径通过，真实 Unity 2022.3.62f2 IL2CPP Release Player 全链路 Exit 0（官方 xLua UT **255/273** + 全部 IL2CPP 专项检查通过）。

### IL2CPP 40 项四端基准专项性能优化（全部 40/40 项 0.0 B GC）
- **`[CSharpCallLua]` AOT 接口代理零 GC 委托缓存（#35：`786.9 ns / 16.4 B → 45.6 ns / 0.0 B`，自提 17.4×，快于 xLua 2.2×）**：
  - `zlua_fastmt.{h,cpp}`、`lvm.cpp`、`lapi.cpp` 暴露 `zlua_table_get_mutation_version`（基于 `Table::zlua_shape_ver`，补全数组直写与 `lua_setmetatable` 失效追踪）。
  - `XLuaCompatInternalCalls.cpp`、`MetadataUtil.cpp`、`XLuaTable.cs`、`LuaIl2CppAppDomain.cs`、`XLuaInterfaceProxyRegistry.cs` 与 `XLuaInterfaceProxyCodegen.cs` 为常规接口方法生成强类型缓存委托字段（`Func<LuaTable,...>` / `Action<LuaTable,...>`），热路径跳过 `object[]` 装箱与重复查表。
- **GC 安全的 C#→Lua 字符串推送缓存与 `ZLUA_IC_OBJ_FIELD_STRING`（#05：`54.3 → 9.4 ns`；#31：`44.4 → 28.2 ns`）**：
  - `lstate.{h,cpp}`、`lstring.cpp`、`zlua_fastmt.{h,cpp}`、`StringMarshal.cpp` 新增 64 槽 `Il2CppString* -> TString*` 直映缓存（C# 侧由 Boehm `AllocateFixed` 根固定、Lua 侧随 `luaS_clearcache` 弱清除）。
  - `MetaBinding.h`、`FastMetatable.cpp`、`zlua_ic.h`、`lvm.cpp` 新增 `FastDirectKind::RefObjFieldString` 与 `ZLUA_IC_OBJ_FIELD_STRING`（覆盖字段与 Roslyn 自动属性直读）。
- **`out` 参数绑定期位掩码预计算与纯 `out` 快路径（#22：`64.5 → 52.1 ns`）**：
  - `MarshalDefs.h`、`MetaBinding.cpp`、`MethodBridge.cpp` 预计算 `outParamMask`/`byRefOutParamMask`/`outPushTotalSlots`/`hasRefParam`，纯 `out` 路径跳过每调用 3 次 IL2CPP 自定义特性扫描与 `refSlots`/`isOpaqueRef` 栈清零。
- **`List<Vector3>` / `Vector3[]` 内联向量 IC 与 Native JIT 双架构直通（#39：`233.4 μs → 17.9 μs` AOT / `1.37 μs` JIT，达 xLua 729× / ZLua 205.7×）**：
  - `zlua_ic.h`、`lvm.cpp`、`FastMetatable.cpp` 新增 `ZLUA_IC_LIST_ZVEC3/2` 与 `ZLUA_IC_SZARRAY_ZVEC3/2`。
  - `zlua_jit_ir.h`、`zlua_jit.cpp`、`zlua_jit_x64.cpp`、`zlua_jit_arm64.cpp` 新增 `JOP_SZARRAY_GET/SET_ZVEC3` 与 `JOP_LIST_GET/SET_ZVEC3`（x86-64 Win64/SysV 与 ARM64 全支持）。
- **纯 Lua `OP_IDIV` / `OP_MOD` 整数算术 Native JIT 支持（#36：`8.9 → 0.5 ns`，达 xLua 17.2× / ZLua 19.2×）**：
  - `zlua_jit_ir.h`、`zlua_jit.cpp`、`zlua_jit_x64.cpp`、`zlua_jit_arm64.cpp` 新增 `JOP_IDIV_I64`/`JOP_MOD_I64`，正 2 的幂常量直出 1 周期 `SAR/ASR` 与 `AND`，通用除数完整实现 Lua 5.3 向下取整并对 `b == 0` / `INT64_MIN // -1` 安全 Deopt。
- **文档同步更新**：[BENCHMARK.md](BENCHMARK.md)、[README.md](README.md)、[README_EN.md](README_EN.md) 全量更新为 Unity `2022.3.62f2` IL2CPP Release 四端（xLua GenWrap / 原版 ZLua v1.2.0 / ZXLua Pure AOT / ZXLua Native JIT）40 项实测数据。

### 官方腾讯 xLua 273 项测试集双端适配与第三/四轮全量代码审核修复（26 / 26 清零）
- **双端 `[CSharpCallLua]` 接口代理与官方 UT 兼容**：新增 IL2CPP AOT 接口代理生成与注册表（`XLuaInterfaceProxyCodegen.cs` / `XLuaInterfaceProxyRegistry.cs`）与 Mono 侧 `LuaTableInterfaceProxy.cs`，并补齐重载决议、装箱值类型、`out`/`ref`、运算符、泛型/数组/枚举兼容；官方腾讯 xLua 273 项 UT 在实机 IL2CPP Release 通过 **`253 / 273` + `IL2CPP_EXTRA_SANITY_PASSED`**，Mono Lua 5.3 通过 **`249 / 273`**。
- **第三/四轮代码审核 26 / 26 项全部修复并更新 [`CODE-REVIEW.md`](CODE-REVIEW.md)**：修复 `out` 参数误按 `void**` 解引用、递归 JIT `consecDeopts >= 16` 延迟释放防 UAF、`T[]` 元表先写 `__len` 再统一单次密封、`SZARRAY`/`OBJ_FIELD`/`CALL_INST_OBJ_R4` 运行期 `klass` 守卫、`CodePool` 块级复用防热更新耗尽、以及 22 份 PUC-Rio Lua 5.1–5.5 补丁 V3 安全同步等全部问题。

---

## [Unreleased] - 2026-12-10

### 文档更新：新增独立性能基准报告 `BENCHMARK.md` 并更新 README 基准指向
- 新增根目录 [BENCHMARK.md](BENCHMARK.md)，沉淀完整的 Unity 2022.3.60f1 IL2CPP Release 23 项实测对比（vs 满配 GenWrap xLua：23/23 全胜、全项 0.0 B GC，纯 AOT 综合 **7.96×** / Native JIT 综合 **61.55×**）、方向汇总（`Lua→C#` 8.23× / 96.99×，`C#→Lua` 7.08× / 11.97×）、平台执行层矩阵与零作弊校验断言。
- 更新 [README.md](README.md) 与 [README_EN.md](README_EN.md)，将全部性能基准链接与摘要表直接指向本仓库 [BENCHMARK.md](BENCHMARK.md)。

### 第二轮全量代码审核修复（全部 46 / 46 审核缺陷清零：Part A ZXLua 二开 38/38 + Part B ZLua 原生核心 8/8）
- **ZLuaVM 核心虚拟机、GC、IC 与内联 `Vec` 加固（`R2-A-C11`, `R2-A-C13`, `R2-A-C15`, `R2-A-H7`–`R2-A-H12`, `R2-A-M3`–`R2-A-M5`, `R2-A-M8`）**：
  - `ldo.cpp` 为 `luaD_rawrunprotected`、`luaD_call` 及受保护入口引入 RAII 状态守卫，防止非 Lua C++ 异常穿透后留下悬空 `L->errorJmp` 与失步的 `L->nCcalls`/`L->ci`；`lprefix.h` 补齐 `_DARWIN_C_SOURCE`/`_DEFAULT_SOURCE`；`luaconf.h`/`zlua_vm_config.h` 引入 `<winapifamily.h>` 分区检测与 `_XBOX_ONE` 排除（UWP/Xbox 强制 `ZLUA_VM_NATIVE_JIT = 0` 且不启用桌面 `LUA_USE_WINDOWS`），并在 `!ZLUA_FAST_METATABLE` 时自动关闭 `ZLUA_VM_INLINE_VEC`/`ZLUA_VM_NATIVE_JIT`；`loslib.cpp` 直接以 `LUA_USE_IOS` 门控 `os_execute` 消除 Lump 编译隐患；`loadlib.cpp` 补 `WIN32_LEAN_AND_MEAN`/`NOMINMAX`。
  - `lvm.cpp`/`zlua_ic.h`/`zlua_fastmt.cpp` 将密封元表与内联 `ZVEC` 分发移入 `luaV_finishget`/`luaV_finishset` 的 `MAXTAGLOOP` 链式循环，为所有解释器 IC（`zlua_ic_try_get`/`set`/`call` 及冷填充）补充 `Udata::len` 下界守卫、精确 `ic->ptrF`（`Il2CppClass*`）校验、非对齐 `memcpy` 读写、`List<T>` `_items->max_length` 越界守卫、静态表 `h->zlua_ic_cached`/`shape_ver` 守卫、`OP_CALL` 避开 `fasttm(TM_CALL)` 断言、以及 `luaV_finishOp` 恢复 `L->top = ci->top` 消除 `OP_GETTABLE` `yield` 栈泄漏；`CClosure` 新增 `zlua_ic_cached` 标志由 `lgc.cpp:freeobj` 释放时递增 `zlua_ic_epoch` 根除 ABA 误调。
  - `lobject.h`/`lstate.h`/`lstate.cpp`/`lapi.cpp`/`ltable.cpp`/`lgc.cpp` 拓宽 `Udata::ttuv_` 并新增 `user_z_` 保持 `setuservalue`/`getuservalue` 内联 `ZVEC3.z` 无损、用 `do { ... } while (0)` 包裹 `setzvec2/3value` 并统一初始化 `TValue::z_`、`luaH_new` 先零初始化 `zlua_shape_ver` 再调 `setnodevector`、拒绝含 `NaN` 分量的内联 `ZVEC` 作为表键、`lgc.cpp` 修正 `zlua_ud_freelist` 下的 `GCestimate` 增量更新并将 `zlua_vtypes[i].mt` 纳入 `markmt()`、`zlua_fast_intern_shortstr` 先锚定再提交并移除内部 `luaC_checkGC`、`zlua_fast_pcall_prim` OOM 推送 `G(L)->memerrmsg`、`lapi.cpp`/`ldo.cpp` 在 `zlua_in_jit_loop > 0` 写入/重入时递增 `zlua_ic_epoch`（含非零回绕保护）。
- **嵌入式 Native JIT 核心、x86-64 与 ARM64 后端修复（`R2-A-C1`–`R2-A-C10`, `R2-A-H3`–`R2-A-H5`, `R2-A-M1`, `R2-A-M2`）**：
  - `zlua_jit.cpp`/`zlua_jit_ir.h`/`zlua_jit.h` 修复 `LoopBuilder::Build` 在写 `vregIsLuaReg[24]` 前先检 `maxstacksize <= kMaxVRegs`、`OP_MOVE` 禁止别名复用且拒绝向 `< forBaseReg` 写入不可物化值、`JG_REG_F64` 默认严格守卫 `LUA_TNUMFLT` 保护 64 位整数精度、拒绝写 `for` 循环外层变量 `0xFu << forBaseReg`、解引用 `ic->ptrB` 前校验 `zlua_shape_ver`、核验 `upvalObjMt`/`upvalTblPtr`/`uvIdx < 64`、全量改走 `CheckAndSetVRegType` 并增加 `OP_SELF` 安全 Deopt 校验、`JitVec` OOM 传播与 `CodePool` 4 MiB 上限、macOS Apple Silicon 单次预留 4 MiB `MAP_JIT` 区域供池复用与 `CommitCode` 失败回滚、外调循环压入 `ZLuaFastFrame` 并递增 `zlua_in_jit_loop`、16 次连续 Deopt 回收重编，以及分离 `ZLUA_JIT_CSIG_FAILED` 防止 Loop/DirectC 互相拉黑。
  - `zlua_jit_x64.cpp` 修复 `JOP_ADD_ZVEC3` 同寄存器自加 `v = v + v` 误发 `subps` 的错误、将 Win64 DirectC `kMap` 收紧为 5 槽（释放 `R10`/`R11` 暂存寄存器）并补全寄存器越界校验、`GuardAndLoadObjFromTv` 增加 `Udata::len` 与 `expectedKlass` 守卫、`JOP_LIST_GET/SET_I32` 增 `_items->max_length` 校验、全部 7 个跳板启用 `< 0` 返回值精确回退至 `lblPre`、`new (std::nothrow)` 容错 OOM。
  - `zlua_jit_arm64.cpp` 修复 `MOV X29, SP`（拆出 `movFromSp`/`movToSp` 避免 `SP/XZR=31` 混淆）并在 `addImm`/`subImm`/`resolveAddr` 涉及 `SP` 时发射扩展寄存器 `ADD/SUB (UXTX)`、补齐严格 `JG_REG_F64`/`LoadVec3`/`StoreVec3` `!ir.hasExternalCalls` 门控、`Udata::len`/`expectedKlass`/`_items->max_length` 校验、全部 7 个跳板 `< 0` Deopt 检查与 DirectC 寄存器边界校验。
- **IL2CPP 运行时、封送层与 FastMetatable 加固（`R2-A-C9`–`R2-A-C14`, `R2-A-C16`, `R2-A-H6`, `R2-A-H10`, `R2-A-H11`, `R2-A-H13`, `R2-B-H1`, `R2-B-H3`, `R2-B-M1`–`R2-B-M3`）**：
  - `FastMetatable.cpp` 为全部 7 个 `zlua_jit_tramp_*` 与 `UnwrapWeakRefDelegate` 补全 `try/catch(...)`（未知异常返回 `-1` 触发干净 Deopt）、收紧 Roslyn `<Prop>k__BackingField` 校验（`[CompilerGenerated]`、公开、非虚、非 `init`、精确 `parent`/`pklass`）、`TryPopulateListIC` 验 `ud->viewKlass == klass` 与字段类型/偏移、`zlua_rt_populate_call_ic` 写入 `ptrF = self->klass` 且严格禁止栈分配（`TryGetCachedInlineVecTag` + `flags=4` 限表 `__call`）、`RawSetMethodOnIndexTable`/`RawSetMemberOnTables`/`FastMemberTableIndexMiss`/`OnReleaseObjectUserData` 同步失效 IC。
  - `StructMarshal.{h,cpp}` 移除试探性执行用户代码的 `ProbeInlineVecFlags`，改为严格布局/非-byref 静态检查 + 标准纯数学向量白名单并保护 `ClassInit`；`MarshalMeta.cpp` 门控 `EnsureInlineVecTagSlow` 并为 `Lua2CSMarshalUnityVector2/3/4` 补全 Lua 表回退；`XLuaCompatLib.cpp` 优化同类型 `xlua.cast` 免装箱、`xlua.access` 拒写内联 `ZVEC`、`xlua.metatable_operation` 同步清除内联向量标志并失效 IC；`XLuaCompatInternalCalls.{h,cpp}` & `LuaEnv.{h,cpp}` 清理 `Shutdown` 64 槽根表、检查 `lua_checkstack` 并支持预 5.3 装箱 `Int64` 查表；`LuaMethod.cs`/`MarshalDefs.h`/`LuaEnv.h` 将 `disposed` 原子化为 `int32_t` 并在调用前校验。
  - `TypeRegistry.cpp` 改用 `lua_rawget` + `LUA_TLIGHTUSERDATA` 校验；`TypeRegistryCommon.cpp` 修复静态引用/指针字段写解引用；`MetaBinding.cpp` 与 `MetadataUtil.{h,cpp}` 判空 `static_fields`、修正 `IsPublicProperty` 并逐访问器按公开/`private_accessible` 过滤属性；`InstanceTarget.{h,cpp}` 新增不抛异常的 `TryGetUserDataInfo` 供 `MethodOverloadResolver` 与 `ArrayMarshal` 使用；`PrimitiveMarshal.{h,cpp,cs}` 在 Lua 5.1/5.2/LuaJIT 下对 `|v| > 2^53` 的有符号 `Int64`/`IntPtr` 装箱保真。
- **Lua 兼容脚本、补丁、Mono/C# 兼容层与 Editor/CodeGen 修复（`R2-A-C16`, `R2-A-C17`, `R2-A-H1`, `R2-A-H2`, `R2-A-H11`, `R2-A-H13`, `R2-A-M6`, `R2-A-M7`, `R2-B-C1`, `R2-B-H2`, `R2-B-H4`）**：
  - `xluacompat.lua`（并重生成 `BuiltinScripts.inc`）修复 Lua 5.1 受保护 `__metatable` `pairs()`、1D 有界数组（含 `System.Array` 视图）按 `GetLowerBound(0)` 遍历、按运行时 `System.Type` 分类集合元素及 `lua_iter` 独立递增索引、负数 `[Flags]` 兼容 Lua 5.1–5.5 的 `bor2`（使用 `loadstring or load`）与 `xlua.util.state` 拒绝内联 `ZVEC`；修复 `ZLua~/patches/lua/lua-5.3/5.3.1.patch` 全部 10 处 hunk 行号与 `/dev/null` 头。
  - `XLuaBase.cs`/`XLuaEnv.cs`/`LuaAppDomain.cs`/`LuaMonoAppDomain.cs`/`LuaIl2CppAppDomain.cs` 移除 `LuaBase` 构造对 `ActiveDomainId` 的污染并改为 `Interlocked.Exchange`、维护 `s_liveEnvs` 支持多 `LuaEnv` 乱序 `Dispose`、在全部 `Reset` 入口统一触发 `XLua.LuaEnv.OnDomainReset()` 刷新实例与自定义加载器链、`ShutdownForXLua`/`ShutdownState` 在 `finally` 中于 `lua_close` 后清零 `ActiveDomainId`、`CreateEnv` 异常自动回滚；`XLuaCompatRuntimeMono.cs` 修正 `TableSetLongByString`/`TableTryGetLongByString` 支持 Lua 5.1 装箱 `Int64`。
  - `InstallFingerprint.cs`/`LocalInstaller.cs`/`ZLuaConfWriter.cs`/`LuaVersionUtil.cs`/`BatchCommands.cs`/`DelegateBridgeCodgen.cs`/`StrippedAotAssemblyDir.cs`/`CommonPaths.cs`/`BuiltinScripts.cs`/`EmmyLuaDebugger.cs` 将 `enableInlineMathStructs`/`enableNativeJit` 纳入安装指纹并同步刷新 `zlua_vm_config.h`、统一规范化 `luaVersionId` 别名、用 `allDefaultMarshal` 门控委托桥接快路径并收紧 `IsInlineVec3CandidateType`、修复 HybridCLR 禁用后的目录覆盖与 DLL 拷贝失败误判、改用 `PackageInfo.FindForAssembly` 动态解析包根目录。
- **同步更新 [`CODE-REVIEW.md`](CODE-REVIEW.md)**：标记第二轮 Part A（38/38）与 Part B（8/8）共 46/46 项审核缺陷全部修复，并附完整 7 配置跨平台 Lump 编译、12 项真机 `ZLuaVM` + Native JIT 回归、ARM64/SysV/Apple W^X 验证、47 文件 IL2CPP C++ 双配置编译、Unity 4 程序集构建及 Mono 5 版本 × 24 项回归（120/120）验证矩阵。

### `ZLuaVM` 独立 C++ 虚拟机与四步极限性能优化（Step 1–4：纯 AOT 7.96× / Native JIT 61.55×）
- **Step 1 — 独立离线 C++ 虚拟机 `ZLuaVM`、零开销 C++ EH、64 槽固定 `TString*` 键缓存与事件快路径**：
  - 新增 `ZLua~/zlua-vm/`（34 个核心 `.cpp` + 27 个 `.h`/`.hpp` + `zlua_vm_config.h`），完全取代脆弱的 1,452 行文本 `.patch`；`lua.h`/`lauxlib.h`/`lualib.h`/`zlua_fastmt.h` 保持 `extern "C"` 标准 C API ABI 100% 兼容，并在 `Editor/Settings.cs`、`LocalInstaller.cs`、`LuaVersionUtil.cs`、`LuaSourceCache.cs`、`EngineVersionUtil.cs`、`ZLuaConfWriter.cs` 中注册 `luaVersionId = "zluavm"`（支持一键切换回标准 Lua 5.1–5.5 / LuaJIT）与 `enableInlineMathStructs` / `enableNativeJit` 开关；iOS/tvOS/visionOS/WebGL/主机通过编译期硬门控强制 `ZLUA_VM_NATIVE_JIT = 0`。
  - `ldo.cpp` 启用 C++ zero-cost EH（仅捕获 `struct lua_longjmp*`，绝不吞掉 `Il2CppExceptionWrapper`），消除非抛异常路径上的 `setjmp` 寄存器保存开销。
  - 新增 64 槽 GC 安全固定 `Il2CppString* -> TString*` 键缓存（`XLuaCompatInternalCalls.cpp` + `zlua_fast_intern_shortstr` / `zlua_fast_tbl_*_ts`，跨 `domainId` 自动失效）及 `zlua_fast_call_event` 事件直调快路径（`DelegateMarshal::TryGetCachedDelegateFromTValue` 直接缓存强类型 `WeakReference.get_Target`）。
- **Step 2 — 字节码内联缓存（IC）、Table Shape 版本控制、自动属性/`List<T>`/`SZARRAY`/Call IC 与 Computed-Goto**：
  - 新增 `ZLua~/zlua-vm/zlua_ic.h`（`ZLuaICSlot`、`ZLuaRuntimeLayout`、`Proto::zlua_ic[]`、`Table::zlua_shape_ver` 与 `global_State::zlua_ic_epoch`）；`ltable.cpp` 在 `setnodevector` 与 `luaH_newkey`（Brent 哈希节点迁移）同步递增 `zlua_shape_ver`，在 `luaH_free`/`lua_setmetatable`/`zlua_mt_unseal`/`ObjectRegistry::ReleaseObject`/`EnablePrivateAccessible` 递增全局 `zlua_ic_epoch`。
  - `lvm.cpp` 保持 100% 无析构函数零 EH 惩罚热循环，在 `OP_GETTABUP`/`OP_GETTABLE`/`OP_SETTABUP`/`OP_SETTABLE`/`OP_SELF`/`OP_CALL` 全线接入共享 IC 快路径（并修复 `A == B` 寄存器覆写时的 IC 填充问题），Clang/GCC 平台自动启用 computed-goto 分发。
  - `FastMetatable.cpp` 新增 Roslyn `<PropName>k__BackingField` 自动属性直通、`System.Collections.Generic.List<T>` 直读 `_items`/`_size`/`_version` 索引器 IC、`SZARRAY` 内联越界检查、以及 `OP_CALL` 1-hop 异常安全直调 IC（含 `InstRef_Str_RetI4` 与 `Event`）。
- **Step 3 — 16 字节零膨胀非 GC 内联 `TValue` `Vec2`/`Vec3` 数学加速**：
  - `lobject.h`/`lstate.h`/`lapi.cpp`/`ltm.cpp`/`ltable.cpp`/`lvm.cpp`/`zlua_fastmt.cpp` 复用 64 位 `TValue` 尾部 4 字节填充位存放 `float z_`（`sizeof(TValue)` 严格保持 16 字节不变），引入非 GC 标签 `LUA_TZVEC3_TAG`/`LUA_TZVEC2_TAG`（`type(v) == "userdata"`、`BIT_ISCOLLECTABLE == 0`，零 Lua `Udata` 分配、零 `luaC_checkGC`）。
  - `StructMarshal.cpp` 自动识别 2/3-float 公开顺序 Blittable 结构体（支持 `UnityEngine.Vector2/3` 及任意自定义 `Vec2/Vec3`），注册期双样本实测校验 `op_Addition`/`op_Subtraction`/`op_UnaryNegation`/构造器纯分量语义后解锁 `OP_ADD`/`OP_SUB`/`OP_UNM`、`.x/.y/.z` 内联读写与零调用构造；全量运行时兼容点（`MarshalMeta`、`ObjectMarshal`、`InstanceTarget`、`TypeRegistryCommon`、`XLuaCompatLib`、`XLuaCompatInternalCalls`）透明支持装箱、回退与 `tostring`/`xlua.*`。
  - `DelegateBridgeCodgen.cs` 与 `zlua_fast_pcall_prim` 扩展 `ZLuaFastVal` 支持 3-float 内联结构体参数与返回值（配合 `MarshalMetaInfo::luaInlineVecTag` O(1) 缓存），将 `Func<Vec3, Vec3>` 压至 0 分配。
- **Step 4 — 嵌入式零依赖 W^X Native JIT（Windows x86-64 + macOS Apple Silicon/Intel + Linux x86-64/ARM64 + Android ARM64）与精确 Deopt**：
  - 新增 `ZLua~/zlua-vm/jit/`（`zlua_jit.h`、`zlua_jit_ir.h`、`zlua_jit.cpp`、`zlua_jit_x64.cpp`、`zlua_jit_arm64.cpp`），纯 C++17 无任何外部或 STL 宏冲突依赖（37 文件 lump 实测 0 错误），严格 W^X 内存池：
    - **Windows x86-64**：`VirtualAlloc(RW)` -> `VirtualProtect(RX)` + `FlushInstructionCache`（Win64 ABI）；
    - **macOS Apple Silicon (ARM64)**：`mmap(PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS|MAP_JIT)` + 线程级硬件 W^X `pthread_jit_write_protect_np(0/1)` + `sys_icache_invalidate`（不调用 `mprotect`；Hardened Runtime 未授 `com.apple.security.cs.allow-jit` 时 `mmap` 失败自动静默回退 Layer 1 解释器）；
    - **macOS Intel / Universal (`x86_64`) & Linux (`x86_64`)**：`zlua_jit_x64.cpp` 完整支持 **System V AMD64 ABI**（6 GPR 序言/尾声无 XMM 保存开销，无外调叶循环可固定 `R15/RBP/RSI/RDI` + `XMM6..13`，含 C# 跳板外调循环严格仅固定被调者保存 `R15/RBP` 并将 `XMM`/额外槽放于 16B 对齐栈槽，全 7 个跳板按 `RDI/RSI/RDX/RCX/R8/R9 + [RSP+0]` 传参，`EmitDirectCX64` 切换 `RDI/RSI`）；macOS x86-64 使用 `MAP_JIT` + `mprotect(RW/RX)` + `sys_icache_invalidate`（兼容原生 Intel 与 Rosetta 2，含旧版无 `MAP_JIT` 回退）；
    - **Android / Linux ARM64**：`mmap(RW)` -> `mprotect(RX)` + `__builtin___clear_cache`（AAPCS64 + NEON 4S，绝不触碰平台保留寄存器 `X18`，外调循环不跨 `BLR` 固定 `Q8..Q15` 高 64 位）。
  - 基于解释器采集的 `Proto::zlua_ic[]` 类型反馈编译热点 `OP_FORLOOP` 循环（OSR）与热点纯数值/`Vec3` C#→Lua 委托原生 C ABI 入口（`Proto::zlua_jit_native_c`），支持循环不变守卫提升（LICM）、未装箱 GPR/XMM/NEON 4S 寄存器分配、真实每轮读写/越界检查/`int32` 溢出检查、以及经 C++ `.pdata`/unwind 异常安全跳板调用 IL2CPP 方法；任意守卫失败、调试钩子挂载、`xlua.release`、动态上值变更或 C# 异常均精确回写实时寄存器并 Deopt 回解释器对应字节码 PC。
  - 跨平台验证：宿主机 ARMv8-A 编码单元测试（4/4）、System V AMD64 ABI 字节级与 7 跳板寄存器分配测试（4/4）、Win64 真机 JIT 执行测试、macOS Apple Silicon / macOS Intel / Linux x86-64 / iOS 硬门控模拟编译与 W^X 系统调用序列校验、以及 37 文件 `ZLuaVM` 跨目标 Lump 编译全部 0 错误通过。

#### Unity 2022.3.60f1 IL2CPP Release 实机 23 项基准对比（vs 满配 GenWrap xLua，全项 0.0 B GC）
| # | 基准场景 | xLua (GenWrap) | 改造前 ZXLua | `ZLuaVM` 纯 AOT (iOS, `JIT=0`) | `ZLuaVM` Native JIT (PC, `JIT=1`) |
|---|---|---:|---:|---:|---:|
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
| 16 | Lua→C# `Dict<string,int>` Indexer Get | 124.3 ns | 42.5 ns (2.9×) | 33.4 ns (3.7×) | **25.4 ns (4.9×)** |
| 17 | Lua→C# Event Add+Remove (`'+'/'-'`) | 553.2 ns | 181.7 ns (3.0×) | 167.7 ns (3.3×) | **113.8 ns (4.9×)** |
| 18 | Lua `CS.Bench.BenchTarget.StaticInt` | 50.1 ns | 22.0 ns (2.3×) | 13.4 ns (3.7×) | **0.2 ns (250.5×)** |
| 19 | C#→Lua Delegate `Func<int,int,int>` | 29.0 ns | 20.7 ns (1.4×) | 19.1 ns (1.5×) | **6.0 ns (4.8×)** |
| 20 | C#→Lua Delegate `Func<Vec3,Vec3>` | 93.6 ns | 62.0 ns (1.5×) | 20.2 ns (4.6×) | **8.2 ns (11.4×)** |
| 21 | C#→Lua `LuaTable.Get<int>` | 188.7 ns | 17.8 ns (10.6×) | 9.4 ns (20.1×) | **9.8 ns (19.3×)** |
| 22 | C#→Lua `LuaTable.Set<int>` | 170.3 ns | 17.0 ns (10.0×) | 8.9 ns (19.1×) | **9.4 ns (18.1×)** |
| 23 | C#→Lua `LuaFunction.Func<int,int,int>` | 172.5 ns | 25.1 ns (6.9×) | 26.2 ns (6.6×) | **13.5 ns (12.8×)** |
| — | **23 项几何平均加速比（全项 0.0 B GC）** | **1.00×** | **3.92×** | **7.96×** | **61.55×** |

> 同步实机验证：全部 4 个 Unity C# 程序集 0 错误；Mono 23/23 兼容测试 × 5 Lua 版本（`DEFAULT`/`5.5`/`5.4`/`5.3`/`5.1`）全过；`ZLuaVM` 37 文件单文件与 Lump 编译（`NATIVE_JIT=1` 与 iOS `NATIVE_JIT=0`）0 错误；IL2CPP 双模式实机通过全部 6 项 JIT 精确数值与 Deopt 测试（`exact=true oob=true rel=true dyn=true exc=true ovf=true`）及全部边缘用例（`csEdge=True`）。

### Batch 3 & Batch 4 审核缺陷修复与全量验证（全部 109/109 审核问题清零）
- **数值边界、GC 写屏障、`Nullable<T>` 与重载解析加固（`B-H1`, `B-H2`, `B-H5`, `B-M3`, `B-M4`, `A-L5`）**：
  - 双后端 `LuaCompatible.h` / `PrimitiveMarshal.{h,cs}` 统一校验非整浮点、`NaN`/`Inf` 与整数范围溢出，限定 `luaL_tolstring` polyfill 仅用于 Lua `< 502` 或 LuaJIT。
  - IL2CPP `ArrayMarshal.cpp` 与 `StructMarshal.cpp` 补全逐元素/字段 GC 写屏障，移除循环内 `alloca` 栈溢出风险（大结构体/数组切换堆缓冲），拒写 `readonly` 字段并避免重复虚 setter 调用；修复 `Nullable<T>` 构造、`MethodOverloadResolver` 非 opaque 实参误抢占 `byref` 重载与 `xlua.get_generic_method` 永久元数据泄漏。
- **Lua 脚本、内置字节数组与自定义加载器修复（`A-H13`, `A-H16`, `A-M5`, `A-M12`, `B-H10`, `B-L6`, `B-L7`）**：
  - `xluacompat.lua` 修复 `xlua.util.state`/`async_to_sync`/`coroutine_call`/`setfenv`/`getfenv`，为 Lua 5.1 补充 `__pairs` polyfill，解除 `CS.*` 永久负缓存，并支持 `typeof("alias")` 与点分嵌套类解析；`globals.lua` 捕获 `debug.traceback`/`tostring` 不可变上值并保底回退；`zlualib.lua` 补齐 `zlua.signature`。
  - `BuiltinScriptsCodegen.cs` 与 `BuiltinScripts.inc` 升级为 `unsigned char[]` 字节数组避免 MSVC C2026 字符串字面量上限；`LuaModuleSource` 贯通双端模块加载器保留 `CustomLoader` 修改后的 `ref filepath` chunkName 并支持 0 字节脚本文件。
- **Editor CppCodeGen、Installer 与 BuildProcessors 全量加固（`B-H8`–`B-H13`, `B-M7`–`B-M10`, `B-L1`–`B-L4`）**：
  - `MarshalMetaUtil`/`MethodBridge` 修复从参数类型读取 `[LuaMarshalAs]` 与 XML `MarshalAs` 查表；规范化指针签名（`IntPtr`/`UIntPtr`），修复空 struct 1 字节占位与 `Explicit` 布局 ABI；`CompositeSpecializedCodegen` 使用 UTF-8 3 位八进制转义；消除 `AotMethodAnalyzer` 并行 `dnlib` 竞态并每次生成清理静态缓存。
  - 修复 HybridCLR 裁剪 DLL 先清后镜与 `HybridCLRIntegration.Enabled` 配置检查、`MarkAsInstalled` 完整指纹、`PatchApplier`/`LuaSourceCache` 并发管道排空与原子下载、Xcode 处理器 `visionOS` 与动态 `.xcodeproj` 路径、macOS `NEW_IL2CPP_PATH`、`DirectoryUtil.RemoveDir` 错误处理与长路径、`CheckGenerateAll` 漏检 `AliasBindings`、`MsvcStdextWorkaround` 还原 `_CL_`、`LinkXmlProcess` 目标过滤及 `LocalInstaller` 精确宏替换。
- **Mono 与 IL2CPP 跨端一致性及剩余 High/Medium/Low 全清（`A-H7`–`A-H10`, `A-H17`, `A-M12`, `A-M13`, `B-H4`–`B-H6`, `B-H14`–`B-H19`, `B-L5`, `B-L8`, `B-M11`, `B-M12`）**：
  - `LuaDll.cs`/`LuaDllExtension.cs` 全面切换显式 UTF-8 封送并修复 32 位 `ptrdiff_t` `lua_Integer` ABI；`BytesMarshal` 消除空字节数组 `NULL` 指针 UB；`ArrayMarshal.cs` 隔离有界 1D 数组 `T[*]` 避免强转 `T[]`。
  - 双端统一 `XLua.RawObject`/`XLua.Cast.*` 在 Pop 与重载评分阶段解包、`List<T>`/`Dictionary<K,V>` 表转换、`uint64` 在 Lua 5.1（`> 2^53` 精确装箱）与 Lua 5.3+（64 位整型位模式）无损往返，以及静态 `const`/枚举字段不可变（Mono 由 `FieldEmitter` 只读提供，IL2CPP 存于 `__index`/`smt`）。
  - Mono 补齐 `MetaBinding` 接口继承链、`private_accessible` 全非公成员（含私有构造/事件/`{ get; private set; }`）、重载索引器与兄弟泛型构造、`zlua.inflate` ByVal 结构体、安全跨类型 `__eq`、ByVal `__pairs` 与 `out` 参数、IL `sizeof`/`ldfld`/`stfld`/`ldobj`/`stobj` 支持泛型及 `AutoLayout` Blittable 结构体、值类型 `= default` 可选参数、`DelegateInvokerCache` `ref`/`out`/`params`/默认值、指针成员访问、`CSharpToLuaBridgeExpressionBuilder` `Nullable<T>` 与 `ActualTypeUserData`、`ZLuaLib` 边界检查及全回调出口消费 `NestedLuaCallPendingError`。
  - 清理 Mono `DelegateMarshal` 死 `WeakReference` 与 ref 泄漏、`LuaCallbackBoundary.ToLuaError` 保留外层嵌套深度、`LuaCallbackGate` 增加 Linux/macOS `dlopen(RTLD_NOLOAD)` 回退、`LuaArgMatcher` 收紧多维数组/浮点匹配及 `LuaMethod.Dispose` 原子化。
- **IL2CPP 实机验证修复与兼容层零开销热路径优化（`B-L6`, `B-M11`, `A-C7`, `A-C9`）**：
  - `LuaEnv::Initialize()` 将 `luaL_openlibs(g_state)` 提前至 `RegisterGlobals()` 之前，确保 `__zluaErrorHandler` 捕获有效的 `debug.traceback` 与 `tostring`；`TypeRegistryCommon::RegisterStaticLiteralFields` 通过 `lua_rawset` 写入静态元表 `__index`/`smt` 兼顾 O(1) 读取与只读不可变。
  - 新增静态 `LuaAppDomain.ActiveDomainId` 与 `XLuaFunction.ExactTypeCache<T>.Type`，消除 `EnsureNotDisposed()` 虚调/icall 与 `GetType()==typeof(...)` 反射开销，在保持 `A-C7`/`A-C9` 严格安全性的前提下将 Unity 2022.3.60f1 IL2CPP Release 实机基准维持在 23/23 项 **0.0 B GC**（实例字段读 11.2 ns、实例方法 20.7 ns、C#→Lua 委托 20.7 ns、`LuaTable.Get/Set<int>` 17.8 / 17.0 ns、`LuaFunction.Func<int,int,int>` 25.1 ns）。
- **同步更新 [`CODE-REVIEW.md`](CODE-REVIEW.md)**：标记 Part A（51/51）与 Part B（58/58）共计 109/109 审核问题全部修复，并补充全量编译、Mono 5 版本及 Unity IL2CPP 实机验证结果。

### Batch 2 审核缺陷修复（全部 ZLua 原生核心 Critical 缺陷清零）
- **Full Generic Sharing (FGS) 全线 ABI 与 Editor CppCodeGen 修复（`B-C1`, `B-C14`）**：
  - `PropertyBridge.cpp` 启用 `ZLuaHasFullGenericSharingSignature` 判定，`PropertyBridgeTemplates.h` 全部 10 个直接访问器改用 `ZLuaCanDirectCallMethodPointer` 并在 `Property*SetterInvokerRefLike` 修正引用/指针参数为 `{value}`（不再误传栈地址 `{&value}`）。
  - `MethodBridge.cpp` 使用 `ZLuaCanDirectCallMethodPointer` 并拒绝 `byref` 返回进入直调生成桩；`PropertyBridgdeCodegen.cs` 修正 `IsNonArgumentProperty` 改查 `MethodSig.Params.Count`（不再因含 `this` 跳过全部实例属性）并为全部 4 类生成属性桩补充 FGS/HybridCLR `invoker_method` 回退；`MethodBridgeCodegen.cs` 生成桩补齐 `!ZLuaCanDirectCallMethodPointer` 回退并跳过 `byref`/`OpaqueValue` 返回桩。
  - `CodegenCommon.cs` 修复委托返回绑定 `EnsureByObjMetatableRef`（修复 `__call`/`__gc` 失效与 GC 根泄漏）及 `OpaqueValueMarshal::Pop` 改用动态 `{luaValueIndex}`（不再硬编码 `-1`）。
- **`ref`/`OpaqueValue` 返回 UAF 修复、`OpaqueValueMarshal` 类型安全与写屏障（`B-C5`, `B-C11`, `B-H2`）**：
  - `MethodBridge.cpp` 与 `PropertyBridge.cpp` 在返回 `byref`/`OpaqueValue` 结果与 `out` 参数时解引用并按值封送（不再把即将销毁的 `alloca` 栈地址登记进 `s_opaqueParameterDataStack`）；`OpaqueParameterScope` 新增活跃深度校验禁止在作用域外构造悬空句柄。
  - `OpaqueValueMarshal.cpp` 强制 `byref` 参数类型严格不变性（禁止 `ref Derived` → `ref Base`），禁止值类型按位 `memcpy` 伪装为 `Il2CppObject*`/接口，补全 `IL2CPP_TYPE_ARRAY` 多维数组秩与元素类型校验，并在 `SetValueToHandle` 启用 GC 写屏障；`TypedMarshal::PopByType` 新增 `needsWriteBarrier` 支持并贯通写屏障至引用、字符串与含引用结构体。
- **`DelegateMarshal` FGS 委托、空 `Invoke` 防护与引用泄漏修复（`B-C10`, `B-M5`, `A-H12`）**：
  - 移除硬编码 `+24` 字节的 `FgsMethodInfoCopy` 越界拷贝，仅按 `sizeof(MethodInfo)` 安全复制并替换 `invoker_method`；FGS 委托拥有 IL2CPP unresolved stub 时不再强调 `DelegateBridge::Resolve` 报错。
  - 修复 `FullGenericSharingReflectionInvoke` 对 `byref`/`out` 参数（`OpaqueValueMarshal::Push`）、`UnpackedValues` 实参/返回槽数与 `lua_checkstack` 的处理；`DelegateMarshal::Pop` 补 RAII 守卫防止异常泄漏 `funcRef`；`DelegateBridge` 与 `DelegateMarshal` 拒绝抽象/开放泛型/`MulticastDelegate` 类型。
- **IL2CPP 异常边界、多维/有界数组与核心运行时加固（`B-C3`, `B-C4`, `B-H3`, `B-H4`, `B-H6`, `B-H13`, `B-M2`, `B-M4`, `B-M5`, `B-M6`）**：
  - 补全 `TypeRegistryCommon.cpp`、`TypeRegistryArray.cpp`、`LuaEnv.cpp`（`ZLuaPrint`）全部 `lua_CFunction` 的 `ZLUA_TRY_BEGIN/END` 边界，清空全 C++ 运行时 `ZLUA_TRY_BEGIN` 内所有原生 `luaL_error`/`luaL_check*`/`lua_call`（消除 C++ `longjmp` UB 与 `StructPayloadCallScope` 泄漏），并将 `LuaException::Throw*` 标为 `NORETURN`。
  - `TypeRegistryArray.cpp` 实现多维数组逐维上下界校验与 1D 有界数组 `T[*]` 下界偏移换算；`ZLuaLib.cpp` 使用 `Class::GetBoundedArrayClass` 构造有界数组、`std::vector` 解除 32 泛型参限制并拦截 `ZLuaBox` 对 `void`/开放泛型/`Span<T>` 的非法装箱；`TypeRegistryCommon.cpp` 限制 FastMetatable kind 3 仅用于 0 基 `SZARRAY`，委托调用支持可选默认参数与 `params`，静态字段补 `.cctor`/`[ThreadStatic]`/`readonly` 检查。
  - 移除 `AssemblyRegistry.cpp:30` 冗余 `#include "lua/lauxlib.h"`；`LuaEnv::Initialize` 失败自动回滚 `Shutdown()`；`LuaGlobalRefs::FindModuleFunctionRef` 与 `LuaInternalCalls` 补受保护字段查找与 RAII `ownedRef` 守卫。
- **Mono 核心 Critical 缺陷全部修复（`B-C15`, `B-C16`, `B-C17`, `B-C7`, `B-C8`, `B-H18`, `A-M8`）**：
  - `ByValInstanceOps.cs` 与 `PointerMethodInvoker.cs` 修正 `Nullable<T>` 参数 IL 发射直接使用 `unbox.any Nullable<T>`（消除非法 IL 与空值崩溃）。
  - `LuaEnv.cs` 调整 `Dispose()` 顺序为先 `lua_close` 再清理 `ClosurePin`/注册表（确保关闭期 `__gc` 回调不跳转至已释放委托），`~LuaEnv()` 终结器线程不再抛出跨线程异常；`ClosurePin.TryGetMethodTag` 校验 `s_tagHandlePtrs` 归属后再调用 `GCHandle.FromIntPtr`。
  - `StructOpaqueScope.cs` 改用 46 位（64 位下 30 位代数 + 16 位槽位，兼容 LuaJIT 47 位上限）与 31 位（32 位平台零溢出）句柄编码。
  - Mono `UserDataHeader` 增加 `'Z','L'` 魔数校验，`ObjectRegistry.cs` 改用 C# freelist + 身份守卫管理弱值缓存表（消除弱表 `luaL_ref` 环路损坏），先绑元表再注册强引用槽位，`CastInPlace` 拒绝 `Nullable<T>`，`PopThis` 严检 `LuaDataType.UserData` 与有效性；`XLuaCompatLib.Cast` 对同类型 ByVal 结构体保留原值不误装箱。

### Batch 1 审核缺陷修复（全部 ZXLua 二开 Critical + 核心 VM / Runtime 内存与 ABI 安全）
- **Mono 默认宏对齐与回调安全（`B-C18`, `B-C19`, `A-C10`）**：
  - 统一 `LuaDll.cs`、`LuaConsts.cs`、`EmmyLuaDebugger.cs`、`LuaDllExtension.cs`、`LuaCallbackGate.cs` 与 `XLuaCompatRuntimeMono.cs` 的 `#else` 默认版本分支为 Lua 5.5（`ZLUA_MONO_LUA55` / `ZLUA_MONO_LUA54_OR_NEWER`），修复未定义 `ZLUA_LUA_*` 宏时 `EntryPointNotFoundException` 启动崩溃。
  - 新增托管安全 `LuaDllExtension.CheckString`，替换 `XLuaCompatLib.cs` 与 `AssemblyRegistry.cs` 中 5 处原生 `luaL_checkstring`；`TypeRegistry.GetTypeFromTypeTable` 改为 `lua_rawget`。
- **兼容层生命周期、`LuaBase`、`LuaTable` 与 `LuaFunction` 加固（`A-C7`, `A-C8`, `A-C9`, `A-C10`, `A-C13`, `A-C14`, `A-H11`, `A-H12`, `A-H13`, `A-H14`, `A-H15`, `A-H16`, `A-M1`, `A-M2`, `A-M3`, `A-M4`, `A-M11`, `A-M12`, `A-M13`, `A-M14`, `A-L1`, `A-L2`, `A-L3`, `A-L4`）**：
  - `LuaAppDomain::IsInitialized()` 区分原生预创建状态与托管宿主所有权（`s_hostInitialized`），修复 IL2CPP 首个 `new XLua.LuaEnv()` 跳过帧泵和状态关闭。
  - `IXLuaCompatRuntime` 与 `LuaBase` 引入 `domainId` 校验和缓存哈希，防止跨 `Reset`/重建误释放存活引用，并保持 `Dispose` 后 `Equals`/`GetHashCode` 契约稳定。
  - `XLuaEnv` 链式保留并按缓存委托恢复已有 `ModuleLoader`，支持 `LuaAppDomain.Reset` 刷新，拒绝抽象 `MulticastDelegate`，支持 0 字节 chunk 加载，并在 Lua 5.5 下切换至 `collectgarbage("param", "pause"/"stepmul", data)` 调参接口。
  - `XLuaFunction` 全部 9 处委托缓存改为精确类型比较（`.GetType() == typeof(...)`），IL2CPP 缺失闭合委托桥接时缓存哨兵并自动回退 `InvokeFallback`，统一包装 `XLua.LuaException`，`FastDelegateEligibility` 排除 `decimal` 与嵌套集合 POCO。
  - `XLuaTable` 与双端表访问路径拦截 `null`/`NaN` 键，非 raw 表访问进入受保护 Lua 调用并转换 `XLua.LuaException`，raw-only 快路径消除带 `__index` 表的双次触发，`ForEach` 同步过滤键值类型并补 IL2CPP RAII 引用守卫，`CastToType` 拒原生/枚举/抽象类型并释放嵌套表及使用 `InvariantCulture`，`XLuaCompatFastHooks` 收敛为 `internal`。
  - `SetChunkEnv` / `LuaFunction.SetEnv` 在找不到 `_ENV` 时不再覆写捕获数据，Lua 5.2+ 使用 `lua_upvaluejoin` 独立化 `_ENV` 避免污染兄弟闭包；Mono `AddBuiltinLoader` 加 `LuaCallbackBoundary` 异常防护；`HotfixDelegateAttribute` 改为 `public`，`SignatureLoader` 支持动态 RSA 密钥长度与 `IDisposable`。
- **IL2CPP Runtime 内存安全、封送与元表修复（`A-C2`, `A-C3`, `A-C4`, `A-C5`, `A-C11`, `A-C12`, `A-H1`, `A-H2`, `A-H5`, `A-H6`, `A-H7`, `A-H8`, `A-H9`, `A-H10`, `A-M5`, `A-M6`, `A-M7`, `A-M8`, `A-M9`, `A-M10`, `A-L5`, `B-C1`, `B-C3`, `B-C6`, `B-C7`, `B-C8`, `B-C9`, `B-C12`, `B-C13`, `B-H2`, `B-H3`, `B-H5`, `B-H6`, `B-H7`, `B-M5`, `B-M6`）**：
  - 引入 3 字节 `UserDataHeader` 魔数（`'Z','L'`）与 `zlua_rawlen` 长度校验，全面防护 `lightuserdata`/外部 userdata 误解引用与 `xlua.release` 后空指针访问；替换 `ObjectRegistry` 弱表 `luaL_ref` 为 C++ freelist + 身份校验，先绑元表再注册 GC Root，`CastInPlace` 拒绝 `Nullable<T>`。
  - `StringMarshal` 补齐短字符串固定根写屏障（`WriteBarrier::GenericStore`）与越界安全的 UTF-16→UTF-8 编码（防孤立高代理越界读）。
  - `XLuaCompatLib` 修复 `xlua.access` 传栈指针写引用字段、`const`/struct/`Nullable<T>` 属性访问、移除 `ZLUA_TRY_BEGIN` 内 `luaL_checkstring`、修复泛型方法实参数量/约束校验与 `GenericMethodFactoryCtx` 内存泄漏、修复 `uint64.*` 强转 UB、`xlua.tofunction` ref 泄漏及 `xlua.metatable_operation` 反密封元表。
  - `LuaException` 重构 `ZLUA_TRY_BEGIN/END` 与 `FastMetatable` 全部 `catch` 路径，在离开 `catch` 与 RAII 作用域后再调用 `lua_error`，消除 Itanium ABI 异常链损坏与 `StructPayloadCallScope` 泄漏；恢复 HybridCLR `ZLuaEnsureInvokable` 并新增 `ZLuaCanDirectCallMethodPointer` 统一校验 FGS/HybridCLR/未解析桩。
  - `FastMetatable`、`MetaBinding`、`MethodBridge`、`PropertyBridge` 与 `FieldBridge` 修复装箱值类型虚调用解箱、事件访问器解箱、`ref T` 返回拒绝、`BlitF` 显式/紧凑布局拒绝、`ExtractRefSelf`/`InstanceTarget` `this` 兼容性校验、`ExtractStringArg` 移入 `try`、静态基类 `.cctor` 初始化与 `readonly` 字段禁写、`Nullable<T>` 默认参数、`EnablePrivateAccessible` 私有构造/重载合并、1-arg 分发 `marshalType` 检查与 `RegisterGenericMethodGroup` 遮蔽字段/属性保护。
  - `ObjectMarshal` 改为 Pop 阶段解包 `XLua.RawObject` 并将泛型 `List<T>`/`Dictionary<K,V>` 表路由至集合填充；`MetadataUtil`/`MarshalMeta`/`TypedMarshal` 修复 `GetParameterToken(-1)` 越界读、`MetadataCache::GetCustomAttributeTypeToken`、`Nullable<T>` `PushByType` 与泛型约束校验。
- **CodeGen 与 Lua 5.1–5.5 全版本 VM 补丁修复（`A-C1`, `A-C6`, `A-H1`, `A-H3`, `A-H4`, `A-M7`, `A-M11`, `A-L6`, `B-C2`, `B-C10`, `B-H13`, `B-M1`）**：
  - `DelegateBridgeCodgen.cs` 无条件发射 `OpaqueParameterScope`，检查共享 `stubName` 非默认 `MarshalAs`，修复 `byref`/`out` 参数与 `UnpackedValues` 槽数计算，并向 `zlua_fast_prepare_call` 传递参数个数与栈溢出保护。
  - `5.3.3.patch` 为 V3 快路径补齐 `LUA_MINSTACK` 栈检查与轻量 C `CallInfo` 重入帧保护、`zlua_fast_push_blittable` 初始化后置 GC 与 `TM_GC` 终结器注册、4 参结构体构造快路径放宽至 `nargs <= 5`、`retTag == 5` 先设 `L->top` 再 `luaC_checkGC`、`zlua_ud_freelist` 复用清零与紧急 GC 排空、`zlua_tbl_lookup_ascii` 短串上限与 `invalidateTMcache`。
  - 同步修复 Lua 5.1–5.5 全部 16 份 VM 补丁中的 `luaV_finishget`/`luaV_gettable`/`zlua_vm_call_*` `StkId`/`key` UAF、Lua 5.1 `luaV_settable` 改只读 `luaH_get`、全版本导出 `zlua_mt_unseal`，并将 iOS `#define system(s)` 限定于 `#if defined(loslib_c)`。

### 文档与代码审计
- 新增全仓库代码审核报告 [`CODE-REVIEW.md`](CODE-REVIEW.md)（及 `.meta`），覆盖全仓库 100% 代码面，按 **Part A：ZXLua 二开修改**（51 项：14 Critical / 17 High / 14 Medium / 6 Low）与 **Part B：ZLua 原生核心**（58 项：19 Critical / 19 High / 12 Medium / 8 Low）分模块整理全部 109 项缺陷、根因、触发场景与分批修复路线图。

---

## [1.2.0-zxlua] - 2026-12-09

### 一、新增：xLua 双端兼容层（Mono + Il2Cpp）

#### 1. C# 侧 `XLua` 命名空间兼容（`Runtime/Common/XLuaCompat/`）
- **`XLua.LuaEnv`**（`XLuaEnv.cs`）：兼容 `Global`、`DoString`（支持 `string`/`byte[]`、UTF-8 BOM 自动剥离、自定义 `env` 表）、`LoadString<T>`、`NewTable`、`AddLoader`（支持返回 `null` 继续回落及 `Resources`/`StreamingAssets` 兜底）、`AddBuildin`、`Alias`、`Tick`/`GC`、`FullGc`/`StopGc`/`RestartGc`/`GcStep`/`GcPause`/`GcStepmul`/`Memroy`/`Memory`、`Dispose`。
- **`XLua.LuaTable`**（`XLuaTable.cs`）：兼容 `Get`/`Set`、`ContainsKey`、`GetInPath`/`SetInPath`、`this[string]`/`this[object]`、`ForEach<TKey,TValue>`、`GetKeys`、`Length`、`SetMetaTable`、`Cast<T>`（支持 `Dictionary<,>`、`List<>`、一维数组、POCO class/struct）。
- **`XLua.LuaFunction`**（`XLuaFunction.cs`）：兼容 `Action`（0–4 参）、`Func`（0–3 参）、`Call`、`Cast<TDelegate>`、`SetEnv`。
- **基础类型与工具**：`XLua.LuaBase`、`XLua.LuaUserData`（`XLuaBase.cs`）、`XLua.LuaException`（`XLuaException.cs`）、`XLua.RawObject` & `XLua.Cast.*`（`XLuaRawObject.cs`）、`XLua.SignatureLoader`（`XLuaSignatureLoader.cs`）、`XLua.*Attribute`（`LuaCallCSharp`、`CSharpCallLua`、`BlackList`、`GCOptimize`、`ReflectionUse`、`DoNotGen`、`AdditionalProperties`、`Hotfix`、`HotfixDelegate`、`MonoPInvokeCallback` 等）与 `LuaTypes`/`LuaGCOptions`/`LuaThreadStatus`/`LuaDLL.lua_CSFunction`（`XLuaAttributes.cs`）。
- **运行时抽象与后端接入**：新增 `Runtime/Common/IXLuaCompatRuntime.cs`，在 `Runtime/Common/LuaAppDomain.cs`、`Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs`、`Runtime/Il2Cpp/LuaIl2CppAppDomain.cs` 与 `ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.{h,cpp}` 中实现双端完整对接；`LuaScriptException` 与 `XLua.LuaException` 统一互操作。

#### 2. Lua 侧兼容（`ZLua~/lualib/xluacompat.lua` + 双端原生支持）
- **动态 `CS.*` 命名空间与全局类型**：支持 `CS.UnityEngine.GameObject`、`CS.GlobalType`、`require 'CS'`、嵌套类型/嵌套枚举、继承静态成员及跨程序集类型查找。
- **泛型与类型系统**：支持 `CS.System.Collections.Generic.List(T)`、`List`1(T)`、`Action(T)`、兄弟泛型类型构造、`xlua.import_generic_type`、`typeof(...)`、`UnderlyingSystemType`。
- **运算符与常用元方法**：在 Mono（`MemberTableEmitter.cs` / `TypeRegistryCommon.cs`）与 Il2Cpp（`TypeRegistryCommon.cpp` / `LuaConsts.h`）统一绑定 `+ - * / % -a == < <=`、位运算（Lua 5.3+）及 `tostring`。
- **值类型 / POCO / 数组 / 索引器 / 枚举 / 委托 / 事件**：
  - 结构体无参默认构造、Lua 表自动转 struct 与 POCO class、ByVal struct 自动装箱传 `object`、`xlua.structclone`。
  - 一维数组 `arr[i]`/`arr[i]=v`/`#arr`、`byte[]` 与 Lua `string` 互通、`List<T>`/`Dictionary<K,V>` `get_Item`/`set_Item` 索引器回落、`IEnumerable` `pairs()` 迭代。
  - 枚举 `__CastFrom(int/string)`。
  - 委托 `+`/`-` 组合与移除、实例/静态事件 `obj:OnEvent('+', fn)` / `('-', fn)` 语法。
- **兼容库与工具函数**：`cast(obj, typeof(IInterface))`（支持原地切换接口视图并返回）、`xlua.private_accessible`、`xlua.access`、`xlua.get_generic_method`、`xlua.metatable_operation`、`xlua.tofunction`、`xlua.release`、`xlua.type`、`xlua.load_assembly`、`uint64.*`、Lua 5.2+ `setfenv`/`getfenv` polyfill、`base(obj)`、内置 `xlua.util` 模块（`async_to_sync`、`coroutine_call`、`cs_generator`、`bind`、`state`、`createdelegate`、`loadpackage`）。
- **构建与裁剪接入**：
  - `Editor/CppCodeGen/BuiltinScriptsCodegen.cs` 与 `ZLua~/zlua-runtime/generated/BuiltinScripts.inc`、`Runtime/Mono/Lvm/BuiltinScripts.cs` 自动嵌入 `xluacompat.lua`。
  - `ZLua~/link.xml` 补充保留 `ZLua.Common`、`ZLua.Il2Cpp`、`System.Collections.IEnumerable`、`System.Delegate`、`System.WeakReference`。
  - `ZLua~/zlua-runtime/lvm/LuaLoader.cpp` 调整模块加载器返回 `nil` 而非直接抛错，支持多 Loader 链式回落。

---

### 二、性能优化：Lua 5.3 VM + Il2Cpp Runtime + CodeGen + C# 兼容层

#### 1. Lua 5.3 VM 深度直通补丁（`ZLua~/patches/lua/lua-5.3/5.3.3.patch`，宏保护 `ZLUA_FASTMT_V2` / `ZLUA_FASTMT_V3`）
- **`luaD_precall` 零 `CallInfo` 方法/重载/构造直通（`ldo.c` + `zlua_fastmt.c`）**：
  - 在无调试钩子（`LUA_MASKCALL | LUA_MASKRET | LUA_MASKLINE == 0`）时，识别已标记的静态方法、实例方法、1 参重载组及值类型构造闭包（`zlua_fast_call_static/instance/overload/struct_ctor`）。
  - 跳过 `CallInfo` 分配/压栈/出栈与 `luaD_poscall`，直接将 Lua 栈参数指针 `const TValue*`（`func + 1`）传入 C++ 直调逻辑，返回值直接写入目标寄存器 `func`。
  - 严格维护重入调用、异常抛出与 GC 根安全：Lua 帧调用前抬升 `L->top = L->ci->top` 保护全部活跃寄存器，分配 `Udata` 先写入 `func[0]` 扎根再触发 `luaC_checkGC`，执行完毕精确按 `nresults` / `LUA_MULTRET` 恢复 `L->top`。
- **密封元表扩展与字段/属性/数组/索引器 VM 内直达（`lvm.c` + `zlua_fastmt.c`）**：
  - `zlua_mt_seal_kind(L, mtIndex, kind)` 扩展密封元表类型：`kind=1` 普通类型、`kind=2` 带 `get_Item`/`set_Item` 索引器类型（如 `List<T>`、`Dictionary<K,V>`，不再退化为慢路径）、`kind=3` 一维数组。
  - `zlua_vm_call_getter` / `zlua_vm_call_setter` 直接调用 `zlua_fast_direct_get` / `zlua_fast_direct_set`，绕过 `luaD_call` 完成基础类型字段、Blittable 结构体字段（`rc=5` 零栈直写目标寄存器）以及 AOT 基础类型属性的读写。
  - `zlua_vm_array_get` / `zlua_vm_array_set` 绕过 `luaD_call` 直接读写 1D 基础类型数组元素；越界/非常规类型自动回落至完整错误路径。
  - `zlua_vm_call_indexer_get` / `zlua_vm_call_indexer_set` 对 `List<int>`/`Dictionary<string,int>` 等直接透传 `(obj, key[, val])` 至 C++ 直调，免 `luaD_call`。
  - `luaV_finishget` 短字符串改用 `luaH_getshortstr`，非 `(` 键跳过签名延迟解析 `idx_tm`，在必须调用 `idx_tm` 且需回落索引器时对 `t`/`key`/`val` 做栈槽保护避免寄存器别名覆写，且对 `kind=2` 索引器类型不再用 `__` 保留前缀截断字典键。
- **小 `Udata` 零 `malloc`/`free` Freelist 池（`lstate.h` / `lstate.c` / `lstring.h` / `lstring.c` / `lgc.c`）**：
  - 在 `global_State` 中为 `len <= 48 B` 的 `Udata`（覆盖 `Vec2/Vec3/Vec4/Quaternion/Color/Rect/Bounds` 与 `ZLuaObjectUserData`）增加状态内回收链表（上限 512 块），`luaS_newudata` 与 `freeobj` 3 指令复用内存块；同步维护 `totalbytes` 与 `GCdebt` 精确记账，在 `close_state` 全部释放，零内存泄漏。
- **零栈/零 API 专用 VM 辅助函数（`zlua_fastmt.h` / `zlua_fastmt.c`）**：
  - `zlua_fast_pop_i32/i64/f64`：单次 `index2addr` 严格基础类型弹出。
  - `zlua_fast_alloc_blittable`：合并 `luaS_newudata` + 注册表直接查元表 + `luaC_objbarrier` 为单次调用。
  - `zlua_fast_tbl_get/set_i32/i64/f64/bool`：零 Lua 栈操作直接通过 `G(L)->l_registry` 与 `luaH_getshortstr` 读写表字段（新键或含元表未命中时自动回落完整 `lua_getfield`/`lua_setfield`）。
  - `zlua_fast_pcall_prim` & `zlua_fast_prepare_call`：将 C#→Lua 委托调用的 8 次 Lua C API 调用压缩为单次 VM 内部受保护调用。
  - `zlua_fast_delegate_cache_get`：零栈操作直接完成 `reg[cacheRef][func][delegateClass]` 三级查表。

#### 2. Il2Cpp C++ Runtime 优化（`ZLua~/zlua-runtime/`）
- **绑定期预计算快路径元数据**（`MarshalDefs.h`、`MetaBinding.h/.cpp`、`FastMetatable.h/.cpp`、`TypeRegistryCommon.cpp`、`TypeRegistryValueType.cpp`）：
  - 在 `FastMemberCtx` 预计算 `FastDirectKind`、字段偏移、静态字段地址与 AOT 属性 `methodPointer`；首次访问 Blittable 结构体字段时由完整 C 帧安全缓存 `directStructMtRef`。
  - 在 `MethodMarshalCtx` 预计算 `minLuaArity` 与 `FastCallSig`（覆盖常用基础类型、对象、字符串以及经过严格字段布局校验、跨 Windows x64 / ARM64 AAPCS64 / SysV ABI 一致的 `BlitF2/F3/F4` 结构体签名），虚方法自动解析 `GetVirtualMethod`，HybridCLR 解释方法自动无缝回落。
  - 在 `TypeBinding` 缓存 `byValMetatableRef` 与唯一 2/3/4 浮点结构体构造信息 `fastStructCtor*`，并在 `MethodGroup` 预计算 1 参严格无歧义重载槽（`fastNumMethod`/`fastStrMethod`/`fastBoolMethod`）。
- **高频调用边界全面内联**：
  - `StructRegistry.h/.cpp`：内联 `g_callDepth` / `g_hasRetired` 计数，仅在存在待回收节点时走慢路径 `DrainRetiredSlow()`。
  - `OpaqueValueMarshal.h/.cpp`：内联 `OpaqueParameterScope` 构造/析构快路径。
  - `LuaEnv.h/.cpp`：内联 `thread_local` 主线程检查、`GetStateForInvoke()` 与 `g_errorHandlerRef`。
  - `LuaUtil.h/.cpp`：内联 `PushRef()` 与 `PCall()`，新增 `ThrowPCallErrorAndPop()`。
  - `PrimitiveMarshal.h/.cpp`：内联全部 `Pop*` 基础类型弹出，并接入 `zlua_fast_pop_i32/i64/f64`。
  - `StructMarshal.h/.cpp`：内联 `PushBlittableFast`（接入 `zlua_fast_alloc_blittable`）与 `GetByValHeader`，`PopValue` 优先检查 `ByValUserDataHeader`。
  - `ObjectMarshal.cpp` & `MetadataUtil.cpp`：单次 `lua_touserdata` + `obj->klass == klass` 精确匹配快路径，优化 `IsXLuaBaseObject`/`IsXLuaRawObject` 判定。
  - `MethodBridge.h/.cpp`：新增 `InvokeLua2CsStaticFast` 与 `InvokeLua2CsChecked`。
- **字符串零 GC 缓存与事件直调**：
  - `StringMarshal.h/.cpp`：新增 256 槽 `AllocateFixed` GC 固定根短 ASCII 自校验缓存（`len <= 32`，`memcmp` 防地址复用），并提供 `PopFromRawUtf8` 直接复用 Lua `TString->hash`（`ClearScratch()` 随状态关闭清理）。
  - `DelegateMarshal.cpp` & `MetaBinding.cpp`：`TryGetCachedDelegate` 结合 `zlua_fast_delegate_cache_get` 与 AOT `WeakReference.get_Target` `methodPointer` 直调；`InvokeEventAccessor` 直接调用 AOT 事件 `add_`/`remove_` `methodPointer`（替代 `il2cpp::vm::Runtime::Invoke`）。
- **兼容层 InternalCall 优化**（`XLuaCompatInternalCalls.cpp`）：内联 `RequireActiveState()`，接入 `zlua_fast_tbl_get/set_*` 零栈表读写，回落路径消除多余 `LuaStackGuard`。

#### 3. C++ 桥接代码生成优化（`Editor/CppCodeGen/DelegateBridgeCodgen.cs`）
- 对 `<= 4` 参的纯原始类型 C#→Lua 委托生成 `#if defined(ZLUA_FASTMT_V3)` 快路径，直调 `zlua_fast_pcall_prim`（零 `LuaStackGuard`、零逐个 `lua_rawgeti`/`lua_push*`），错误和类型不匹配通过 RAII `_Pop2Guard` 保持栈平衡并回落标准报错。
- 仅当参数包含 `byref` / `TypedReference` 时才生成 `OpaqueParameterScope`（如 `Func<Vec3,Vec3>` 不再产生无用作用域），非原始类型委托改用 `zlua_fast_prepare_call`。

#### 4. C# 兼容层与 Mono 端优化
- **`Runtime/Common/XLuaCompat/XLuaTable.cs` + `Runtime/Il2Cpp/LuaIl2CppAppDomain.cs` + `Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs`**：实现 `int`/`long`/`float`/`double`/`bool`/`string` 零装箱 Get/Set，Il2Cpp 下通过 `XLuaCompatFastHooks` 直接绑定静态 InternalCall 委托，消除 `IXLuaCompatRuntime` 接口虚派发与中间委托包装；`Set<TKey,TValue>` 使用 `key is string` 替代 `typeof(TKey) == typeof(string)`。
- **`Runtime/Common/XLuaCompat/XLuaFunction.cs`**：`Action`/`Func` 缓存强类型委托并优先命中 `_cachedDelegate is ...`，跳过 `FastDelegateEligibility<T>` 静态检查。
- **`Runtime/Mono/Mt/TypeMemberLuaIndexer.cs`**：优化成员查找顺序，热路径减少冗余探测。

---

### 三、实测性能数据（Unity 2022.3.60f1 StandaloneWindows64 Il2Cpp Release，Lua 5.3.5）

| 维度 | 相对满配 GenWrap xLua | 相对 ZXLua 优化前 |
|------|----------------------:|------------------:|
| 胜率 | **23 / 23** | **23 / 23** |
| 综合几何平均加速 | **4.30×** | **2.08×** |
| Lua → C#（18 项） | **4.24×** | **2.16×** |
| C# → Lua（5 项） | **4.54×** | **1.82×** |
| 托管堆 GC 分配 | 全项 **0.0 B/op**（xLua `Dict` 为 7.4 B/op） | `Dict` 从 1.6 B 降至 **0.0 B/op** |

代表性单项成绩（终极版 vs xLua 满配 GenWrap）：
- 实例字段读/写：`10.0 ns` / `9.7 ns`（vs `65.1 ns` / `52.7 ns`，**6.51× / 5.43×**）
- 实例属性读/写：`10.5 ns` / `9.7 ns`（vs `63.1 ns` / `52.0 ns`，**6.01× / 5.36×**）
- 一维数组读写 / `List<int>` 索引读：`13.3 ns` / `11.2 ns`（vs `224.9 ns` / `163.0 ns`，**16.91× / 14.55×**）
- `Dict<string,int>` 索引读：`41.9 ns, 0.0 B GC`（vs `124.3 ns, 7.4 B GC`，**2.97× + 0 GC**）
- 静态方法 / 实例方法 / 重载方法：`19.2 ns` / `23.8 ns` / `19.4 ns`（vs `30.5 ns` / `59.8 ns` / `62.1 ns`，**1.59× / 2.51× / 3.20×**）
- `Vec3` 字段 / 构造 / `+` 运算符 / 传参返回：`48.5` / `55.1` / `50.0` / `50.4 ns`（vs xLua `[GCOptimize]` `184.9` / `172.3` / `231.5` / `120.7 ns`，**2.39×–4.63×**）
- C#→Lua `Func<int,int,int>` / `LuaFunction.Func`：`21.6 ns` / `23.1 ns`（vs `29.0 ns` / `172.5 ns`，**1.34× / 7.47×**）
- C#→Lua `LuaTable.Get<int>` / `Set<int>`：`16.8 ns` / `17.4 ns`（vs `188.7 ns` / `170.3 ns`，**11.23× / 9.79×**）

---

### 四、变更文件清单（相对上游 ZLua v1.2.0）

#### 新增文件（17 个，不含 `.meta` 与本文件）
- **C# 兼容层（Common）**：`Runtime/Common/IXLuaCompatRuntime.cs`、`Runtime/Common/XLuaCompat/XLuaAttributes.cs`、`XLuaBase.cs`、`XLuaEnv.cs`、`XLuaException.cs`、`XLuaFunction.cs`、`XLuaRawObject.cs`、`XLuaSignatureLoader.cs`、`XLuaTable.cs`
- **Mono 兼容后端**：`Runtime/Mono/Lvm/XLuaCompatLib.cs`、`Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs`
- **Il2Cpp 兼容后端与 Lua 脚本**：`ZLua~/lualib/xluacompat.lua`、`ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.{h,cpp}`、`ZLua~/zlua-runtime/lvm/XLuaCompatLib.{h,cpp}`
- **文档**：`XLUA_COMPAT.md`

#### 修改文件（70 个，不含 `.meta`）
- **Editor / CodeGen（2）**：`Editor/CppCodeGen/BuiltinScriptsCodegen.cs`、`DelegateBridgeCodgen.cs`
- **Runtime Common / Il2Cpp（4）**：`Runtime/Common/LuaAppDomain.cs`、`LuaScriptException.cs`、`ZLuaEditorAssemblyInfo.cs`、`Runtime/Il2Cpp/LuaIl2CppAppDomain.cs`
- **Runtime Mono（19）**：`Emit/{ConstructorEmitter,LuaArgMatcher,MemberTableEmitter}.cs`、`Lvm/{BuiltinScripts,LuaConsts,LuaDll,LuaEnv,LuaMonoAppDomain}.cs`、`Marshaling/{ArrayMarshal,DelegateMarshal,ObjectMarshal,ObjectRegistry,StructMarshal,TypedMarshal}.cs`、`Mt/{MetaBinding,TypeMemberLuaIndexer,TypeRegistryArray,TypeRegistryCommon,TypeRegistryValueType}.cs`
- **Lua VM 补丁与配置（3）**：`ZLua~/patches/lua/lua-5.3/5.3.3.patch`、`ZLua~/link.xml`、`ZLua~/zlua-runtime/generated/BuiltinScripts.inc`
- **Il2Cpp C++ Runtime（41）**：
  - `LuaConsts.h`
  - `bridge/MethodBridge.{h,cpp}`
  - `lvm/{LuaAppDomain,LuaEnv}.{h,cpp}`、`lvm/{LuaInternalCalls,LuaLoader}.cpp`
  - `marshal/{ArrayMarshal,MethodOverloadResolver,ObjectMarshal}.cpp`、`marshal/{MarshalDefs,MarshalMeta}.h`、`marshal/{DelegateMarshal,ObjectRegistry,OpaqueValueMarshal,PrimitiveMarshal,StringMarshal,StructMarshal,StructRegistry}.{h,cpp}`
  - `mt/{FastMetatable,MetaBinding,TypeRegistryCommon}.{h,cpp}`、`mt/{TypeRegistryArray,TypeRegistryReference,TypeRegistryValueType}.cpp`
  - `utils/{LuaUtil,MetadataUtil}.{h,cpp}`
- **文档（1）**：`README.md`

---

### 五、回归验证与兼容性说明

- **Unity 2022.3.60f1 Il2Cpp Release 实机验证**：23 项基准 + 边界/异常自检（数组越界报错、参数不匹配报错、字典缺失键含 `__` 前缀键 C# 异常捕获、空对象 `NullReferenceException` 捕获、重载双向分派、`__index` 元表回落、Lua 委托抛错与返回类型不匹配）全部通过。
- **多版本 Lua 兼容性**：所有 VM V2/V3/V4 扩展均受 `#if defined(ZLUA_FASTMT_V2 / V3)` 保护；非 V2/V3 的 MSVC C++ 独立编译检查 20/20 文件 0 错误 0 警告；Unity 6 组 C# 构建（`Common` / `Mono` / `Il2Cpp` / `Editor` / `ZLUA_LUA_5_1` / `ZLUA_USE_LUAJIT`）全部 0 错误通过；Mono 运行时 19 项兼容测试在 Lua 5.3 / 5.4 / 5.5 全部通过（57/57）。
- **HybridCLR & 调试器安全**：遇到 HybridCLR 解释方法、FGS 泛型方法、虚方法重解析失败或开启 Lua 调试钩子时，自动回落到标准调用路径，不牺牲语义正确性。
