# Changelog

本仓库（**ZXLua**）基于上游 [ZLua v1.2.0](https://github.com/focus-creative-games/zlua) 二次开发，核心变更包含两部分：
1. **Editor (Mono) + Player (Il2Cpp) 双端完整的 xLua 兼容层**：让现有 xLua 项目的 C# 与 Lua 代码近乎零改动迁移到 ZLua。
2. **全链路极限性能优化**：贯穿 Lua 5.3 VM 内核补丁、Il2Cpp C++ Runtime、C++ 桥接代码生成与 C# 兼容层，在真实 Unity 2022.3 Il2Cpp Release 环境下实现相对满配 GenWrap xLua **23/23 全胜、综合 4.30× 加速、全项 0.0 B GC**。

---

## [Unreleased] - 2026-12-10

### 文档与代码审计
- 新增全仓库代码审核报告 [`CODE_REVIEW.md`](CODE_REVIEW.md)（及 `.meta`），覆盖全仓库 100% 代码面，按 **Part A：ZXLua 二开修改**（51 项：14 Critical / 17 High / 14 Medium / 6 Low）与 **Part B：ZLua 原生核心**（58 项：19 Critical / 19 High / 12 Medium / 8 Low）分模块整理全部 109 项缺陷、根因、触发场景与分批修复路线图。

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
