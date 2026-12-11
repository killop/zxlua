# ZXLua & ZLua 代码审核报告

## 2026-12-10 第四轮全量深度审核（含第三轮未提交工作区快照）

- **审查基线**：`main` 分支 `7fab645` + 当前工作区全部未提交第三轮修复快照，覆盖 `ZLuaVM` 核心、字节码 IC、内联 `ZVEC`、Native JIT（IR / Deopt / CodePool / x64 / ARM64）、IL2CPP 运行时与封送桥、Mono 运行时与动态 Emit、C# xLua 兼容层、内置 Lua 脚本、22 份 Lua/libil2cpp 补丁及 Editor / CppCodeGen / Installer。
- **修复状态**：**26 / 26 全部修复并验证通过**（Part A `19 / 19 ✅` + Part B `7 / 7 ✅`）。

### 总览统计（按归属区分：ZXLua 二开 vs ZLua 原生核心）

| 模块归属 | Critical（崩溃/UAF/堆破坏/类型混淆） | High（严重失效/内存安全/越界/陈旧产物） | Medium（预算泄漏/语义不一致/边界缺陷） | 合计 | 状态 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Part A：ZXLua 二开**（`ZLuaVM` / IC / 内联 `ZVEC` / Native JIT / 兼容层 / 补丁 / Editor） | **4** | **8** | **7** | **19** | **19 / 19 ✅** |
| **Part B：ZLua 原生核心**（IL2CPP 运行时与封送 / Mono 运行时与 Emit） | **2** | **3** | **2** | **7** | **7 / 7 ✅** |
| **第四轮总计** | **6** | **11** | **9** | **26** | **26 / 26 ✅** |

---

### Part A：ZXLua 二开问题清单（19 项，全部已修复 ✅）

#### R4-A-Critical（4 项 ✅）

1. **R4-A-C1 ✅ · `MethodBridge::DefaultInvokeLuaMethod<true>` 对所有 `out` 参数误按 `void**` 解引用（IL2CPP 下段错误 / 堆破坏）**
   - **位置**：[MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L91-L130) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L1330-L1354) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L729-L743)
   - **根因**：`CreateOutParamMeta` 保留 `paramMeta->type = byrefType`（`byref == 1`）、`size = sizeof(T)`、`stackSlots = 0`，但 `MethodBridge::DefaultInvokeLuaMethod<true>` 为 `out` 参数分配 `alloca(paramMeta->size)` 存放直接值 `T`，随后调用 `PushLuaMethodResultSlot` 误因 `meta->type->byref` 执行 `void* referredAddr = *(void**)storage;` 解引用值本身（并绕过 `out` 结构体的 `[LuaMarshalAs(Table/UnpackedValues)]`）。
   - **已落地修复**：拆分独立 `PushLuaOutParamSlot` 供 `out` 参数使用，直接按值调用 `paramMeta->cs2luaWriter`（若为 `OpaqueValue` 则剥离 `byref` 后按值 `TypedMarshal::PushByType`），仅保留 `PushLuaMethodResultSlot` 的 `*(void**)storage` 用于 `byref` 返回值。

2. **R4-A-C2 ✅ · `zlua_jit_exec_or_compile_loop` 在 `consecDeopts >= 16` 时无活跃嵌套保护即 `delete meta`（递归 JIT 循环堆 UAF / Double-Free）**
   - **位置**：[zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L2194-L2229)
   - **根因**：`hasExternalCalls == true` 的 JIT 循环经回调递归重入同一 `Proto*` 时，外层帧仍持有局部变量 `meta`。若内层命中 `++meta->consecDeopts >= 16u`，未检查 `G(L)->zlua_in_jit_loop == 0` 即释放 `meta`，外层返回后造成 UAF / 二次 `delete`。
   - **已落地修复**：在进入 `JitLoopExecGuard` 前缓存 `hasExt` 与 `entryFn`；返回后校验 `p->zlua_jit_code == meta`；命中 `consecDeopts >= 16u` 时仅当 `G(L)->zlua_in_jit_loop == 0` 才回收代码并 `delete meta`，否则仅标记 `p->zlua_jit_state = ZLUA_JIT_STATE_FAILED` 延迟至外层退出或 `Proto` 销毁时释放。

3. **R4-A-C3 ✅ · `TypeRegistryArray::CreateTypeTable` 密封后写 `__len` 触发自动反密封，致全部 `T[]` 丧失 FastMT kind 3 / 数组 IC / JIT 数组快路径**
   - **位置**：[TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L331-L348) · [TypeRegistryCommon.h](ZLua~/zlua-runtime/mt/TypeRegistryCommon.h#L48-L49) · [TypeRegistryCommon.cpp](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L655-L675)
   - **根因**：`AttachArrayInstanceMetatable` 先以 `kind = 3` 密封元表，随后 `CreateTypeTable` 又写入 `__len` 立刻触发 `zlua_unseal_mt_table` 清空 `zlua_mt_kind`/`zlua_index`/`zlua_newindex`；同时带索引器或数组类型在 `AttachFastInstanceIndexTables` 中先以 `kind = 1` 密封、再写 `rawseti(1/2)` 反密封、最后重封，无谓递增 `zlua_ic_epoch`。
   - **已落地修复**：将 `arrayLen` 参数传入 `AttachArrayInstanceMetatable` 并在密封前写入 `__len`；为 `AttachFastInstanceIndexTables` 增加 `bool sealNow = true` 参数，索引器与一维数组元表全部先写完 `rawseti(1/2)` 后统一仅密封一次。

4. **R4-A-C4 ✅ · `SZARRAY_*`、`OBJ_FIELD_*`、`ZLUA_IC_CALL_INST_OBJ_R4` IC 与 JIT 缺失运行期 `obj->klass` / `arg0->klass` 校验（换元表类型混淆 / 任意堆读写）**
   - **位置**：[zlua_ic.h](ZLua~/zlua-vm/zlua_ic.h#L70-L89) · [FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1914-L2320) · [lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L97-L120) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L713-L865)
   - **根因**：`SZARRAY_*` 与 `OBJ_FIELD_*` 在 `FastMetatable.cpp` 填充时未写入 `ptrF`，`ZLUA_IC_CALL_INST_OBJ_R4` 未记录/校验 `arg0->klass`，且 JIT `EmitFieldGetFromObj`/`EmitFieldSetOnObj` 与数组读写未发射 `RequireObjKlass` 守卫，`debug.setmetatable` 换元表可绕过类型检查直接读写任意对象或调用不匹配的原生函数。
   - **已落地修复**：为 `ZLuaICSlot` 新增 `const void* ptrG` 保存 `arg0->klass`；在 `FastMetatable.cpp` 为全部 `SZARRAY_*`、`OBJ_FIELD_*`（含 `ZVEC`/`BLIT`）校验属主并写入 `ptrF`，为 `CALL_INST_OBJ_R4` 校验 `arg0->klass` 赋值兼容性并写入 `ptrG`；在 `lvm.cpp` 解释器 IC 与 `zlua_jit.cpp` JIT（含上值提升路径）全部补齐 `RequireObjKlass` 精确校验。

#### R4-A-High（8 项 ✅）

| 编号 | 问题摘要 | 关键位置 | 根因与已落地修复 |
| :--- | :--- | :--- | :--- |
| **R4-A-H1 ✅** | `zlua_vm_call_indexer_set` 快路径在 `zlua_fast_leave_frame` 前写回闭合/C 上值 `ZVEC` 静默丢失 | [zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L1474-L1511) | 写回时 `L->ci` 仍指向合成哨兵 C 帧（`!isLua(L->ci)`），致闭合上值/C 上值分支失效。已改为先在离开帧前拷贝出变更后的浮点分量，执行 `zlua_fast_leave_frame` 恢复真实调用者 `L->ci` 后再执行写回。 |
| **R4-A-H2 ✅** | `zlua_rt_populate_get_ic`/`set_ic` 无 `Protect` 直调 `TryGetOrRegisterInlineVecTag` 触发 `.cctor`/扩栈致 `base` 悬垂 | [FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1998-L2145) | 冷填充回调运行在 `luaV_execute` 无栈重载区间，调用可分配/可跑静态构造的注册接口会令解释器 `base` 失效。已改为只读无分配 `StructMarshal::TryGetCachedInlineVecTag`。 |
| **R4-A-H3 ✅** | `LuaException::CallLuaError` 无 `lua_checkstack(L, 1)` 压栈抛错 + >2048B 报错 `std::string` 跨 longjmp 泄漏 | [LuaException.cpp](ZLua~/zlua-runtime/utils/LuaException.cpp#L94-L132) | 在 `L->top == L->ci->top` 的 Lua 帧直接压栈抛错可能越界，且超长错误消息在 `std::string` 析构前调用 `lua_pushlstring` 存在 OOM longjmp 泄漏。已改为截断拷贝至栈缓冲、确保 `std::string` 完全析构后再 `lua_checkstack(L, 1)` 并 `lua_pushlstring` + `lua_error`。 |
| **R4-A-H4 ✅** | `StructMarshal` 与 `CompositeMarshal` 将含托管引用大结构体暂存至 Boehm GC 不可见的 C++ 原生堆 + 指针属性 ABI 漏判 `IsPointerType` | [StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L376-L520) · [CompositeMarshal.cpp](ZLua~/zlua-runtime/marshal/CompositeMarshal.cpp#L133-L208) | `std::vector` 位于 `::operator new` 原生堆不被 Boehm GC 扫描，期间触发 GC 可回收唯一托管引用；且属性 setter 漏判 `MetadataUtil::IsPointerType`。已改用 128B 线程栈缓冲 + 含托管引用超长结构体改用 `Object::New` 托管堆根暂存，并补齐 `IsPointerType` 传参判断。 |
| **R4-A-H5 ✅** | PUC-Rio Lua 5.3 补丁 `5.3.3.patch` 未同步 V3 安全修复（残缺清零、哨兵帧 `nil`、缺 `L->nny`、OOM 无保护分配） | [5.3.3.patch](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L215-L226) | 同步 `ZLua~/zlua-vm/` 修复：freelist 复用 userdata 全量 `memset(..., 0, s)`；`zlua_fast_enter_frame`/`leave_frame` 与 `zlua_vm_try_fast_call` 写入 `zlua_fast_frame_sentinel` 并维护 `L->nny` 禁止跨 C++ 栈 yield；`zlua_fast_pcall_prim` 溢出改推预分配 `G(L)->memerrmsg`。 |
| **R4-A-H6 ✅** | IL2CPP 委托桥（`DelegateBridgeCodgen.cs`）与 FGS 反射调用为展开参数分两次校验致 Lua 栈空间不足 | [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L497-L530) · [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L298-L315) | 原逻辑先按参数个数校验并压入 `errfunc`/`func`，再仅按额外槽数二次校验，多参数 `UnpackedValues` 展开时总需求可超帧边界。已改为压栈前先汇总全部参数实际 `stackSlots` 一次性执行 `zlua_fast_prepare_call(..., _totalPushSlots + 4)` / `lua_checkstack(L, _totalPushSlots + 6)`。 |
| **R4-A-H7 ✅** | Lua 5.1 装箱 `Int64`/`UInt64` 及精确装箱基元在 Mono/IL2CPP 重载决议中错选 `object` 重载 | [LuaArgMatcher.cs](Runtime/Mono/Emit/LuaArgMatcher.cs#L399-L515) · [MethodOverloadResolver.cpp](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L91-L165) | Lua 5.1 为保精度将超过 `±2^53` 的 64 位整数装箱为 `ByObj` userdata，而重载评分仅对 `LUA_TNUMBER` 匹配数值形参，导致 `Pick(long)`/`Pick(object)` 错选 `object`。已在 Mono 与 IL2CPP 重载评分中优先按 `Identity` 匹配视图类型一致的精确装箱数值/布尔/枚举，并保持 `zlua.cast(..., object)` 命中 `object`。 |
| **R4-A-H8 ✅** | HybridCLR 镜像吞掉旧 DLL 删除异常且空源目录误复用旧缓存，导致新旧混合或陈旧 DLL 流入代码生成 | [StrippedAotAssemblyDir.cs](Editor/Utils/StrippedAotAssemblyDir.cs#L27-L235) · [PrebuildCommand.cs](Editor/Commands/PrebuildCommand.cs#L61-L76) | `File.Delete` 异常被忽略且空源目录仍回落检查旧目标目录。已重构为临时目录分阶段复制 + 严格清单校验 + 任何旧 DLL 无法删除（如文件锁）立即失败回报错；HybridCLR 启用时禁止静默复用本地旧缓存，并新增 `StrippedAotAssemblySource` 供 `PrebuildCommand` 显式区分镜像与本地缓存。 |

#### R4-A-Medium（7 项 ✅）

- **R4-A-M1 ✅**：[lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L555-L640) — 在 `zlua_ic_populate_get_cold`、`zlua_ic_populate_set_cold` 与 `OP_CALL` 缓存 `Table*` 元表（`ptrA`/`ptrD`/`ptrE`）时全部置位 `mt->zlua_ic_cached |= 1`，确保元表 GC 释放时 `luaH_free` 必然递增 `zlua_ic_epoch`。
- **R4-A-M2 ✅**：[XLuaFunction.cs](Runtime/Common/XLuaCompat/XLuaFunction.cs#L338-L580) · [IXLuaCompatRuntime.cs](Runtime/Common/IXLuaCompatRuntime.cs#L99) · [LuaMethod.cs](Runtime/Il2Cpp/LuaMethod.cs#L34-L38) · [MarshalDefs.h](ZLua~/zlua-runtime/marshal/MarshalDefs.h#L364-L371) · [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L338-L470) · [XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1705-L1735) · [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L470-L615) · [CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L470-L650) — 为 `XLua.LuaFunction.Func<T>()`/`Cast<T>()` 增加 `allowNilValueReturn` 标志（IL2CPP 复用 `LuaMethod::flags` 并在 `_status < 0` 冷路径及通用路径处理 `nil -> default(T)`，**保持 `_status == LUA_OK` 热路径 0 ns 零额外指令**；Mono 在 `BuildPopReturn` 补齐非可空值类型 `nil -> default(T)`）；同时在 `FastDelegateEligibility<T>` 递归检查嵌套集合成员（带环检测）并排除接口/抽象类/无公有无参构造类，原生 `ZLua` 委托维持严格语义不变。
- **R4-A-M3 ✅**：[XLuaCompatLib.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L97-L108) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1619-L1662) — （1）`XLuaImportGenericType` 补齐拒绝 `void` / `is_byref_like` / 开放泛型定义实参；（2）`fastStructCtorSig` 改用已构建的 `uniqueCtorMethod` / `ctorGroups->smallArgCountMethodGroups[arity]` 确认目标参数个数下仅存在唯一全 `float` 构造器，避免绕过含可选默认参数或 `params` 的重载。
- **R4-A-M4 ✅**：[zlua_jit.h](ZLua~/zlua-vm/jit/zlua_jit.h#L55) · [lfunc.cpp](ZLua~/zlua-vm/lfunc.cpp#L120-L125) · [zlua_jit_ir.h](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L40-L60) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L60-L435) — `zlua_jit_free_proto` 传入 `lua_State* L` 并在 `CodePool` 实现块级分配记录、最佳适配空闲块列表、空闲 slab 重置、`zlua_in_jit_loop > 0` 延迟释放队列以及 Apple Silicon `MAP_JIT` 同构复用；热更新反复加载释放 15,000+ 函数仍稳定命中 JIT 不再耗尽 4 MiB 代码池。
- **R4-A-M5 ✅**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua#L22-L38) — Lua 5.1 `pairs` 兼容层在 `debug.getmetatable` 可用时始终直接读取真实元表，消除表类型 `__metatable` 保护标记上的伪 `__pairs` 干扰。
- **R4-A-M6 ✅**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua#L339-L438) · [BuiltinScripts.inc](ZLua~/zlua-runtime/generated/BuiltinScripts.inc) — `__zlua_xlua_enumerable_pairs` 区分字典（`IDictionary` / `IDictionary<,>` / `IReadOnlyDictionary<,>`）与序列（如 `List<KeyValuePair<string,int>>`），序列按 `(idx, current)` 迭代且字典路径额外防范 `kvKey == nil`，避免首项空键将泛型 `for` 提前终止，并同步字节级重生成 `BuiltinScripts.inc`。
- **R4-A-M7 ✅**：[StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L50-L145) · [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L255-L265) — 内联向量白名单改为从权威程序集（`UnityEngine.CoreModule`/`UnityEngine`、`System.Numerics*`/`mscorlib`/`System.Private.CoreLib`/`netstandard`、`Unity.Mathematics`）解析并缓存 `Il2CppClass*` 指针做严格身份比对（并在 `ShutdownState` 清理），`DelegateBridgeCodgen.cs` 同步校验程序集名，杜绝其他程序集同名结构体被误内联。

---

### Part B：ZLua 原生核心问题清单（7 项，全部已修复 ✅）

#### R4-B-Critical（2 项 ✅）

1. **R4-B-C1 ✅ · `TypeRegistryArray.cpp` `ArrayInstanceLen` 与 `GetArrayThis` 缺失运行期 `IL2CPP_CLASS_IS_ARRAY(obj->klass)` 校验（Release 构建任意内存读写）**
   - **位置**：[TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L46-L59) · [TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L254-L262)
   - **根因**：`ArrayInstanceLen` 仅依赖 Release 编为空的 `IL2CPP_ASSERT`，`GetArrayThis` 直接强转 `(Il2CppArray*)`，向 `arr.get`/`arr.set`/`__len` 传入非数组托管对象会越界解释对象字段。
   - **已落地修复**：在 `ArrayInstanceLen` 与 `GetArrayThis` 均加入运行期 `obj == nullptr || !IL2CPP_CLASS_IS_ARRAY(obj->klass)` 检查并抛出 `LuaException`。

2. **R4-B-C2 ✅ · IL2CPP `InstanceTarget.cpp` 与 Mono `StructMarshal.cs`/`InstanceTarget.cs` 对外部短 full userdata 缺失或倒置长度校验（堆越界读）**
   - **位置**：[InstanceTarget.cpp](ZLua~/zlua-runtime/mt/InstanceTarget.cpp#L42-L160) · [StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs#L76-L95) · [InstanceTarget.cs](Runtime/Mono/Mt/InstanceTarget.cs#L47-L80)
   - **根因**：IL2CPP `InstanceTarget.cpp` 先读魔数字段再比较 `len >= sizeof(...)`；Mono `StructMarshal.GetByValHeader` 与 `InstanceTarget.PeekKind` 未调用 `LuaDll.lua_rawlen` 校验即解引用头与 `TypeHandle`。
   - **已落地修复**：IL2CPP 将 `len >= sizeof(...)` 统一前置至 `header->IsByVal()`/`IsByObj()` 之前；Mono 在解引用前先校验 `LuaDll.lua_rawlen(L, index)` 不小于对应头部尺寸。

#### R4-B-High（3 项 ✅）

| 编号 | 问题摘要 | 关键位置 | 根因与已落地修复 |
| :--- | :--- | :--- | :--- |
| **R4-B-H1 ✅** | IL2CPP `DelegateMarshal::Push` 与 Mono `DynamicBridgeFactory.TryGetLuaMethod` 误将多播委托解包为单个 `LuaMethod`，丢失其余订阅者 | [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L401-L430) · [DynamicBridgeFactory.cs](Runtime/Mono/DelegateImpl/DynamicBridgeFactory.cs#L72-L88) | 多播委托的 `Target` 指向末尾订阅者，仅判断 `Target is LuaMethod` 会丢弃前置订阅者。已改为仅当单播（IL2CPP：`delegates == nullptr \|\| max_length <= 1`；Mono：`GetInvocationList().Length <= 1`）时才解包为 `LuaMethod`。 |
| **R4-B-H2 ✅** | IL2CPP 与 Mono 委托创建失败触发 `LuaMethod` 终结器双重 `luaL_unref`（另附 Mono `GetFunction` 句柄泄漏） | [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L440-L470) · [LuaMethod.cs](Runtime/Mono/Lvm/LuaMethod.cs#L52-L75) · [LuaDelegateBinder.cs](Runtime/Mono/DelegateImpl/LuaDelegateBinder.cs#L30-L65) · [LuaMonoAppDomain.cs](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L250-L266) | IL2CPP 改为构造前先置 `target->disposed = 1`，待 `ConstructDelegate`/`ConstructClosedDelegate` 成功后才置 `0`；Mono 为 `LuaMethod` 新增 `SuppressUnrefOnInitFailure()` 在 `CreateDelegate` 异常路径解除终结器，并在 `LuaMonoAppDomain.GetFunction` 失败路径补齐 `luaL_unref(ownedRef)`。 |
| **R4-B-H3 ✅** | Mono `LuaEnv.GetOrCreateModuleFunctionRef` 无保护 `lua_getfield` + Pre-5.3 `LuaDll.lua_isinteger` 将 `±Inf`/`1e30` 误判为整数 | [LuaEnv.cs](Runtime/Mono/Lvm/LuaEnv.cs#L240-L335) · [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs#L914-L936) | （1）无元表模块改走 `lua_rawget`，有元表模块改经受 `lua_pcall` + `EnterManagedPcall` 保护的辅助闭包读取并转为 `LuaScriptException`；（2）Pre-5.3 `LuaDll.lua_isinteger` 补齐 `IsNaN`/`IsInfinity`、`[-2^63, 2^63)` 范围及 `Math.Truncate(n) == n` 校验。 |

#### R4-B-Medium（2 项 ✅）

- **R4-B-M1 ✅**：[MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L190-L245) — `DefaultInvokeLuaMethod<true/false>` 推送返回值与全部 `out` 参数前汇总总推送槽数并调用 `lua_checkstack(L, totalPushSlots + 2)`，溢出时安全抛出 `LuaException`。
- **R4-B-M2 ✅**：[StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L510-L530) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L330-L435) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs#L168-L176) — （1）IL2CPP `StructMarshal::PopValue` 与 `Lua2CSMarshalUnityVector2/3/4` 补齐对类型匹配的装箱 `ByObj` 结构体拆箱（含托管引用写屏障），与重载决议完全一致；（2）Mono `InterpretedMethodInvoker.CanBind` 显式拒绝 `mi.ReturnType.IsByRef`。

### 第四轮构建与回归验证矩阵

| 验证项 | 覆盖范围与结果 | 状态 |
| :--- | :--- | :---: |
| **ZLuaVM 多目标编译（7 配置）** | Win64 `JIT=1` / `JIT=0`、模拟 macOS Apple Silicon ARM64、模拟 macOS Intel x64 SysV、`ZLUA_FAST_METATABLE=0`、Xbox `_XBOX_ONE=1`、UWP `WINAPI_FAMILY=2` — **7 / 7 零错误** | ✅ |
| **ZLuaVM + Native JIT 活体对抗测试** | R4 专项 **5 / 5**（递归 JIT `consecDeopts >= 16` 无 UAF/Double-Free、15,000 次热更函数 + GC 不耗尽 4 MiB 代码池、`OBJ_FIELD`/`SZARRAY`/`CALL_INST_OBJ_R4` 换元表拦截、闭合上值 `ZVEC3` 索引器写回、缓存元表 GC 递增 epoch）+ R3 **8 / 8** + R2 **12 / 12** + 跨架构 W^X/iOS 硬门控 **全部通过** | ✅ |
| **IL2CPP 运行时全量编译（47 `.cpp` × 2）** | MSVC `/std:c++17 /W3` 对 `ZLua~/zlua-runtime/` 全部 47 个 `.cpp` 在 `ZLUA_FAST_METATABLE=1` 与 `=0` 双配置均 **0 错误、0 警告** | ✅ |
| **C# 四程序集编译** | `ZLua.Common`、`ZLua.Mono`、`ZLua.Il2Cpp`、`ZLua.Editor` — **4 / 4 零错误** | ✅ |
| **Mono 五版本运行时回归（26 套件 × 5）** | `DEFAULT(5.5)`、`Lua 5.5`、`Lua 5.4`、`Lua 5.3`、`Lua 5.1` 全覆盖（含 Lua 5.1 装箱 `Int64` 重载、表 `__metatable` 伪 `__pairs`、`List<KeyValuePair>` 首项空键、`Func<T>` `nil`/嵌套集合 POCO、多播委托回传、短伪造 userdata、`lua_isinteger(±Inf/NaN/1e30)`、模块 `__index` 抛错、`ref` 返回拒绝、失败终结器解除）— **130 / 130 全部通过** | ✅ |
| **Editor HybridCLR 镜像文件锁实测** | `StrippedAotAssemblyDir.EnsurePopulatedCore` 在真实 Windows 文件锁（`FileShare.None`）与空源目录场景下 **4 / 4 全部通过** | ✅ |
| **补丁与内置脚本校验** | `5.3.3.patch` 20 hunk 计数校验 0 误差、0 CRLF；`BuiltinScripts.inc`（720,698 B）与 `BuiltinScriptsCodegen.cs` 字节级一致 | ✅ |

---

## 2026-12-10 第三轮全量深度审核（基线 `7fab645`）

- **审查基线**：`main` 分支 `7fab645`（在完成前两轮 `109 + 46 = 155` 项修复及全套文档更新后，对全仓库进行的第三轮深度对抗审计，覆盖 `ZLuaVM` 核心、字节码 IC、内联 `ZVEC`、Native JIT（IR / x64 / ARM64 / W^X）、IL2CPP 运行时与封送、Mono 运行时、C# xLua 兼容层、内置 Lua 脚本、22 份补丁及 Editor / CppCodeGen / Installer）
- **修复状态**：**24 / 24 全部修复并验证通过**（Part A `16 / 16 ✅` + Part B `8 / 8 ✅`）。

### 总览统计（按归属区分：ZXLua 二开 vs ZLua 原生核心）

| 模块归属 | Critical（崩溃/UAF/堆破坏/错算） | High（严重失效/硬编译失败/泄漏/越界） | Medium（边界缺陷/异常安全/双端差异） | 合计 | 状态 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Part A：ZXLua 二开**（`ZLuaVM` / IC / 内联 `ZVEC` / Native JIT / 兼容层 / CodeGen） | **4** | **8** | **4** | **16** | **16 / 16 ✅** |
| **Part B：ZLua 原生核心**（IL2CPP 运行时 / 上游补丁 / Mono / Editor CodeGen） | **1** | **3** | **4** | **8** | **8 / 8 ✅** |
| **第三轮总计** | **5** | **11** | **8** | **24** | **24 / 24 ✅** |

### 第三轮修复全量验证矩阵

| 验证维度 | 覆盖范围与结果 |
| :--- | :--- |
| **`ZLuaVM` 37 文件跨目标 Lump 构建（7 套配置）** | Win64 `JIT=1`、Win64 `JIT=0`、macOS Apple Silicon (ARM64)、macOS Intel (x64 SysV)、`ZLUA_FAST_METATABLE=0`（自动关 `INLINE_VEC`/`JIT`）、`ZLUA_VM_INLINE_VEC=0 + _XBOX_ONE=1`（强制 `JIT=0`）、UWP `WINAPI_FAMILY=2`（强制 `JIT=0`）全部 **0 错误**。 |
| **`ZLuaVM` + Native JIT 第三轮专项对抗真机测试（Win64）** | **8 / 8 全部通过**，逐项实测：`R3-A-C1`/`H3`（内联 `ZVEC3` setter 与索引器在强制全量 GC 下锚定不回收 + 闭合上值写回生效）、`R3-A-C2`（0 B / 12 B 短对象 / 24 B 错魔数 `0xDEADBEEF` 伪造 userdata 在 VM、IC、Array 快路径与 JIT 中全数拦截）、`R3-A-C3`（外层活跃 JIT 循环内重入热循环与 DirectC 编译延迟不翻页，退出后正常编译）、`R3-A-C4`（同指令数组越界 Deopt 传参精确 `idx=100` + `OP_MOVE` 预调用未物化临时槽 Deopt 精确）、`R3-A-H1`/`M4`（`OP_CALL` `__call` 覆写失效、`ZLUA_IC_OBJ_METHOD` 命中/覆写/置 `nil` 失效、JIT `JG_TABLE_SHAPE` 拦截 `StaticType` 遮蔽与密封 `__index` 篡改、密封元表直写自动反密封）、`R3-A-H4`（`zlua_box_zvec_to_udata` 作用于 `lua_upvalueindex(1)` 且跨全量 GC 写屏障完好）、`R3-A-H5`（`zlua_fast_tbl_set_*` 与 `lua_setlocal` 在 JIT 内递增 `zlua_ic_epoch` + `zlua_fast_intern_shortstr` 栈平衡）、`R3-A-H7`（`zlua_ic_invalidate_if_in_jit` 正常 GC 零抖动、JIT 内即时失效）。 |
| **`ZLuaVM` + Native JIT 第二轮全量回归与多架构验证** | Win64 真机第二轮回归 **12 / 12 全过**；ARM64 宿主机编码与降低测试 **6 / 6 全过**（新增验证 `IsByObj()` `UBFM W10, W10, #0, #23` = `0x53005D4A` 与 `JG_TABLE_SHAPE` 指令编码及分支边界）；SysV AMD64 ABI **4 / 4**、Win64 DirectC 真机 **2 / 2**、macOS ARM64 / Intel / Linux / iOS 硬门控 W^X 模拟测试 **4 / 4 全过**。 |
| **IL2CPP C++ 运行时全量编译（双配置）** | MSVC `/std:c++17 /W3` 对 `ZLua~/zlua-runtime/` 全部 **47 / 47** 个 `.cpp` 文件在 `ZLUA_FAST_METATABLE=1` 及 `ZLUA_FAST_METATABLE=0` 下均 **0 错误、0 警告**（含 `LuaEnv.cpp` 5 项 `ZLuaObjectUserData` / `ByValUserDataHeader` 跨层布局 `static_assert` 锁定）。 |
| **Unity 4 个 C# 程序集构建** | `ZLua.Common`、`ZLua.Mono`、`ZLua.Il2Cpp`、`ZLua.Editor` 全部 **0 错误**。 |
| **Mono 全量回归测试 × 5 种 Lua 版本** | 默认无宏（Lua 5.5）、`ZLUA_LUA_5_5`、`ZLUA_LUA_5_4`、`ZLUA_LUA_5_3`、`ZLUA_LUA_5_1` 共 5 种构建全部 **25 / 25 通过（125 / 125 零失败）**，新增第 25 项覆盖 25 参数 `FunctionCall`（> `LUA_MINSTACK`）、`xlua.util.state` C# 属性 getter/setter 重入期间状态表可见性、0 B / 4 B 外部短 full userdata 安全拒绝、`ByObj` `System.String` userdata 走 `PopString`、以及 `XLua.LuaTable` 异常包装为 `XLua.LuaException`。 |
| **补丁与内置脚本一致性** | `ZLua~/zlua-runtime/generated/BuiltinScripts.inc` 与 `globals.lua`（297 B）、`zlualib.lua`（2631 B）、`xluacompat.lua`（23317 B）逐字节 100% 一致；`ZLua~/patches/` 全部 **22 / 22** 份 `.patch` 文件统一 diff hunk 计数 `0 错误` 且 16 份 Lua 5.1–5.5 补丁全为纯 LF 换行。 |

---

### Part A：ZXLua 二开问题清单（16 项 — 16 / 16 ✅ 已修复）

#### R3-A-Critical（4 项）

1. **R3-A-C1 · 内联 `ZVEC` setter/indexer 回调后读取 `L->top` 之上的死槽（GC UAF / 覆写）+ 闭合上值写回静默丢失**
   - **位置**：[zlua_fastmt.cpp:1114-1215, 1312-1335, 1412-1454](ZLua~/zlua-vm/zlua_fastmt.cpp#L1114-L1215)
   - **根因**：`zlua_vm_call_setter` 与 `zlua_vm_call_indexer_set` 压入内联 `ZVEC` 调用 `luaD_call(L, func, 0)` 后，`luaD_poscall` 已将 `L->top` 回退至 `restorestack(L, funcOff)`，随后读取 `restorestack(L, funcOff) + 1`（`L->top` 之上未锚定死槽）易遭 GC/钩子/缩栈清扫；且仅在 `obj` 位于栈上时写回，闭合上值修改静默丢失。
   - **修复**：新增 `zlua_find_zvec_target`（识别栈槽、Lua 闭包开/闭上值、C 闭包上值）、`zlua_prebox_zvec_at_slot`（在 `luaD_call` 前把 `ZVEC` 预装箱至严格位于 `func` 之下的锚定槽 `baseSlot+0`）与 `zlua_writeback_zvec_from_slot`（调用返回后按目标模式安全写回），覆盖 `zlua_vm_call_setter` 与 `zlua_vm_call_indexer_set`（含快速索引器路径）。

2. **R3-A-C2 · 伪造 0 字节 userdata 堆越界读 + IC/JIT 漏验 `IsByObj()` 魔数 + 复用过期 `ZLuaICSlot` 残留旧 `ptrF`**
   - **位置**：[zlua_fastmt.cpp:1066-1111](ZLua~/zlua-vm/zlua_fastmt.cpp#L1066-L1111) · [lvm.cpp:44-67, 253-354, 476-633](ZLua~/zlua-vm/lvm.cpp#L44-L67) · [zlua_jit.cpp:544-565](ZLua~/zlua-vm/jit/zlua_jit.cpp#L544-L565) · [zlua_jit_x64.cpp:436-455](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L436-L455) · [zlua_jit_arm64.cpp:525-545](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L525-L545) · [FastMetatable.cpp:1854, 2040, 2124](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1854) · [LuaEnv.cpp:209-219](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L209-L219)
   - **根因**：`zlua_vm_call_getter/setter` 与 `zlua_vm_array_get/set` 未校验 `u->len` 与 header 魔数即传给 `zlua_fast_*`；`zlua_ic_try_*` 及 JIT 守卫未验证 `{1/2, 'Z', 'L'}` 魔数；`zlua_rt_populate_*_ic` 复用过期 `ZLuaICSlot` 未清零旧字段。
   - **修复**：新增 `zlua_validated_udata_ptr` / `zlua_validated_byobj_ptr` / `zlua_ic_is_byobj` / `zlua_ic_is_byval` 严格校验长度与 `{1/2, 'Z', 'L'}` 魔数；在 x64（`and ecx, 0x00FFFFFF; cmp ecx, 0x004C5A01`）与 ARM64（`UBFM W10, W10, #0, #23`）JIT `GuardAndLoadObjFromTv` 中同步补齐魔数+长度守卫；在 `LuaEnv.cpp` 增加 5 项 `static_assert` 锁定二进制布局；全部 IC 填充入口先执行 `memset(ic, 0, sizeof(*ic))` / `*outSlot = {}`。

3. **R3-A-C3 · JIT `CommitCode` 整页 `RX↔RW` 翻转遇 C# 重入编译致 DEP/NX 崩溃 + macOS Apple Silicon 全局 `MAP_JIT` 池无锁数据竞争**
   - **位置**：[zlua_jit.cpp:74-185, 1945-1960, 2005-2025](ZLua~/zlua-vm/jit/zlua_jit.cpp#L74-L185)
   - **根因**：Windows / Linux / Android / macOS Intel 上 `CommitCode` 将活跃代码页翻回 `RW` 写入再翻回 `RX`，当外层 JIT 循环重入 Lua 触发新编译时翻页导致活跃帧 DEP/NX 崩溃；macOS Apple Silicon 全局 `g_macosJitArena*` 静态变量无互斥保护。
   - **修复**：为 macOS Apple Silicon `g_macosJitArena*` 增设 `pthread_mutex_t g_macosJitMutex` 与 RAII `MacosJitLock`；在非 Apple Silicon 目标上，当 `G(L)->zlua_in_jit_loop > 0` 时延迟循环及 DirectC 编译，杜绝在活跃 JIT 调用栈存在期间对可执行页做 `RX→RW` 翻转。

4. **R3-A-C4 · 循环中段 Deopt 读取未物化 `RS_IMM_*` 临时寄存器（读出 `nil`/旧值）+ `OP_MOVE` `originPc` 覆盖绕过预调用回写校验**
   - **位置**：[zlua_jit.cpp:690-775, 1020-1068, 1233-1388, 1650-1695](ZLua~/zlua-vm/jit/zlua_jit.cpp#L690-L775)
   - **根因**：`OP_GETTABLE`/`OP_SETTABLE`/`OP_SETTABUP` 在同指令 Deopt 时漏检 `key`/`val` 是否为未物化临时寄存器；`OP_MOVE` 覆写目标 `originPc` 为自身 `pc`，绕过 `OP_CALL` 预调用重放校验；且预调用重放区间 `[restartPc..pc-1]` 若覆写预重启活跃寄存器或依赖未物化临时值会读到旧值。
   - **修复**：新增 `IsRegMaterializedForDeopt(rk)` 覆盖所有可能同指令 Deopt 的 `OP_GETTABUP`/`OP_GETTABLE`/`OP_SETTABUP`/`OP_SETTABLE` 操作数；`OP_MOVE` 拷贝未物化源时保留 `src.originPc`；新增逐 PC `pcMinUnmatDep`/`pcPreLiveMask`/`pcWriteMask` 跟踪，在 `OP_CALL` 预调用重放不安全时拒绝编译回退解释器。

#### R3-A-High（8 项）

| 编号 | 问题摘要 | 关键位置 | 修复说明 |
| :--- | :--- | :--- | :--- |
| **R3-A-H1** | 密封元表 / IC / JIT 失效多处旁路（直接改元表不解封、`OP_CALL` 漏检元表、`OP_SELF`/静态方法覆盖已有键漏失效、JIT 缺运行期 `shape_ver` 守卫） | [zlua_fastmt.cpp:250-285](ZLua~/zlua-vm/zlua_fastmt.cpp#L250-L285) · [lapi.cpp:855-915](ZLua~/zlua-vm/lapi.cpp#L855-L915) · [lvm.h:43-58](ZLua~/zlua-vm/lvm.h#L43-L58) · [lvm.cpp:268-370, 550-586, 2245-2285](ZLua~/zlua-vm/lvm.cpp#L268-L370) · [zlua_jit_ir.h:113](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L113) · [zlua_jit.cpp:595-610, 1203-1281, 1425-1445](ZLua~/zlua-vm/jit/zlua_jit.cpp#L595-L610) · [zlua_jit_x64.cpp:542-555](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L542-L555) · [zlua_jit_arm64.cpp:635-652](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L635-L652) · [TypeRegistryCommon.cpp:470-495](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L470-L495) | 新增 `zlua_on_table_mutated`/`zlua_check_table_mutated` 接入 `luaV_fastset`/`luaV_finishset`/`lua_rawset*`/`zlua_fast_tbl_set_*`：写入密封元表自动反密封（清 `zlua_vtypes[i].flags` + 递增 `zlua_ic_epoch`）；`zlua_mt_seal_kind` 将 `__index`/`__newindex` 标记 `zlua_ic_cached \|= 6`（任何后封写入同步递增 `zlua_shape_ver` 与 `zlua_ic_epoch`）；`OP_CALL` 绑定 `h->metatable` 并设 `mt->zlua_ic_cached \|= 4`；委托元表 `__call`/`__add`/`__sub` 移至密封之前；JIT 新增 `GuardKind::JG_TABLE_SHAPE`（x64 + ARM64 双端实现），覆盖 `STATIC_FIELD`/`STATIC_METHOD`/`OP_SELF`。 |
| **R3-A-H2** | Unity 6000.5.0+ 硬编译失败：4 处直调 `il2cpp::vm::Object::Unbox` 未走 `ZLuaObjectUnbox` | [PrimitiveMarshal.cpp:52, 102](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp#L52) · [XLuaCompatLib.cpp:792, 794](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L792) | 4 处全部替换为 `ZLuaObjectUnbox(...)`，兼容 Unity 2022.3 / 6000.0 / 6000.5+。 |
| **R3-A-H3** | `zlua_fastmt.cpp` 4 个 VM 回调辅助缺少 `luaD_checkstack` | [zlua_fastmt.cpp:1267, 1313, 1337, 1362, 1396, 1417, 1463](ZLua~/zlua-vm/zlua_fastmt.cpp#L1267) | 为 `zlua_vm_call_getter`（`+2`）、`setter`（`+3`/`+4`）、`indexer_get`（`+3`）、`indexer_set`（`+4`/`+5`）全部补齐 `luaD_checkstack` 及锚定槽，避免压栈越界与跨 GC 悬垂。 |
| **R3-A-H4** | `zlua_box_zvec_to_udata` 对伪索引（`lua_upvalueindex`）误用 `savestack/restorestack` 且缺 GC 写屏障 | [zlua_fastmt.cpp:186-222](ZLua~/zlua-vm/zlua_fastmt.cpp#L186-L222) | 判定 `onStack = (o >= L->stack && o < L->stack_last)`：非栈上伪索引跳过 `savestack`/`restorestack` 直接写回，并在 `luaC_checkGC(L)` 前对 `clCvalue(L->ci->func)` 发射 `luaC_objbarrier`。 |
| **R3-A-H5** | 8 个快速表写入函数与 `lua_setlocal` 在 JIT 循环内未递增 `zlua_ic_epoch` + `zlua_fast_intern_shortstr` 无 `pcall` 保护 | [zlua_fastmt.cpp:470-759](ZLua~/zlua-vm/zlua_fastmt.cpp#L470-L759) · [ldebug.cpp:195-212](ZLua~/zlua-vm/ldebug.cpp#L195-L212) | 全部 8 个 `zlua_fast_tbl_set_*(_ts)` 统一经 `zlua_fast_tbl_post_write` 触发 `zlua_on_table_mutated` 并在 `zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`lua_setlocal` 在 `zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`zlua_fast_intern_shortstr` 经 `luaD_rawrunprotected` 保护并在失败时恢复 `L->top` 返回 `NULL`。 |
| **R3-A-H6** | 双后端 `FunctionCall` 超 ~18 参数缺 `lua_checkstack` + `TableTryGet*` 异常泄漏栈槽 | [XLuaCompatInternalCalls.cpp:816-1117, 1661-1695](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1661-L1695) · [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs) · [XLuaCompatRuntimeMono.cs:378-555, 660-720, 1031-1075](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1031-L1075) | Mono `LuaDll` 补充 `lua_checkstack` P/Invoke；双后端 `FunctionCall` 推参前执行 `lua_checkstack(L, nArgs + 4)`；IL2CPP 全部 5 个 `TableTryGet*ByStringInternal` 与 Mono `TableTryGet*` 统一补齐 `lua_checkstack` 与 `LuaStackGuard` / `try-finally lua_settop`。 |
| **R3-A-H7** | `ObjectRegistry::OnReleaseObjectUserData` 每次正常 GC 无条件失效全部 IC 致 4 MiB `CodePool` 耗尽 | [zlua_ic.h:121](ZLua~/zlua-vm/zlua_ic.h#L121) · [zlua_fastmt.cpp:64-68](ZLua~/zlua-vm/zlua_fastmt.cpp#L64-L68) · [ObjectRegistry.cpp:453-456](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L453-L456) | 新增 `zlua_ic_invalidate_if_in_jit(L)`，仅在 `G(L)->zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`OnReleaseObjectUserData` 改调该函数消除常规 GC 抖动，显式 `ReleaseObject` 保留全量失效。 |
| **R3-A-H8** | `ObjectMarshal::Pop` 三处创建 `XLua` 包装对象无异常回滚致泄漏注册表引用 | [ObjectMarshal.cpp:209-225, 260-278, 330-348](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L209-L225) | 为 `CreateXLuaUserData`、`CreateXLuaFunction`、`CreateXLuaTable` 全部补充 `try/catch` 与 `res == nullptr` 检查，失败时自动 `luaL_unref`。 |

#### R3-A-Medium（4 项）

- **R3-A-M1（已修复）**：[DelegateBridgeCodgen.cs:505-590](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L505-L590) 在 `!ctx->allDefaultMarshal` 时累加多槽参数 `_extraPushSlots` 并动态执行 `lua_checkstack`，并在 `LuaUtil::PCall` 前当 `_nrets > 1` 时补充 `lua_checkstack(L, _nrets + 2)`。
- **R3-A-M2（已修复）**：[zlua_jit.cpp:1905-1935](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1905-L1935) 用 RAII `JitLoopExecGuard` 托管 `zlua_fast_enter_frame`/`leave_frame` 与 `zlua_in_jit_loop++`/`--`；[FastMetatable.cpp:539, 600, 828-835](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L539) 将全部 3 处 `zlua_fast_leave_frame` 提前至 `LuaException::CallLuaError` 之前。
- **R3-A-M3（已修复）**：
  1. [XLuaEnv.cs:49-85](Runtime/Common/XLuaCompat/XLuaEnv.cs#L49-L85)：构造器增加 `try/catch` 回滚 `s_anyOwnsRuntimeLifecycle` 与已注册的 `_moduleLoaderDelegate`。
  2. [XLuaTable.cs:224-295](Runtime/Common/XLuaCompat/XLuaTable.cs#L224-L295)：为 `ForEach`、`Length`、`GetKeys`、`GetKeys<T>`、`SetMetaTable`、`CastToType` 全部包裹 `WrapLuaException`。
  3. [ObjectRegistry.cs:367-385](Runtime/Mono/Marshaling/ObjectRegistry.cs#L367-L385)：Mono `CastInPlace` 改为先 `AttachObjectMetatable` 再更新缓存与 `ViewType`。
  4. [PrimitiveMarshal.cs:389-400](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L389-L400)：Mono `PopString` 对齐 IL2CPP，支持解包普通 `ByObj` `System.String` userdata。
- **R3-A-M4（已修复）**：[XLuaCompatLib.cpp:880-895](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L880-L895) 与 [xluacompat.lua:575-650](ZLua~/lualib/xluacompat.lua#L575-L650) 新增 `__zlua_xlua_is_fast_getter` 并重写 `xlua.util.state`，直接调用底层函数/getter/setter/indexer 而不再在 C# 调用期间切换 `obj` 元表（已重新生成 `BuiltinScripts.inc`）；[lvm.cpp:352-370](ZLua~/zlua-vm/lvm.cpp#L352-L370) 为 `zlua_ic_try_get` 补齐 `ZLUA_IC_OBJ_METHOD` 命中处理及 `!ttisnil(sv)` 防护。

---

### Part B：ZLua 原生核心问题清单（8 项 — 8 / 8 ✅ 已修复）

#### R3-B-Critical（1 项）

1. **R3-B-C1 · `StructRegistry::OnReleaseByValUserData` 无异常边界且未校验 userdata，抛 C++ 异常穿透 C Lua 帧致 `std::terminate()`**
   - **位置**：[StructRegistry.cpp:152-164](ZLua~/zlua-runtime/marshal/StructRegistry.cpp#L152-L164)
   - **根因**：`OnReleaseByValUserData` 未设 `ZLUA_TRY_BEGIN/END` 且直接调 `GetByValHeaderUnchecked`，在显式调用 `getmetatable(s).__gc(nil)` 或非 ByVal 值时抛 C++ 异常穿透 C 帧触发 `std::terminate()`。
   - **修复**：改用安全判空的 `StructMarshal::GetByValHeader(L, 1)`（为空直接 `return 0`）并包裹 `ZLUA_TRY_BEGIN()` / `ZLUA_TRY_END(L)`。

#### R3-B-High（3 项）

| 编号 | 模块 | 问题摘要 | 关键位置 | 修复说明 |
| :--- | :---: | :--- | :--- | :--- |
| **R3-B-H1** | IL2CPP | FGS 引用类型属性配置 `LuaMarshalType::OpaqueValue` 传出悬空栈地址 `&ret`（Stack UAR）或抛错 | [PropertyBridgeTemplates.h:326-365](ZLua~/zlua-runtime/bridge/PropertyBridgeTemplates.h#L326-L365) | 在 `PropertyInstanceGetterInvokerRefLike` 与 `PropertyStaticGetterInvokerRefLike` 中增加 `LuaMarshalType::OpaqueValue` 分支，对齐 `PropPushConfiguredReference` 改调 `TypedMarshal::PushByType(L, &ret, ctx->meta->type)`。 |
| **R3-B-H2** | Lua 补丁 | 全部 16 份上游 Lua 5.1–5.5 补丁存在 `savedKey` 跨 GC 堆 UAF + `zlua_vm_call_getter/setter` 缺栈检查 | 全部 16 份 `ZLua~/patches/lua/lua-5.*/*.patch` | 全部 16 份补丁（5.1.0/5.1.2、5.2.0–5.2.4、5.3.0–5.3.3、5.4.0–5.4.7、5.5.0）统一将错误路径中的 `key` 锚定在 Lua 栈（跨 `idx_tm` 与 `luaS_newliteral("__zlua_typename")`），并在 `zlua_vm_call_getter`/`setter` 补齐 `luaD_checkstack` 与压栈前副本保存；`5.3.3.patch` 同步加固 `indexer_get/set` 锚定与 `zlua_validated_*_ptr` 校验，全部 22 份补丁通过统一 diff 校验。 |
| **R3-B-H3** | Mono | `ObjectRegistry` 7 处 `unsafe` 路径解引用 `(ZLuaObjectUserData*)lua_touserdata` 前未校验 `lua_rawlen` | [ObjectRegistry.cs:273-485](Runtime/Mono/Marshaling/ObjectRegistry.cs#L273-L485) | 全部 7 处 `unsafe` 解引用前统一增加 `(ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData)` 边界校验，经 0 B / 4 B 外部短 full userdata 5 版本实测拦截。 |

#### R3-B-Medium（4 项）

- **R3-B-M1（已修复）**：[LuaEnv.cpp:303-325](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L303-L325) 与 [LuaEnv.cs:306-330](Runtime/Mono/Lvm/LuaEnv.cs#L306-L330) 双端 `ProcessPendingRefReleases` 改为在锁内将待释放列表 `swap`/拷贝至局部缓冲并立即清空成员队列，释放锁后再逐个 `luaL_unref`，消除异常导致的二次 `unref` 与持锁回调风险。
- **R3-B-M2（已修复）**：[LuaUtil.cpp:48-68](ZLua~/zlua-runtime/utils/LuaUtil.cpp#L48-L68) `IsStrictLuaInteger` 改为先校验 `lua_type == LUA_TNUMBER`、再验 `std::isfinite` 及 `[min, max]` 整型边界（杜绝数字字符串误过与 `Inf`/溢出强转 UB）；[ZLuaLib.cpp:276-285, 320-335](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L276-L285) `ZLuaMakeMdArrayType` 在截断 `int` 前校验 64 位 `rankVal` 范围，`ZLuaNewSzArrayBySzArrayType` 严格要求 `byval_arg.type == IL2CPP_TYPE_SZARRAY`。
- **R3-B-M3（已修复）**：[MethodBridgeCodegen.cs:143-158](Editor/CppCodeGen/MethodBridgeCodegen.cs#L143-L158) 将 `UsesCompositeMarshal || UsesUnsupportedReturnStub` 过滤提前至 `uniqueStubNames.Add(binding.stubName)` 之前，避免跳过的方法压制同签名正常方法的 AOT 桩生成。
- **R3-B-M4（已修复）**：[MetadataUtil.cpp:1642-1654](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1642-L1654) `IsByRefLikeClass` 入口直接检查 `if (klass->is_byref_like) return true;`，完整拦截所有自定义 `ref struct`。

---

## 2026-12-10 第二轮全量复审（`71a6315..45279cd` 及跨层/上游复核）

- **审查基线**：`main` 分支 `45279cd`（涵盖 Step 1–4 `ZLuaVM`、字节码 IC、16 字节内联 `Vec2`/`Vec3`、嵌入式 W^X Native JIT（Win64 / macOS Apple Silicon / macOS Intel / Linux x64 / Android ARM64）以及全仓库跨层契约与上轮复测项）
- **修复状态**：**46 / 46 全部修复并验证通过**（Part A `38 / 38 ✅` + Part B `8 / 8 ✅`）。

### 总览统计（按归属区分：ZXLua 二开 vs ZLua 原生核心）

| 模块归属 | Critical（崩溃/内存破坏/ABI 错乱/硬编译失败） | High（严重功能失效/UB/跨端不一致） | Medium（边界缺陷/泄漏/隐蔽问题） | 合计 | 状态 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Part A：ZXLua 二开**（`ZLuaVM` / IC / 内联 `Vec` / Native JIT / 兼容层 / Editor） | **17** | **13** | **8** | **38** | **38 / 38 ✅** |
| **Part B：ZLua 原生核心**（上游补丁 / 运行时 / Mono / Editor 路径） | **1** | **4** | **3** | **8** | **8 / 8 ✅** |
| **第二轮总计** | **18** | **17** | **11** | **46** | **46 / 46 ✅** |

### 第二轮修复全量验证矩阵

| 验证维度 | 覆盖范围与结果 |
| :--- | :--- |
| **`ZLuaVM` 37 文件跨目标 Lump 构建（7 套配置）** | Win64 `JIT=1`、Win64 `JIT=0`、macOS Apple Silicon (ARM64)、macOS Intel (x64 SysV)、`ZLUA_FAST_METATABLE=0`（自动关 `INLINE_VEC`/`JIT`）、`ZLUA_VM_INLINE_VEC=0 + _XBOX_ONE=1`（强制 `JIT=0`）、UWP `WINAPI_FAMILY=2`（`<winapifamily.h>` 校验强制 `JIT=0`）全部 **0 错误**且通过 `static_assert` 门控校验。 |
| **Native JIT 真机与跨端模拟验证** | 12/12 项完整 `ZLuaVM` + Win64 真机 Native JIT 回归全过（覆盖 `maxstacksize > 24`、`OP_MOVE` 别名/交换、`JG_REG_F64` 64 位整数保真、`for` 循环变量写回、`JOP_ADD_ZVEC3` 自加 `v = v + v`、Win64 DirectC 5 槽与超槽 `CSIG_FAILED`、`NaN` 内联 `ZVEC3` 表键、`setuservalue/getuservalue` 保留 `.z`、伪造 0 字节 userdata `Udata::len` 与 `expectedKlass` 守卫、跳板 `catch(...) -> -1` 精确 Deopt、C# 重入 Lua 触发 `zlua_in_jit_loop` 纪元失效 Deopt、16 次连续 Deopt 回收重编）；ARM64 宿主机编码与降低测试 **5/5 通过**（含 `MOV X29, SP`=`0x910003FD`、`B.LT` `<0` Deopt、`DirectC` 寄存器边界）；SysV AMD64 ABI **4/4**、Win64 真机 **2/2**、macOS ARM64 单区域 `MAP_JIT` 池复用 / Intel / Linux / iOS 硬门控模拟测试 **4/4 全过**。 |
| **IL2CPP C++ 运行时全量编译（双配置）** | MSVC `/std:c++17 /W3` 对 `ZLua~/zlua-runtime/` 全部 **47 / 47** 个 `.cpp` 文件（对接最新 `ZLuaVM` 与 Unity 2022.3.60f1 IL2CPP 头文件）在 `ZLUA_FAST_METATABLE=1` 及 `ZLUA_FAST_METATABLE=0` 下均 **0 错误、0 警告**。 |
| **Unity 4 个 C# 程序集构建** | `ZLua.Common`、`ZLua.Mono`、`ZLua.Il2Cpp`、`ZLua.Editor` 全部 **0 错误**。 |
| **Mono 全量回归测试 × 5 种 Lua 版本** | 默认无宏（Lua 5.5）、`ZLUA_LUA_5_5`、`ZLUA_LUA_5_4`、`ZLUA_LUA_5_3`、`ZLUA_LUA_5_1` 共 5 种构建全部 **24 / 24 通过（120 / 120 零失败）**，新增覆盖 Lua 5.1 有符号 `long` `±(2^53+1)`/`MinValue`/`MaxValue` 表与函数无损往返、受保护 `__metatable` `pairs()`、有界 1D `System.Array` 下界 `pairs()`、`KeyValuePair`+普通对象混合 `ArrayList` `pairs()`、负数 `[Flags]` + `util.createdelegate`、以及多 `LuaEnv` 乱序 `Dispose` 与 `Reset` 后 `AddLoader` 留存。 |
| **补丁与内置脚本一致性** | `ZLua~/patches/lua/lua-5.3/5.3.1.patch` 全部 10 个 hunk 与 `/dev/null` 新文件头校验 **0 错误**；`ZLua~/zlua-runtime/generated/BuiltinScripts.inc` 已与 `xluacompat.lua` 重新同步生成。 |

---

### Part A：ZXLua 二开问题清单（38 项 — 38 / 38 ✅ 已修复）

#### R2-A-Critical（17 项）

1. **R2-A-C1 · 循环 JIT 在检查容量前越界写入 `vregIsLuaReg[24]`**
   - 位置：[zlua_jit.cpp:639](ZLua~/zlua-vm/jit/zlua_jit.cpp#L639) · [zlua_jit_ir.h:179](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L179)
   - 根因：`LoopBuilder::Build` 在校验 `maxLuaReg <= kMaxVRegs (24)` 前即按 `p->maxstacksize` 写入 `ir->vregIsLuaReg[r]`，局部变量较多的普通 Lua 函数在回退前即栈越界写。
   - 修复：在任何按 `maxLuaReg` 写数组前先校验 `if (p->maxstacksize > kMaxVRegs) return false;`。

2. **R2-A-C2 · x86-64 `JOP_ADD_ZVEC3` 在 `v = v + v`（`dx == ax == bx`）时误发 `subps` 归零**
   - 位置：[zlua_jit_x64.cpp:760-780](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L760-L780)
   - 根因：同寄存器自加同时跳过 `dx != ax && dx == bx` 与 `dx != bx`，落入 `else` 分支无条件发射 `subps`，计算 `v - v = (0,0,0)`（Win64 与 SysV 均受影响）。
   - 修复：对 `JOP_ADD_ZVEC3` 改为 `if (dx == bx)` 直接 `addps(dx, ax)`，并在 `else` 中显式按 `op.op` 区分 `addps`/`subps`。

3. **R2-A-C3 · Win64 `EmitDirectCX64Bytes` 临时寄存器 `R10`/`R11` 覆盖活跃虚拟寄存器 `kMap[5..6]`**
   - 位置：[zlua_jit_x64.cpp:1372-1424](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L1372-L1424)
   - 根因：Win64 将 7 个易失寄存器全数映射到 `kMap[0..6]`（含 `R10`/`R11`），而乘法常量/大立即数/`DC_SUB_I64` 又直接借用 `R11`/`R10`，导致局部值被覆盖（`20 → 18`）及 `r6 = a - r6` 自清零。
   - 修复：Win64 映射收紧为 5 槽 `{ RCX, RDX, RAX, R8, R9 }`（`numRegs <= 5`），永久保留 `R10`/`R11` 为独立暂存寄存器。

4. **R2-A-C4 · `OP_MOVE` 循环临时寄存器别名复用及外层局部变量赋值丢失**
   - 位置：[zlua_jit.cpp:722-732, 795-836](ZLua~/zlua-vm/jit/zlua_jit.cpp#L722-L732)
   - 根因：`OP_MOVE` 对循环临时变量直接做 `regs[a] = src` 别名复用而不发拷贝，源变量随后被修改时读到新值（`4950 → 4987`、两变量交换错误）；向 `< forBaseReg` 外层局部变量赋常量/上值也未生成 IR 与更新 `vreg[a]`。
   - 修复：对 `OP_MOVE` 始终发射独立 `JOP_MOVE_*` / 物化立即数指令；对无法物化回外层局部变量的 `RS_CONST_*`/`JV_PTR` 等写操作拒绝编译回退解释器。

5. **R2-A-C5 · `JG_REG_F64` 无条件接受整数并强转 `double`，破坏 Lua 5.3 64 位整数类型与精度**
   - 位置：[zlua_jit.cpp:349-362](ZLua~/zlua-vm/jit/zlua_jit.cpp#L349-L362) · [zlua_jit_x64.cpp:547-563](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L547-L563) · [zlua_jit_arm64.cpp:635-653](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L635-L653)
   - 根因：浮点预热后编译的 `JG_REG_F64` 入口接受 `LUA_TNUMINT` 并直接转 `double`，再次传入 `9007199254740993` 连加 10 次从整数 `9007199254741003` 错变成浮点 `9007199254740992`。
   - 修复：`JG_REG_F64` 仅对明确存在浮点运算写入的累加器允许 `INT` 入口强转，或默认严格守卫 `LUA_TNUMFLT`（类型不匹配时回退解释器）。

6. **R2-A-C6 · `HoistUpvalObj`/`upvalTblGuarded` 复用漏验 `expectedMt`/`Table*` + `upvalTblGuarded[64]` 越界读写**
   - 位置：[zlua_jit.cpp:274, 414-420, 822-894](ZLua~/zlua-vm/jit/zlua_jit.cpp#L414-L420)
   - 根因：复用已提升上值槽时未核对新旧 `expectedMt`/`Table*`，且 `OP_GETTABUP` 未检查 `uvIdx < 64 && uvIdx < cl->p->sizeupvalues`，可致托管堆越界写/类型混淆与栈越界。
   - 修复：记录 `upvalObjMt[64]` 与 `upvalTblPtr[64]` 并在复用时严格比对；入口增加 `uvIdx` 边界检查。

7. **R2-A-C7 · `LoopBuilder::Build` 编译期未检 `zlua_shape_ver` 直接解引用已释放 `ic->ptrB`（Heap UAF）**
   - 位置：[zlua_jit.cpp:845-848, 920-923](ZLua~/zlua-vm/jit/zlua_jit.cpp#L845-L848)
   - 根因：Lua 表 `rehash` 释放旧 `Node[]` 仅递增 `zlua_shape_ver`（不递增 `zlua_ic_epoch`），JIT 编译期只检 `epoch` 即解引用 `ic->ptrB`。
   - 修复：解引用 `ic->ptrB` 前严格校验 `ic->ptrA != NULL && ((const Table*)ic->ptrA)->zlua_shape_ver == ic->u32A`（并校验上值表指针一致）。

8. **R2-A-C8 · `deoptRestartPc` 错算与未物化寄存器致 Deopt 调 `nil` 崩溃 / 双重副作用**
   - 位置：[zlua_jit.cpp:393, 722-732, 1029-1034, 1174](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1029-L1034)
   - 根因：外层本地接收者 `originPc == 0` 导致 `OP_SELF`+`OP_CALL` 预调用 Deopt 回跳至 `OP_CALL` 时 `base[a..a+3]` 仍为 `nil`；或回跳跨过已修改累加器/副作用指令造成重复执行；`OP_LOADK`/`OP_MOVE`/`OP_GETUPVAL` 未物化的活临时槽在 Deopt 后为 `nil`。
   - 修复：修正 `originPc` 计算并禁止 `deoptRestartPc` 跨过副作用/已写寄存器；仅当所有跨 Deopt 存活寄存器均可完整回写或由纯重放安全恢复时才允许编译。

9. **R2-A-C9 · JIT 外部 C# 调用缺少 `CallInfo` 栈帧、`catch(...)` 防护与重入 `zlua_ic_epoch` 失效（`std::terminate` / 栈溢出 / 悬空对象 UAF）**
   - 位置：[zlua_jit.cpp:690-698, 1480-1561](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1480-L1561) · [FastMetatable.cpp:1659, 2391-2529](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2391-L2529) · [DelegateMarshal.cpp:90-124](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L90-L124) · [ObjectRegistry.cpp:441-454](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L441-L454)
   - 根因：`UnwrapWeakRefDelegate` 位于 `try/catch` 之外；`zlua_jit_tramp_*` 仅捕 `Il2CppExceptionWrapper&` 漏 `catch(...)`；进入含外调循环未压 `ZLuaFastFrame`/检 `LUA_MINSTACK`；C# 回调重入 Lua 修改上值/表键或释放对象（`OnReleaseObjectUserData`）未递增 `zlua_ic_epoch`。
   - 修复：`UnwrapWeakRefDelegate` 与全部 7 个跳板全量 `try/catch (Il2CppExceptionWrapper&)` + `catch(...)`；在 `global_State` 增 `zlua_in_jit_loop` 计数并在 C# 重入 Lua / `OnReleaseObjectUserData` / userdata `lua_setmetatable` 时递增 `zlua_ic_epoch`；含外调循环在 `zlua_jit_exec_or_compile_loop` 外层压入轻量 `ZLuaFastFrame`。

10. **R2-A-C10 · 虚方法 / 接口 / 事件 / `arg0` / `List<T>` IC 仅守卫 Lua `metatable`（视图类型）而非具体 `Il2CppObject::klass`**
    - 位置：[FastMetatable.cpp:1786-1815, 1899-1902, 2015-2018, 2100-2251](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2100-L2251) · [lvm.cpp:64-169, 284-303, 391-425](ZLua~/zlua-vm/lvm.cpp#L64-L169) · [zlua_jit_x64.cpp:437-448](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L437-L448) · [zlua_jit_arm64.cpp:490-503](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L490-L503)
    - 根因：以 `Base`/`IFoo`/`IList`/`System.Object` 视图暴露的不同派生类共享同一 Lua `metatable`，导致虚调用调错子类重写、`arg0` 传错类型或未解包 `RawObject`、`IList` 将非 `List<T>` 对象按 `_items`/`_size` 偏移读写内存。
    - 修复：在 `ZLuaICSlot` 增加精确 `ptrF`（`expectedKlass`），在解释器与 JIT 入口一并校验 `*(void**)obj == expectedKlass`；`List<T>` IC 额外要求 `ud->viewKlass == klass` 并验证 `idx < items->max_length`；`OBJ` 参数 IC 拒绝 `System.Object`/`RawObject` 视图并核验精确 `arg0->klass`。

11. **R2-A-C11 · `ZLUA_IC_OBJ_METHOD`/`STATIC_METHOD` 缓存 `mt->zlua_index` 裸 `TValue*` 致 UAF + `OP_CALL` IC 缓存可回收 `CClosure*` 无失效致 ABA 误调**
    - 位置：[FastMetatable.cpp:1864-1871, 1971-1978, 2669-2789](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2669-L2789) · [TypeRegistryCommon.cpp:622-628](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L622-L628) · [lvm.cpp:304-309, 1801-1806, 2130-2144](ZLua~/zlua-vm/lvm.cpp#L2130-L2144) · [lgc.cpp:714-717](ZLua~/zlua-vm/lgc.cpp#L714-L717)
    - 根因：懒解析签名重载或静态嵌套类会 `lua_rawset` 触发 `mt->zlua_index` rehash 释放旧 `Node[]` 而未递增 `zlua_ic_epoch`；`xlua.tofunction` 生成的可回收 `CClosure` 释放后地址复用触发 `OP_CALL` IC 假命中。
    - 修复：`RawSetMethodOnIndexTable`/`RawSetMemberOnTables`/`FastMemberTableIndexMiss` 递增 `zlua_ic_epoch`，同时在方法 IC 中校验 `hvalue(&mt->zlua_index)->zlua_shape_ver`；为 `CClosure` 增加 1 字节 `zlua_ic_cached` 标志，在 `lgc.cpp:freeobj` 释放时递增 `zlua_ic_epoch`。

12. **R2-A-C12 · `OP_CALL` IC 填充期间在 Lua 帧无保护创建元表致 `L->stack` 重分配后 `ra`/`args`/`base` 悬空 UAF**
    - 位置：[lvm.cpp:2138-2169](ZLua~/zlua-vm/lvm.cpp#L2138-L2169) · [FastMetatable.cpp:2144-2147, 2238-2248](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2144-L2147)
    - 根因：冷填充期间调用 `GetOrCreateByValMetatableRef`/`EnsureByValMetatableRef` 在无 C `CallInfo` 保护下压栈分配表与触发 GC，可能扩容/缩容释放旧 `L->stack`。
    - 修复：`zlua_rt_populate_call_ic` 严格禁止分配 Lua 栈（改用只读 `TryGetCachedByValMetatableRef`，未就绪时返回 0 留待首次正常调用初始化后再填充），且 `lvm.cpp` 填充后刷新 `base`/`ra`。

13. **R2-A-C13 · 64 槽 `TString*` 键缓存双重 UAF（紧急 GC + `__gc` 重入驱逐）与 `Shutdown` 根泄漏**
    - 位置：[zlua_fastmt.cpp:494-509](ZLua~/zlua-vm/zlua_fastmt.cpp#L494-L509) · [XLuaCompatInternalCalls.cpp:734-788](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L734-L788) · [LuaEnv.cpp:224-261](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L224-L261)
    - 根因：`rootTbl` 未预分配数组槽导致 `luaH_setint` 紧急 GC 可清扫未锚定的 `ts`；`luaC_checkGC` 位于写入 `s_tblKeyLuaStrs` 之前，终结器重入覆盖 `rootTbl[slot+1]` 使外层缓存无根 `TString*`；`Shutdown` 未清 `s_tblKeyCsRoots`。
    - 修复：用 `lua_createtable(L, 64, 0)` 预分配数组槽，移除 `zlua_fast_intern_shortstr` 内 `luaC_checkGC`（改为锚定并先提交槽位），在 `LuaEnv::Shutdown()` 中清理全部 64 个托管根。

14. **R2-A-C14 · 内联 `Vec2`/`Vec3` 探测 `ProbeInlineVecFlags` 对 `in Vec3` (`byref`) 运算符崩 SIGSEGV、缺 `Explicit`/`Pack` 校验并在注册期执行用户副作用代码**
    - 位置：[StructMarshal.cpp:60-280](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L60-L280)
    - 根因：未验 `byref == 0`、`IsPublicMethod`、`!EXPLICIT_LAYOUT`、`minimumAlignment == 4 && (packingSize == 0 || packingSize >= 4)`，且对任意用户结构体试探性调用真实构造与运算符。
    - 修复：移除对任意用户结构体的试探性执行，改为严格布局/非-byref/公开方法校验 + 已知纯数学向量白名单（`UnityEngine.Vector2/3`、`System.Numerics.Vector2/3`、`Unity.Mathematics.float2/3`）。

15. **R2-A-C15 · `ldo.cpp` 零开销 C++ EH 未用 RAII 恢复 `L->errorJmp` + `lprefix.h` 破坏 macOS/Linux 编译 + `luaconf.h` `loslib_c` 破坏 iOS Lump 编译**
    - 位置：[ldo.cpp:58-64, 139-151, 506-813](ZLua~/zlua-vm/ldo.cpp#L139-L151) · [lprefix.h:14-20](ZLua~/zlua-vm/lprefix.h#L14-L20) · [luaconf.h:804-818](ZLua~/zlua-vm/luaconf.h#L804-L818) · [loslib.cpp:141-150](ZLua~/zlua-vm/loslib.cpp#L141-L150)
    - 根因：非 `lua_longjmp*` C++ 异常穿透 `luaD_rawrunprotected` 留下悬空栈指针 `L->errorJmp`；`lprefix.h` 定义 `_XOPEN_SOURCE 600` 未带 `_DARWIN_C_SOURCE`/`_DEFAULT_SOURCE` 隐藏 `MAP_ANONYMOUS`/`MAP_JIT`/`pthread_jit_write_protect_np`；IL2CPP 字母序 Lump 编译时 `luaconf.h` 守卫锁死致 `loslib.cpp` 直调 iOS 禁用 API `system()`。
    - 修复：`ldo.cpp` 引入 RAII 守卫恢复 `L->errorJmp`/`L->nCcalls`/`L->ci`/`L->errfunc`/`L->nny`；`lprefix.h` 补 `_DARWIN_C_SOURCE`/`_DEFAULT_SOURCE`；在 `loslib.cpp` 直接用 `#if defined(LUA_USE_IOS)` 保护 `os_execute`。

16. **R2-A-C16 · `DelegateBridgeCodgen` 与 `MarshalMeta::EnsureInlineVecTagSlow` 忽略 XML `LuaMarshalAs` 规则，在 `UnpackedValues` 返回时截断并破坏 Lua 栈**
    - 位置：[DelegateBridgeCodgen.cs:153-176, 360-528](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L360-L528) · [MarshalMeta.cpp:451-458](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L451-L458)
    - 根因：代码生成仅检查 CLR 特性而忽略 XML `MarshalAs`；`EnsureInlineVecTagSlow` 未检查 `meta->marshalType`，致 `zlua_fast_pcall_prim` 对 `Table`/`UnpackedValues`/`OpaqueValue` 走错封送并在 `c.nresults = 1` 时截断返回值。
    - 修复：`EnsureInlineVecTagSlow` 拒绝非 `Default`/`UserData` 或 `stackSlots != 1`；在 `MethodMarshalCtx` 预计算 `allDefaultMarshal` 门控 `zlua_fast_pcall_prim` 与直推/直弹快路径。

17. **R2-A-C17 · `LuaAppDomain.ActiveDomainId` 跨多 `LuaEnv`/`Reset`/`ShutdownForXLua` `__gc` 重入被毒化 + `Reset` 后 `AddLoader` 失效**
    - 位置：[XLuaBase.cs:24-33, 50-93](Runtime/Common/XLuaCompat/XLuaBase.cs#L24-L33) · [XLuaEnv.cs:48-78, 308-344](Runtime/Common/XLuaCompat/XLuaEnv.cs#L48-L78) · [LuaIl2CppAppDomain.cs:264-268](Runtime/Il2Cpp/LuaIl2CppAppDomain.cs#L264-L268)
    - 根因：`LuaBase` 构造覆盖 `ActiveDomainId`、`OnDomainReset` 仅更新单个 `s_activeEnv` 且未重新挂回 `_moduleLoaderDelegate`（致 `Reset` 后 `AddLoader` 注册模块无法 `require`）、`ShutdownForXLua` 在 `lua_close` 前清零 `ActiveDomainId` 易被 `__gc` 复活、多 `LuaEnv` 销毁撕裂共享 `lua_State` 与加载器链。
    - 修复：移除 `LuaBase` 构造对 `ActiveDomainId` 的写入并改用 `Interlocked.Exchange` 防并发双重释放；`ShutdownForXLua` 在 `finally` 中于 `lua_close` 后清零 `ActiveDomainId`；维护活跃 `LuaEnv` 列表使 `OnDomainReset` 同步刷新全部实例并重挂自定义加载器链、仅最后一个活跃宿主销毁时关闭底层状态。

#### R2-A-High（13 项）

| 编号 | 问题摘要 | 关键位置 | 修复方案 |
| :--- | :--- | :--- | :--- |
| **R2-A-H1** | 切换 `enableNativeJit`/`enableInlineMathStructs` 后 `zlua_vm_config.h` 保持旧值且安装检查不提示重装 | [LocalInstaller.cs:112-150, 482-507](Editor/LocalInstaller.cs#L112-L150) · [InstallFingerprint.cs:11-30](Editor/Utils/InstallFingerprint.cs#L11-L30) · [ZLuaConfWriter.cs:59-118](Editor/Utils/ZLuaConfWriter.cs#L59-L118) | 将两项纳入 `InstallFingerprintData` 并在 `ZLuaConfWriter.WriteOrRefreshLocalFromSettings` 同步刷新 `zlua_vm_config.h`。 |
| **R2-A-H2** | 使用 `zluavm-5.3`/`ZLuaVM`/`luajit-2.1.*` 别名导致构建前检查无限报需重装 | [LuaVersionUtil.cs:63-143](Editor/Utils/LuaVersionUtil.cs#L63-L143) · [LocalInstaller.cs:125, 330](Editor/LocalInstaller.cs#L125) · [BatchCommands.cs:42-49](Editor/BatchCommands.cs#L42-L49) | `ResolveConfiguredOrDefault` 与 `BatchCommands` 统一返回规范化的 `parsed.Id`。 |
| **R2-A-H3** | macOS Apple Silicon Hardened Runtime 限单一 `MAP_JIT` 区域导致 64 KiB 用满无法扩容；`CommitCode` 失败残留不可执行页 & `JitVec` OOM 越界 | [zlua_jit.cpp:88, 107-214](ZLua~/zlua-vm/jit/zlua_jit.cpp#L107-L214) · [zlua_jit_ir.h:30-45](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L30-L45) | macOS ARM64 进程级单次预留大块 `MAP_JIT` 区域子分配并支持池复用；`JitVec` 校验溢出返回 `bool`；`CommitCode` 失败不留活跃 slab 在 RW 态并用 `new (std::nothrow)`。 |
| **R2-A-H4** | 数值 `for` 循环外部变量 `i`（`R(forBaseReg + 3)`）赋值被 JIT 忽略（`300 → 3223`） | [zlua_jit.cpp:324-330, 699-701](ZLua~/zlua-vm/jit/zlua_jit.cpp#L699-L701) | 将 `preWriteMask` 拒绝掩码从 `7u << forBaseReg` 扩为 `0xFu << forBaseReg`。 |
| **R2-A-H5** | 10+ 处 IR 生成直接覆写 `ir->vregType[a]` 致 ARM64 `V8..V15` 高 64 位破坏及 Deopt 槽类型错乱 | [zlua_jit.cpp:594-1291](ZLua~/zlua-vm/jit/zlua_jit.cpp#L594) · [zlua_jit_arm64.cpp:399-476](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L399-L476) | 全部写入改走 `CheckAndSetVRegType`；ARM64 `LoadVec3`/`StoreVec3` 额外门控 `!ir.hasExternalCalls`。 |
| **R2-A-H6** | Roslyn 自动属性 `<Prop>k__BackingField` 绕过破坏 `new` 隐藏属性、枚举尺寸不匹配越界写及自定义/织入/`init` setter | [FastMetatable.cpp:181-206](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L181-L206) | 校验 `backing->parent == ctx->ownerKlass`、精确 `FieldType == pklass`、双 accessor 公开且非虚/非 `init`、并验证 `[CompilerGeneratedAttribute]`。 |
| **R2-A-H7** | `luaV_finishget`/`luaV_finishset` 仅 hop 0 检查密封元表/内联 `ZVEC`，代理表链式访问污染全局 `setterTable` 并泄漏裸 getter | [lvm.cpp:679-987](ZLua~/zlua-vm/lvm.cpp#L679-L987) | 将密封元表与 `ttis_zvec` 分发移入 `for (loop = 0; loop < MAXTAGLOOP; loop++)` 循环内部。 |
| **R2-A-H8** | `OP_GETTABLE` `needAnchor` (`A == B`) 在 `__index` 协程 `yield` 时每轮泄漏 `+1` 栈槽致栈溢出 | [lvm.cpp:1719-1735, 1447-1450](ZLua~/zlua-vm/lvm.cpp#L1719-L1735) | 在 `luaV_finishOp` 恢复 `L->top = ci->top` 并仅对 IC 候选对象启用 `needAnchor`。 |
| **R2-A-H9** | 静态表 IC 漏设 `h->zlua_ic_cached = 1` 且未验 `shape_ver`；JIT `EnsureLuaRegLoaded` 对小型非 ZLua userdata 堆越界读 | [lvm.cpp:244-254, 497-503](ZLua~/zlua-vm/lvm.cpp#L497-L503) · [zlua_jit.cpp:382-399, 422](ZLua~/zlua-vm/jit/zlua_jit.cpp#L382-L399) | `lvm.cpp:501` 设置 `h->zlua_ic_cached = 1` 并记录校验 `h->zlua_shape_ver`；JIT 校验 `mt->zlua_mt_kind != 0 && u->len >= offset + sizeof(void*)`。 |
| **R2-A-H10** | `xlua.metatable_operation` 未失效内联 `ZVEC` 快路径；`Udata` uservalue 截断 `ZVEC` `tt_`/`z_`；`zlua_vm_call_setter`/`indexer_set`/`xlua.access` 丢弃 `ZVEC` 写回 | [XLuaCompatLib.cpp:248-258, 547-605](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L547-L605) · [lobject.h:380-414](ZLua~/zlua-vm/lobject.h#L380-L414) · [lvm.cpp:463-530, 687-900](ZLua~/zlua-vm/lvm.cpp#L463-L530) · [zlua_fastmt.cpp:1007-1119](ZLua~/zlua-vm/zlua_fastmt.cpp#L1007-L1119) | 覆写元方法时清除 `vtype.flags` 并递增 `zlua_ic_epoch`、`.x/.y/.z` 门控 `mt->zlua_mt_kind != 0`；拓宽 `Udata::ttuv_` 并增 `user_z_`；setter/indexer 写回原槽，`xlua.access` 写内联 `ZVEC` 明确报错。 |
| **R2-A-H11** | `ZLUA_FAST_METATABLE == 0` 编译失败；`IsInlineVec3CandidateType` 漏拒 `ExplicitLayout` 致 12B `memcpy` 越界；`Lua2CSMarshalUnityVector2/3/4` 拒收 Lua 表；`xlua.cast` 同类型值类型多余装箱 | [zlua_vm_config.h:5-11](ZLua~/zlua-vm/zlua_vm_config.h#L5-L11) · [DelegateBridgeCodgen.cs:236-259, 363](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L236-L259) · [MarshalMeta.cpp:307-382](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L307-L382) · [XLuaCompatLib.cpp:150-172](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L150-L172) | `!ZLUA_FAST_METATABLE` 时强制关闭 `INLINE_VEC`/`NATIVE_JIT`；`IsInlineVec3CandidateType` 校验布局与偏移；Vector 封送支持 Lua 表回退；`XLuaCast` 同类型直接返回原值。 |
| **R2-A-H12** | `zlua_ud_freelist` 使 `sweepstep` 中 `g->GCestimate` 失步触发 `luaC_fullgc` 断言；`g->zlua_vtypes[i].mt` 未入 `markmt()` | [lgc.cpp:293-297, 722-736, 1059-1066](ZLua~/zlua-vm/lgc.cpp#L1059-L1066) | `sweepstep` 改按 `gettotalbytes(g)` 增量更新 `GCestimate`；`markmt()` 标记全部 `zlua_vtypes[i].mt`。 |
| **R2-A-H13** | Lua 5.1 兼容与集合遍历 4 项问题：有符号 `long` `2^53+1` 往返少 1；受保护元表 `pairs` 调 `rawget` 报错；非零下界 1D 数组 `pairs` 从 0 越界；含 `KeyValuePair` 混合 `ArrayList` 共享 `Object` 元表缓存误取 `.Key` 报错 | [PrimitiveMarshal.cs:217](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L217) · [PrimitiveMarshal.h:149](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.h#L149) · [xluacompat.lua:24-32, 275-317](ZLua~/lualib/xluacompat.lua#L24-L32) | Lua 5.1/5.2/LuaJIT 下对 `|v| > 2^53` 的 `Int64` 装箱保真；`pairs` polyfill 检查 `type(mt) == 'table'`；1D 数组遍历尊重 `GetLowerBound(0)`；`classify_userdata` 按运行时 `u:GetType()` 分类而非共享 `mt`。 |

#### R2-A-Medium（8 项）

- **R2-A-M1**：`Proto::zlua_jit_state` 与 DirectC 共享致互相拉黑 + `CodePool` 无容量上限/Deopt 抖动黑名单 + 字节码/常量边界检查（[zlua_jit.cpp:633-688, 1343-1571](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1343-L1571)、[zlua_fastmt.cpp:667-672](ZLua~/zlua-vm/zlua_fastmt.cpp#L667-L672)）。
- **R2-A-M2**：ARM64 `Asm::addImm`/`subImm`/`resolveAddr`/`mov` 潜在将 `SP` 与 `XZR` 混淆编码（[zlua_jit_arm64.cpp:143-150, 180-197, 233-248](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L143-L150)）。
- **R2-A-M3**：`OP_CALL` 向 `fasttm()` 传 `TM_CALL (23)` 触发断言；`zlua_fast_enter_frame`/`ZLUA_IC_CALL_CTOR_F3` 的 `ci->func` 非函数违背 `lua_getinfo` 断言（[lvm.cpp:188-193, 2156](ZLua~/zlua-vm/lvm.cpp#L2156)、[zlua_fastmt.cpp:242-257](ZLua~/zlua-vm/zlua_fastmt.cpp#L242-L257)）。
- **R2-A-M4**：`luaV_finishget` 与 `zlua_vm_call_indexer_*` 在 C 栈持有未锚定 GC 对象跨回调/GC（[lvm.cpp:781-822](ZLua~/zlua-vm/lvm.cpp#L781-L822)、[zlua_fastmt.cpp:1045-1113](ZLua~/zlua-vm/zlua_fastmt.cpp#L1045-L1113)）。
- **R2-A-M5**：内联 `ZVEC` 含 `NaN` 分量被接受为 Lua 表键，破坏 `pairs()`/`next()`（[ltable.cpp:494-510](ZLua~/zlua-vm/ltable.cpp#L494-L510)）。
- **R2-A-M6**：`xluacompat.lua` `bor2` 负数 `[Flags]` 枚举结果错误；`xlua.util.state` 对内联 `ZVEC` 静默失效（[xluacompat.lua:447-528](ZLua~/lualib/xluacompat.lua#L447-L528)）。
- **R2-A-M7**：HybridCLR 禁用后 `StrippedAotAssemblyDir.EnsurePopulated` 仍用旧缓存覆盖 ZLua 产物，且源 DLL 被占用拷贝失败仍返回 `true`（[StrippedAotAssemblyDir.cs:59-92](Editor/Utils/StrippedAotAssemblyDir.cs#L59-L92)）。
- **R2-A-M8**：`luaH_new` 先调 `setnodevector` 读未初始化 `zlua_shape_ver`（[ltable.cpp:447-452](ZLua~/zlua-vm/ltable.cpp#L447-L452)）、`set*value` 补初始化 `TValue::z_`（[lobject.h:225-316](ZLua~/zlua-vm/lobject.h#L225-L316)）、`zlua_ic_try_get/set` 非对齐读写改 `memcpy`（[lvm.cpp:235-448](ZLua~/zlua-vm/lvm.cpp#L235-L448)）、`zlua_fast_pcall_prim` OOM 改推 `G(L)->memerrmsg`（[zlua_fastmt.cpp:710](ZLua~/zlua-vm/zlua_fastmt.cpp#L710)）、`ZLUA_IC_CALL_CTOR_F3` 限定表 `__call`（[FastMetatable.cpp:2135-2164](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2135-L2164)）、`loadlib.cpp` 加 `WIN32_LEAN_AND_MEAN`/`NOMINMAX` 并排除 Xbox/UWP 的桌面 API 与 JIT（[loadlib.cpp:150](ZLua~/zlua-vm/loadlib.cpp#L150)、[luaconf.h:50](ZLua~/zlua-vm/luaconf.h#L50)、[zlua_vm_config.h:14](ZLua~/zlua-vm/zlua_vm_config.h#L14)）。

---

### Part B：ZLua 原生核心问题清单（8 项 — 8 / 8 ✅ 已修复）

| 编号 | 严重度 | 问题摘要 | 关键位置 | 修复方案 |
| :--- | :---: | :--- | :--- | :--- |
| **R2-B-C1** | Critical | Lua 5.3.1 补丁多个 hunk 行号与行数格式错误（含新文件 `@@ -0,2 +217,92 @@`），无法应用到 5.3.1 源码 | [5.3.1.patch:9-413](ZLua~/patches/lua/lua-5.3/5.3.1.patch#L9-L413) | 逐 hunk 修正精确旧/新行号与计数（新文件改为 `@@ -0,0 +1,N @@`）并校验标准 unified diff 格式。 |
| **R2-B-H1** | High | IL2CPP `LuaMethod.Dispose` 非原子竞争致双 `luaL_unref` 破坏注册表空闲链表，且 `GetStateForInvoke` 未检 `disposed` | [LuaMethod.cs:34, 56-64](Runtime/Il2Cpp/LuaMethod.cs#L34) · [MarshalDefs.h:367](ZLua~/zlua-runtime/marshal/MarshalDefs.h#L367) · [LuaEnv.h:60-68](ZLua~/zlua-runtime/lvm/LuaEnv.h#L60-L68) | 改为 `int _disposed` + `Interlocked.Exchange`（同步 `MarshalDefs.h` `int32_t disposed`），在 `GetStateForInvoke` 拒绝已释放句柄。 |
| **R2-B-H2** | High | `LuaMonoAppDomain.CreateEnv` 异常时缺回滚，将 `_luaEnv` 与 `ActiveDomainId` 锁死在半初始化态 | [LuaMonoAppDomain.cs:71-91](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L71-L91) | 包裹 `try/catch { ShutdownState(); throw; }`。 |
| **R2-B-H3** | High | `TypeRegistry::GetClassFromTypeTable` 调 `lua_getfield` 触发 `__index` 且未验 `LUA_TLIGHTUSERDATA`，致 `xlua.type` 污染命名空间/崩溃 | [TypeRegistry.cpp:154-162](ZLua~/zlua-runtime/mt/TypeRegistry.cpp#L154-L162) | 改用 `lua_rawget` 并严格校验 `lua_type(L, -1) == LUA_TLIGHTUSERDATA`。 |
| **R2-B-H4** | High | `CommonPaths`、`BuiltinScripts.cs`、`EmmyLuaDebugger.cs` 硬编码 `Packages/com.code-philosophy.zlua`，破坏 UPM Git/Registry/`file:` 安装 | [CommonPaths.cs:48-149](Editor/CommonPaths.cs#L48-L149) · [BuiltinScripts.cs:40-91](Runtime/Mono/Lvm/BuiltinScripts.cs#L40-L91) · [EmmyLuaDebugger.cs:61-65](Runtime/Mono/Lvm/EmmyLuaDebugger.cs#L61-L65) | 通过 `PackageInfo.FindForAssembly` 解析包根目录并保留回退路径。 |
| **R2-B-M1** | Medium | `TypeRegistryCommon.cpp:953` 向 `Field::StaticSetValue` 传栈地址 `Il2CppObject**` 而非 `Il2CppObject*`（且 `MetaBinding.cpp:1309` 未判 `static_fields` 空指针） | [TypeRegistryCommon.cpp:944-958](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L944-L958) · [MetaBinding.cpp:1304-1310](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1304-L1310) | 引用/指针字段解引用 `*(void**)buf` 再传 `StaticSetValue`；`MetaBinding.cpp` 判空 `static_fields`。 |
| **R2-B-M2** | Medium | `MethodOverloadResolver` 与 `ArrayMarshal::LooksLikeArrayUserData` 对非 ZLua userdata 抛异常中断重载评分 | [MethodOverloadResolver.cpp:156-333](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L156-L333) · [ArrayMarshal.cpp:324-336](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L324-L336) · [InstanceTarget.cpp:49-72](ZLua~/zlua-runtime/mt/InstanceTarget.cpp#L49-L72) | 新增不抛异常的 `InstanceTarget::TryGetUserDataInfo` 供重载评分与数组探测调用。 |
| **R2-B-M3** | Medium | `MetadataUtil::IsPublicProperty` 恒返 `true` 且 `MetaBinding::RegisterProperties` 暴露 `private set`/`get`/`init`（IL2CPP 与 Mono 分裂） | [MetadataUtil.h:186-196](ZLua~/zlua-runtime/utils/MetadataUtil.h#L186-L196) · [MetaBinding.cpp:1344-1392](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1344-L1392) | 修正 `IsPublicProperty` 并在 `RegisterProperties` 分别按 `includeNonPublic \|\| IsPublicMethod` 校验 `get`/`set`（并过滤 `init`）。 |

---

## 历史审核记录 · `bbac7fa`

- **审查基线**：`main` 分支 `bbac7fa`（基于上游 `focus-creative-games/zlua` `53c47d0` + ZXLua 28 个提交）
- **审查日期**：2026-12-10
- **修复状态**：**109 / 109 全部修复并验证通过**（Part A `51/51` + Part B `58/58`，提交区间 `80a7920..411f84f`，共 35 个原子提交）
- **审查范围**：全仓库 100% 代码面，严格按归属拆分为 **Part A：ZXLua 二开修改** 与 **Part B：ZLua 原生核心** 两大模块，覆盖 Mono 运行时、IL2CPP C++ 运行时、Lua 5.1–5.5 / LuaJIT VM 补丁、C# xLua 兼容层、Lua 内置脚本及 Editor CppCodeGen / Installer / BuildProcessors / MonoHooks。

---

## 0. 审计总览

### 0.1 严重度与模块归属统计

| 模块归属 | Critical（崩溃/内存破坏/ABI 错乱） | High（严重功能失效/UB/跨端分裂） | Medium（边界缺陷/泄漏/隐蔽问题） | Low（契约/工程细节） | 合计 | 修复进度 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Part A：ZXLua 二开修改**（`53c47d0..bbac7fa`） | **14** | **17** | **14** | **6** | **51** | **51 / 51 ✅** |
| **Part B：ZLua 原生核心**（上游 `53c47d0`） | **19** | **19** | **12** | **8** | **58** | **58 / 58 ✅** |
| **全仓库总计** | **33** | **36** | **26** | **14** | **109** | **109 / 109 ✅** |

### 0.2 修复后全量验证矩阵

| 验证维度 | 环境与结果 |
| :--- | :--- |
| Unity 4 个 C# 程序集构建 | `ZLua.Common`、`ZLua.Mono`、`ZLua.Il2Cpp`、`ZLua.Editor` 全部 Release 构建 **0 错误**（Mono/Common/Editor 0 警告）。 |
| IL2CPP 全部 47 个 C++ 运行时文件 | MSVC `/W3` 编译 `ZLua~/zlua-runtime/` 全量 47 个 `.cpp` 文件，**0 错误、0 警告**。 |
| Mono 全量回归测试 × 5 种 Lua 版本 | 默认无宏（Lua 5.5）、`ZLUA_LUA_5_5`、`ZLUA_LUA_5_4`、`ZLUA_LUA_5_3`、`ZLUA_LUA_5_1` 共 5 种构建全部 **23 / 23 通过（0 失败）**，覆盖 `RawObject`、`uint64` 64 位无损、`List`/`Dict` 表转换、有界 1D `T[*]` 数组、UTF-8 P/Invoke、接口继承链、泛型/AutoLayout Blittable 结构体 IL 拷贝、不可变常量/枚举、`xlua.util`、Lua 5.1 `pairs`、Lua 5.5 GC 调参等全部回归项。 |
| Unity 2022.3.60f1 IL2CPP Release 实机 Player & 基准 | 全流程 `BuildIl2Cpp.Install` → `BuildIl2Cpp.GenerateAndBuild` → `BenchZXLua.exe` 实机运行 **`DONE_OK`**，全部功能与边界断言（`csEdge=True`）通过；23 项基准 **全部 0.0 B GC**，核心热路径无回退（实例字段读 11.2 ns、实例方法 20.7 ns、C#→Lua 委托 20.7 ns、`LuaTable.Get/Set<int>` 17.8 / 17.0 ns、`LuaFunction.Func<int,int,int>` 25.1 ns）。 |
| 内置 Lua 脚本一致性 | `ZLua~/zlua-runtime/generated/BuiltinScripts.inc` 已升级为 `unsigned char[]` 字节数组并与 `globals.lua` / `zlualib.lua` / `xluacompat.lua` 保持严格同步。 |

---

# Part A：ZXLua 二开修改问题清单（`53c47d0..bbac7fa`，共 51 项）

## A-Critical（14 项 — 内存安全 / 堆破坏 / 进程崩溃 / ABI 损坏）

### A-C1. Lua 5.3 V3 快路径与 `zlua_fast_prepare_call` 缺少栈空间检查与 `L->ci->top` 维护（重入触发堆越界写）
- **位置**：[5.3.3.patch:584-599](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L584-L599) · [5.3.3.patch:836-844](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L836-L844) · [5.3.3.patch:898-1083](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L898-L1083) · [DelegateBridgeCodgen.cs:357-383](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L357-L383)
- **根因**：
  1. `zlua_fast_prepare_call` 直接写入 `base[0..1]` 并设置 `L->top = base + 2`，**从未检查 `L->stack_last - base` 或更新 `L->ci->top`**；生成桩随后继续推送 N 个参数也未调用 `lua_checkstack`。
  2. 5 个 V3 VM 钩子（`zlua_vm_try_fast_call`、`getter`/`setter`、`indexer_get`/`set`）在调用任意 C# 代码前**未压入 C `CallInfo`**，仍停留在 Lua 字节码帧（`isLua(L->ci) == 1` 且 `L->top == L->ci->top`，剩余余量最少仅 `EXTRA_STACK == 5`）。若 C# 侧重入 Lua（触发 Lua 委托、`LuaTable` 或抛错压栈）超过 5 槽即直接写穿 `L->stack + L->stacksize` 造成堆缓冲区溢出。
  3. `zlua_fast_alloc_blittable` 同样无栈检查即 `L->top++`，且在 [StructMarshal.h:43-47](ZLua~/zlua-runtime/marshal/StructMarshal.h#L43-L47) 初始化 `ByValUserDataHeader` 和负载前先调用了 `luaC_checkGC(L)`。
- **触发场景**：Lua 调用栈接近 `L->stack_last` 时通过 V3 快路径调用 C# 方法/setter，C# 内回调一个 4 参 Lua 委托（`2 + 4 = 6 > EXTRA_STACK`）直接覆写堆内存。
- **修复建议**：`zlua_fast_prepare_call(L, errRef, funcRef, nargs)` 显式执行 `luaD_checkstack(L, nargs + 4)` 并维护 `L->ci->top`；V3 VM 钩子在调用可能重入的 C# 方法前压入轻量 C `CallInfo` 或保证 `LUA_MINSTACK` 栈余量；`zlua_fast_alloc_blittable` 先检栈并初始化 header+payload 后再 `luaC_checkGC`。

### A-C2. `FastMetatable` & `MetaBinding` 对装箱值类型虚调用传错 `this` + `InvokeEventAccessor` 崩溃 + 漏检 FGS 桩
- **位置**：[FastMetatable.cpp:401-407](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L401-L407) · [FastMetatable.cpp:637-643](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L637-L643) · [FastMetatable.cpp:855-867](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L855-L867) · [MetaBinding.cpp:119-140](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L119-L140)
- **根因**：
  1. 当引用类型/接口声明的虚方法（如 `System.Object.GetHashCode()`，归入 `InstRef_Void_RetI4`）在装箱结构体（`StructByObj`）上经 `Object::GetVirtualMethod(self, m)` 解析出值类型重写方法时，`m->methodPointer` 期望**解箱负载指针** `(uint8_t*)self + sizeof(Il2CppObject)`（`m->virtualMethodPointer` 才是解箱 thunk），直传 `Il2CppObject* self` 会把 `klass`/`monitor` 当结构体字段读写。
  2. `InvokeEventAccessor` 对 `StructByObj` 事件经 `ctx->resolveThis` 拿到**已解箱指针**，若访问器为虚方法（如接口事件），第 123 行将该解箱指针强转回 `Il2CppObject*` 传给 `Object::GetVirtualMethod` 直接段错误；反之接口视图上的装箱结构体未解箱。
  3. 虚解析后漏检 `m == nullptr || ZLuaIsAnUnresolvedCallStubWasNotFound(m->methodPointer)`，在 Unity 2022.3+/Unity 6 FGS 泛型子类重写虚方法时直调未解析桩崩出 `ExecutionEngineException`。
- **触发场景**：`object o = new MyStruct { Name = "a" };` 在 Lua 中调 `o:GetHashCode()`；装箱 struct 访问接口事件；FGS 泛型子类重写虚方法/属性/索引器。
- **修复建议**：虚解析后统一检测 `m == nullptr || ZLuaRequiresGenericInvoke(m) || m->methodPointer == nullptr || ZLuaIsAnUnresolvedCallStubWasNotFound(m->methodPointer)` 及 FGS 签名；若 `Class::IsValuetype(m->klass)` 则回退或走 `m->virtualMethodPointer` / 解箱 `self`；`InvokeEventAccessor` 分离原始 `Il2CppObject*` 与解箱目标。

### A-C3. `FastMetatable` & `MetaBinding` 将 `ref T` / `ref readonly T` 返回属性和方法误判为值返回
- **位置**：[FastMetatable.cpp:64-66](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L64-L66) · [FastMetatable.cpp:139-191](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L139-L191) · [MetaBinding.cpp:388-555](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L388-L555)
- **根因**：C# `ref T` 属性/方法返回值的 `type->byref == 1`，`type->type` 仍为原类型且 `marshalType == Default`。`FastMetatable` 与 `PopulateFastCallSig` 未检查 `type->byref`，把返回指针 `T*` 的函数强转为返回 `int32`/`float`/`BlitF3`，导致返回截断地址、垃圾浮点或 `sret` ABI 栈破坏。
- **触发场景**：`public ref int Val => ref _v;`、`public ref float F => ref _f;`、`public ref Vector3 GetPos(Vector3 v)`。
- **修复建议**：在 `PopulateDirectFastInfo` 和 `PopulateFastCallSig` 入口立即拒绝 `type->byref != 0`。

### A-C4. `xlua.access`（IL2CPP）向 `Field::SetValue` / `StaticSetValue` 传入栈指针 `Il2CppObject**` 致堆/GC 破坏 + 写 `const` 字段越界
- **位置**：[XLuaCompatLib.cpp:258-286](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L258-L286)
- **根因**：`Field::SetValue`/`StaticSetValue` 对引用类型和指针类型要求 `value` **本身就是 `Il2CppObject*`**（非 `Il2CppObject**`）。`XLuaAccess` 把 `TypedMarshal::PopByType` 写入 `alloca` 栈缓冲 `buf` 后，直接传 `buf` 给 `StaticSetValue(field, buf)`（269 行）和 `SetValue(obj, field, buf)`（280 行），把**失效 C 栈地址**写进托管字段！此外未拒 `IsStaticLiteralField`（`const` 字段 `offset == -1` 越界写）。
- **触发场景**：`xlua.access(obj, "privateStr", "hello")`、`xlua.access(CS.MyType, "staticList", list)`、`xlua.access(CS.MyType, "ConstVal", 1)`。
- **修复建议**：写静态字段前拒绝 `IsStaticLiteralField`；传参改为 `(IsReferenceType(fieldType) || IsPointerType(fieldType)) ? *(void**)buf : buf`。

### A-C5. `StringMarshal::PopFromRawUtf8` 短字符串缓存写 `AllocateFixed` 缺少 GC 写屏障（Incremental GC 下 UAF）
- **位置**：[StringMarshal.cpp:64-66](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L64-L66) · [StringMarshal.cpp:197-203](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L197-L203)
- **根因**：`s_shortStrRoots` 由 `GarbageCollector::AllocateFixed`（`GC_MALLOC_UNCOLLECTABLE`）分配在 GC 堆上，第 199 行裸赋值 `roots[slotIdx] = managed;` 无写屏障。Unity Incremental GC 染黑该块后存入的新生白色 `Il2CppString*` 会被清扫，下次缓存命中返回已释放指针。
- **修复建议**：改用 `il2cpp::gc::WriteBarrier::GenericStore(&roots[slotIdx], managed);`，并在 `ClearScratch` 清零时走写屏障。

### A-C6. 生成的委托桥遗漏按值 `OpaqueValue` 参数的 `OpaqueParameterScope` 清理（C++ 栈 UAF）
- **位置**：[DelegateBridgeCodgen.cs:158-168](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L158-L168) · [DelegateBridgeCodgen.cs:252-276](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L252-L276) · [DelegateBridgeCodgen.cs:352-355](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L352-L355) · [LuaMarshalAsValidation.cs:509](Runtime/Mono/Xml/LuaMarshalAsValidation.cs#L509) · [MarshalMeta.cpp:712](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L712)
- **根因**：生成器只在出现 `IsByRef` 或 `TypedReference` 时才发射 `OpaqueParameterScope`，遗漏了按值参数通过特性、类型特性、XML 规则或共享同签名桩生效为 `LuaMarshalType.OpaqueValue` 的情形。调用返回后参数栈地址 `&param` 残留在 `s_opaqueParameterDataStack` 既永久泄漏又导致事后访问悬空栈内存。
- **修复建议**：通用委托回退桩无条件保留 `OpaqueParameterScope`（经 `b207f1d` 优化仅 2 条标量指令），且共享 `stubName` 含非默认 `MarshalAs` 时禁用 `canFastPrimPcall`。

### A-C7. 旧 `LuaTable` / `LuaFunction` 缺少 `domainId` 可能释放新状态存活引用 + `g_domainId` 跨线程 Data Race
- **位置**：[XLuaBase.cs:10-57](Runtime/Common/XLuaCompat/XLuaBase.cs#L10-L57) · [IXLuaCompatRuntime.cs:31](Runtime/Common/IXLuaCompatRuntime.cs#L31) · [LuaMonoAppDomain.cs:304-305](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L304-L305) · [XLuaCompatInternalCalls.cpp:421-434](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L421-L434) · [LuaEnv.cpp:59](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L59)
- **根因**：`LuaBase` 仅保存整数 `luaReference`，未记录创建时的状态身份 `domainId`。`Reset` 或重建 `LuaEnv` 后，新注册表复用同编号；旧对象 `Dispose()` 或 GC 终结时（IL2CPP 还在终结器线程无锁读取非原子 `g_domainId`，产生 C++ 数据竞争并盖上新 `domainId`），最终 `luaL_unref` 释放掉新 `LuaEnv` 正在使用的存活引用。`EnsureNotDisposed()` 也未验证状态身份。
- **修复建议**：在 `IXLuaCompatRuntime` 暴露 `GetDomainId()`，`LuaBase` 构造时捕获 `_domainId`，访问、主动释放和终结路径均传入并在锁内校验 `domainId == g_domainId`。

### A-C8. `XLuaFunction.Action<T...>` / `Func<T..., TResult>` 快路径在 IL2CPP AOT 缺闭合委托桥接时直接崩溃（无回退）
- **位置**：[XLuaFunction.cs:27-294](Runtime/Common/XLuaCompat/XLuaFunction.cs#L27-L294) · [XLuaFunction.cs:333-369](Runtime/Common/XLuaCompat/XLuaFunction.cs#L333-L369) · [XLuaFunction.cs:397-429](Runtime/Common/XLuaCompat/XLuaFunction.cs#L397-L429) · [DelegateBridgeCodgen.cs:80-109](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L80-L109)
- **根因**：IL2CPP `DelegateBridge::Resolve` 按完整程序集+闭合委托类型精确查表，`DelegateBridgeAnalyzer` 仅对 AOT 程序集内直接存在的闭合 `TypeSpec` 生成桩。业务调用 `fn.Action<MyEntity>(e)` 仅产生方法泛型实参 `MethodSpec`，无闭合 `Action<MyEntity>` 桩；`XLuaFunction` 直接抛出 `"Delegate bridge not found"` 而无 `Runtime.FunctionCall` 回退（Mono Editor 正常、IL2CPP Player 崩溃）。
- **修复建议**：改为 `TryGetOrCreateDelegate<TDelegate>`（对缺失桥接缓存哨兵避免重复查找），缺失时平滑回退 `Runtime.FunctionCall(...)`。

### A-C9. `XLuaFunction` 委托缓存用 `is`（协变/逆变）而非精确类型比较，破坏封送并绕过 `FastDelegateEligibility`
- **位置**：[XLuaFunction.cs:43](Runtime/Common/XLuaCompat/XLuaFunction.cs#L43) · [L74](Runtime/Common/XLuaCompat/XLuaFunction.cs#L74) · [L106](Runtime/Common/XLuaCompat/XLuaFunction.cs#L106) · [L139](Runtime/Common/XLuaCompat/XLuaFunction.cs#L139) · [L173](Runtime/Common/XLuaCompat/XLuaFunction.cs#L173) · [L203](Runtime/Common/XLuaCompat/XLuaFunction.cs#L203) · [L234](Runtime/Common/XLuaCompat/XLuaFunction.cs#L234) · [L266](Runtime/Common/XLuaCompat/XLuaFunction.cs#L266) · [L336](Runtime/Common/XLuaCompat/XLuaFunction.cs#L336)
- **根因**：`(Func<string>) is Func<object>` 为 `true`（绕过 `FastDelegateEligibility<object>.ReturnEligible == false`），`(Action<Array>) is Action<byte[]>` 与 `(Action<Base>) is Action<Derived>` 也为 `true`，导致同函数先后按不同泛型签名调用时命中错误委托桩、破坏返回值/参数封送语义。
- **修复建议**：全部 9 处改为精确类型判断 `_cachedDelegate != null && _cachedDelegate.GetType() == typeof(...)`。

### A-C10. 表访问及托管回调中未受保护的 Lua C API 调用可终止宿主进程 + `PushTableAndGetFieldByIl2CppString` 空指针崩溃
- **位置**：[XLuaTable.cs:21-136](Runtime/Common/XLuaCompat/XLuaTable.cs#L21-L136) · [XLuaCompatRuntimeMono.cs:189](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L189) · [XLuaCompatInternalCalls.cpp:460](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L460) · [L478-L506](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L478-L506) · [XLuaCompatLib.cs:288](Runtime/Mono/Lvm/XLuaCompatLib.cs#L288) · [L426](Runtime/Mono/Lvm/XLuaCompatLib.cs#L426) · [L857](Runtime/Mono/Lvm/XLuaCompatLib.cs#L857) · [TypeRegistry.cs:73](Runtime/Mono/Mt/TypeRegistry.cs#L73)
- **根因**：
  1. C# 主动调用 `LuaTable.Get`/`Set`/`GetInPath`/`SetInPath` 时，两个后端都在无 `lua_pcall` 保护边界下直调 `lua_gettable`/`lua_settable`/`lua_next`；传入 `null`/`NaN` 键或触发抛错的 `__index`/`__newindex` 元方法会进入 Lua 默认 panic（`abort()` 终止进程），重入时则跨托管/C++ RAII 帧 `longjmp`。
  2. IL2CPP `TableTryGet*ByStringInternal` 对 `key == nullptr` 落入 `PushTableAndGetFieldByIl2CppString`，第 484 行直接 `StringUtils::GetChars(key)` 空指针 SIGSEGV。
  3. Mono `XLuaCompatLib`（`LoadAssembly`/`Access`/`UInt64Parse`）直调原生 `luaL_checkstring` 绕过 `LuaCallbackGate`；`TypeRegistry.GetTypeFromTypeTable` 调 `lua_getfield` 而非 `lua_rawget`。
- **修复建议**：入口拦截 `null`/`NaN` 键；非 raw 表访问在轻量原生受保护调用中执行并转为 `XLua.LuaException`；Mono 回调改用 `lua_type` + `LuaCallbackBoundary.ToLuaError`；`GetTypeFromTypeTable` 改用 `lua_rawget`。

### A-C11. `xlua.get_generic_method`（IL2CPP）空指针崩溃 + 泛型实参数量/约束未校验致 IL2CPP 膨胀越界读
- **位置**：[MetadataUtil.h:285-288](ZLua~/zlua-runtime/utils/MetadataUtil.h#L285-L288) · [XLuaCompatLib.cpp:406-431](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L406-L431) · [MetadataUtil.cpp:360-393](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L360-L393)
- **根因**：闭合泛型类上的开放泛型方法（如 `List<int>.ConvertAll<TOutput>`）其 `is_inflated == true` 但 `context.method_inst == nullptr`，`GetMethodGenericParameterCount` 无条件解引用致立即 SIGSEGV；`InvokeGenericMethodFactory` 与 `FindTypeAcrossAssemblies` 均未校验泛型参数个数与约束，实参不足时 IL2CPP 膨胀越界读 `type_argv`。
- **修复建议**：`GetMethodGenericParameterCount` 判空 `method_inst` 并回退读 `methodDefinition` 容器；两处严格校验 arity 与约束。

### A-C12. `ObjectMarshal::Pop` 新增快路径未验 `LUA_TUSERDATA` 直接解引用 `lua_touserdata`（`lightuserdata` 立即 SIGSEGV）
- **位置**：[ObjectMarshal.cpp:130-145](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L130-L145)
- **根因**：`lua_touserdata` 对 `LUA_TLIGHTUSERDATA` 返回非空编码句柄（如 `0x0000000100000000`），新增快路径未检查 `lua_type == LUA_TUSERDATA` 直接解引用 `fastHdr->kind` 立即段错误。
- **修复建议**：解引用前严格验证 `lua_type(L, objIndex) == LUA_TUSERDATA` 及长度/元表标记。

### A-C13. `SetChunkEnv` / `LuaFunction.SetEnv` 会改写闭包捕获的数据并在 Lua 5.2+ 污染兄弟闭包 `_ENV`（Mono 实测复现）
- **位置**：[XLuaCompatRuntimeMono.cs:1069-1096](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1069-L1096) · [XLuaCompatInternalCalls.cpp:58-85](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L58-L85) · [L1268-L1274](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1268-L1274)
- **根因**：
  1. `envUpIdx` 默认为 `1`；找不到 `_ENV` 时仍写入第 1 个上值，Lua 5.3/5.5 实测只捕获数字 `42` 的闭包调用 `SetEnv` 后返回值被篡改成 `LuaTable`。
  2. Lua 5.2+ `FunctionSetEnvInternal` 直接 `lua_setupvalue` 修改共享上值单元（未用 `lua_upvaluejoin` 独立化），实测两函数共享 `_ENV` 时修改其一会导致另一函数失去原 `_G`。
  3. Lua 5.1/LuaJIT 分支未验 `envTableRef <= 0`，把 `nil` 传入 `lua_setfenv`。
- **修复建议**：校验 `envTableRef > 0`；找不到 `_ENV` 时保留已有捕获值（仅对刚加载且剥离符号的主 chunk 回退到第 1 个空名上值）；对已有闭包通过 `lua_upvaluejoin` 独立重绑 `_ENV`。

### A-C14. IL2CPP 首个 `LuaEnv` 跳过帧泵注册和状态关闭
- **位置**：[2022.3.0.patch:58](ZLua~/patches/libil2cpp/2022.3/2022.3.0.patch#L58) · [LuaAppDomain.cpp:130-133](ZLua~/zlua-runtime/lvm/LuaAppDomain.cpp#L130-L133) · [XLuaEnv.cs:41-51](Runtime/Common/XLuaCompat/XLuaEnv.cs#L41-L51)
- **根因**：IL2CPP 启动补丁在托管代码执行前已在 `libil2cpp/vm/Runtime.cpp` 调用 `zlua::LuaAppDomain::Initialize()` 创建了原生 `lua_State*`，而 `LuaAppDomain::IsInitialized()` 仅检查 `LuaEnv::GetState() != nullptr`（未区分原生预创建与托管宿主 `s_hostInitialized`）。只使用 `new XLua.LuaEnv()` 初始化的 Player 中，首个 `LuaEnv` 会直接走 `else` 复用分支：**跳过 `LuaAppDomain.EnsureFramePump()` 导致终结引用无法自动逐帧回收，并将 `_ownsRuntimeLifecycle` 置 `false` 导致 `Dispose()` 永不关闭状态，重建 `LuaEnv` 仍残留旧全局变量**。
- **修复建议**：分别跟踪原生状态是否存在与托管宿主生命周期所有权，确保首个托管 `LuaEnv` 始终注册帧泵并接管生命周期。

---

## A-High（17 项 — 严重功能失效 / ABI 风险 / 跨端不一致）

| 编号 | 问题摘要 | 关键位置 | 根因与影响 | 修复方向 |
| :--- | :--- | :--- | :--- | :--- |
| **A-H1** | `ExtractRefSelf` 漏验类型兼容性 + `zlua_ud_freelist` 复用未清零 | [FastMetatable.cpp:797-815](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L797-L815) · [5.3.3.patch:82-98](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L82-L98) | `local f = a.Method; f(b)` 对不兼容对象直接执行导致堆破坏/虚表越界；`zlua_ud_freelist` 未清零使外部短 userdata 残留旧 `klass` 指针触发类型混淆。 | 校验 `uvalue(&a)->len` 与 `IsAssignableFrom`；freelist 回收/分配时清零 header。 |
| **A-H2** | `BlitF2/F3/F4` 在 `Explicit` / `Pack < 4` 结构体上 ABI 错乱 | [MetaBinding.cpp:342-368](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L342-L368) · [FastMetatable.cpp:968-986](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L968-L986) | `DetectAllFloatStructCount` 未拒绝 `EXPLICIT_LAYOUT` 和 `packingSize < 4`；在 ARM64/ARMv7-hf/x86-64 SysV 上 IL2CPP 生成 `union`/`pack(1)` 非 HFA，按浮点寄存器传递直接错乱崩溃。 | 拒绝 `EXPLICIT_LAYOUT` 并要求 `minimumAlignment == 4 && (packingSize == 0 \|\| packingSize >= 4)`。 |
| **A-H3** | `zlua_vm_try_fast_call` 在 `retTag == 5` 路径先 `luaC_checkGC` 后更新 `L->top` | [5.3.3.patch:920-926](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L920-L926) | C 帧多返回值调用时，`luaC_checkGC` 触发的 `__gc` 终结器覆写已填充的 `nil` 槽位。 | 将 `L->top` 更新移至 `luaC_checkGC(L)` 之前。 |
| **A-H4** | 4 参结构体构造快路径（`Vector4`/`Color`/`Quaternion`/`Rect`）成为死代码 | [5.3.3.patch:867-875](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L867-L875) · [FastMetatable.cpp:1278-1315](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1278-L1315) | `__call` 前置类型表使 4 参构造 `nargs == 5`，被第 874 行 `if (nargs > 4) return 0;` 永久拦截。 | 放宽至 `nargs <= 5`（至少对 `zlua_fast_call_struct_ctor`）。 |
| **A-H5** | `FastMetatable` `extern "C"` 钩子中 `ExtractStringArg` 位于 `try/catch` 之外 | [FastMetatable.cpp:1162-1185](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1162-L1185) · [L1350-L1398](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1350-L1398) | `String::NewUtf16` 抛托管异常（如 OOM）逃逸 C Lua 帧致 `std::terminate()`。 | 将 `ExtractStringArg` 移入 `try` 块内。 |
| **A-H6** | `xlua.release(obj)` 清空 `ud->obj` 但保留元表 -> Release 模式 SIGSEGV | [ObjectRegistry.cpp:368-383](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L368-L383) · [ObjectRegistry.h:38-44](ZLua~/zlua-runtime/marshal/ObjectRegistry.h#L38-L44) | `PopThis` 与 `FastMetatable` 仅有 Debug 断言无运行时判空，释放后任意成员/`tostring`/`#arr` 访问即解引用空指针。 | 在 `PopThis` 与 `FastMetatable` 读取处判空并抛 Lua 错误。 |
| **A-H7** | `xlua.access`（IL2CPP）与 `xlua.private_accessible`（Mono）多处损坏 | [XLuaCompatLib.cpp:289-361](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L289-L361) · [PropertyEmitter.cs:51-52](Runtime/Mono/Emit/PropertyEmitter.cs#L51-L52) · [MetaBinding.cs:130-312](Runtime/Mono/Mt/MetaBinding.cs#L130-L312) | IL2CPP：`xlua.access` 装箱 struct 属性未解箱、实例属性缺 `null` 校验、读 `Nullable<T>` 堆越界读；Mono：`PropertyEmitter.Write` 硬编码 `nonPublic:false`、`{get; private set;}` 漏掉、私有事件/构造缺失。 | IL2CPP 补解箱/判空/`ret->klass` 与 `PushNullableValue`；Mono 传 `nonPublic:true` 并合并全部非公成员。 |
| **A-H8** | `XLua.RawObject` / `XLua.Cast.*` 在 C#→Lua Push 阶段提前解包 | [XLuaRawObject.cs:5-74](Runtime/Common/XLuaCompat/XLuaRawObject.cs#L5-L74) · [ObjectMarshal.cpp:54-74](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L54-L74) · [ObjectMarshal.cs:42-46](Runtime/Mono/Marshaling/ObjectMarshal.cs#L42-L46) | `CS.XLua.Cast.Float(1.5)` 返回 Lua 时即解包成普通 `number`，传入 C# `object` 或重载时丢失精确装箱类型。 | 移除 Push 解包，改在双后端 Lua→C# `Pop` 与重载解析中解包 `RawObject.Target`。 |
| **A-H9** | `uint64.*` 精度丢失与强转 UB（**Mono 实测复现**） | [XLuaCompatLib.cs:782-876](Runtime/Mono/Lvm/XLuaCompatLib.cs#L782-L876) · [XLuaCompatLib.cpp:596-677](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L596-L677) · [XLuaCompatInternalCalls.cpp:609-614](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L609-L614) | PUC Lua 5.1 实测 `uint64.tostring(uint64.parse("9007199254740993"))` 丢失最低位变成 `"9007199254740992"`；IL2CPP `ReadUInt64Arg` 将 `double >= 2^63` 经 `int64_t` 强转（UB 致全数坍塌）、`strtoull` 接受 `"-1"`、Mono `PopUInt64` 拒 Lua 5.3+ 负数位模式、`TableTryGetLong` 强转 `NaN`/`Inf` UB。 | 校验 `isfinite` 与边界、拒前导 `'-'`、避免 `int64_t` 中转；Lua 5.1 用精确 64 位表示，Lua 5.3+ 统一 64 位整数位模式往返。 |
| **A-H10** | 向 `List<T>` / `Dictionary<K,V>` 参数传 Lua table 静默构造空集合 | [ObjectMarshal.cpp:250-276](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L250-L276) · [ObjectMarshal.cs:219-222](Runtime/Mono/Marshaling/ObjectMarshal.cs#L219-L222) | 两者都有无参构造，落入 `PopulateObjectFromLuaTable` 导致 `obj:TakeList({1,2,3})` 收到 `Count == 0` 空集合。 | 与 `LuaTable.CastToType` 统一走集合元素填充路径。 |
| **A-H11** | `XLuaFunction` / `XLuaTable` 漏包 `LuaScriptException -> XLua.LuaException` | [XLuaFunction.cs:68-329](Runtime/Common/XLuaCompat/XLuaFunction.cs#L68-L329) · [XLuaTable.cs:48-241](Runtime/Common/XLuaCompat/XLuaTable.cs#L48-L241) | IL2CPP 原生抛基类 `ZLua.LuaScriptException`，`fn.Call()`/`SetInPath` 等在 IL2CPP 下逃逸 `catch (XLua.LuaException)`（与 Editor Mono 不一致）。 | 所有 `XLuaFunction`/`XLuaTable` 边界统一走 `WrapLuaException`（或原生兼容 icall 直抛 `XLua.LuaException`）。 |
| **A-H12** | `LoadString<MulticastDelegate>` / `Cast<MulticastDelegate>` 致 IL2CPP 原生 SIGSEGV | [XLuaEnv.cs:129](Runtime/Common/XLuaCompat/XLuaEnv.cs#L129) · [XLuaFunction.cs:310](Runtime/Common/XLuaCompat/XLuaFunction.cs#L310) · [MetadataUtil.cpp:941](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L941) | `MulticastDelegate` 通过 `IsSubclassOf(typeof(Delegate))` 检查，IL2CPP `GetDelegateInvoke` 返回 `nullptr` 致空指针解引用。 | 要求 `!typeof(T).IsAbstract && typeof(T).IsSubclassOf(typeof(MulticastDelegate))`，并在 `DelegateBridge::Resolve` 判空。 |
| **A-H13** | `ResolveModule` 丢弃 `ref string filepath` 且空 `.lua`/BOM 报未找到；Mono 空串 `DoString("")` 垃圾报错 | [XLuaEnv.cs:311-368](Runtime/Common/XLuaCompat/XLuaEnv.cs#L311-L368) · [LuaDllExtension.cs:47-59](Runtime/Mono/Lvm/LuaDllExtension.cs#L47-L59) · [XLuaCompatRuntimeMono.cs:32-70](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L32-L70) | 调试器断点与堆栈拿不到 loader 改写后的真实路径；`byte[0]` 被后端转 `nil` 报 `module not found`；Mono `DoString("")` 失败不压错误消息。 | Loader 边界传递 `(bytes, resolvedChunkName)`，允许非 null `byte[0]`；Mono `LoadBuffer` 允许 0 字节。 |
| **A-H14** | 创建 `XLua.LuaEnv` 会覆盖原生模块加载器 + 多 `LuaEnv` 生命周期泄漏及 `Reset` 失效（**Mono 实测复现**） | [XLuaEnv.cs:19-55](Runtime/Common/XLuaCompat/XLuaEnv.cs#L19-L55) · [XLuaEnv.cs:280-309](Runtime/Common/XLuaCompat/XLuaEnv.cs#L280-L309) · [LuaAppDomain.cs:107-119](Runtime/Common/LuaAppDomain.cs#L107-L119) | Mono Lua 5.3 & 5.5 实测：先调 `LuaAppDomain.Initialize(loader)` 再 `new XLua.LuaEnv()` 会覆盖原 loader 致原模块报 `module not found`；`Dispose` 不恢复且永久 pin 已销毁对象；`Reset` 不刷新 `_global`。 | 链式保留原 loader 作为回退并在 `Dispose` 恢复；明确单活跃宿主并在 `Reset` 时失效/刷新句柄。 |
| **A-H15** | `LuaTable.CastToType` IL2CPP 裁剪失效、原始类型静默返回默认值、嵌套表泄漏 ref、区域设置敏感 | [XLuaTable.cs:220-399](Runtime/Common/XLuaCompat/XLuaTable.cs#L220-L399) | `Activator.CreateInstance` 易被裁剪；`tbl.Cast<int>()` 静默返回 `0`；`CoerceValue` 未 `Dispose` 嵌套 `LuaTable`；`Convert.ChangeType` 缺 `InvariantCulture`。 | 拒原始/枚举/`Nullable`/抽象类型；`try/finally` 释放嵌套表；使用 `CultureInfo.InvariantCulture`。 |
| **A-H16** | `xluacompat.lua` 核心工具缺陷 + Mono `AddBuiltinLoader` 无 `try/catch` | [xluacompat.lua:148-185](ZLua~/lualib/xluacompat.lua#L148-L185) · [L259-L317](ZLua~/lualib/xluacompat.lua#L259-L317) · [L393-L422](ZLua~/lualib/xluacompat.lua#L393-L422) · [XLuaCompatRuntimeMono.cs:1052-1054](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1052-L1054) | `xlua.util.state` 覆写共享类 `setterTable` 并破坏属性读；`setfenv(0)` 覆盖模块自身 `_ENV`；Lua 5.2+ `coroutine.running()` 主线程判断失效且 `{...}` 截断 `nil` 后回调参数；Mono `initer` 抛错崩 Editor。 | 修复主线程判断与 `table.pack/unpack`、`setfenv`/`getfenv`/`state`；给 `AddBuiltinLoader` 加 `try/catch`。 |
| **A-H17** | Mono 与 IL2CPP 行为分裂：重载索引器、泛型构造语法、`__eq` 跨类型/装箱比较崩溃 | [MetaBinding.cs:1014-1038](Runtime/Mono/Mt/MetaBinding.cs#L1014-L1038) · [ConstructorEmitter.cs:33-80](Runtime/Mono/Emit/ConstructorEmitter.cs#L33-L80) · [MemberTableEmitter.cs:254-283](Runtime/Mono/Emit/MemberTableEmitter.cs#L254-L283) · [TypeRegistryCommon.cpp:964-966](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L964-L966) | Mono 丢失除首个外的重载索引器且不支持 `CS.System.Tuple(T1,T2)`；双端直绑 `op_Equality` 致 `vec3 == vec2` 或 `box(v1) == box(v2)` 抛参数异常。 | Mono 补全重载索引器与兄弟泛型构造；`__eq` 类型不匹配返回 `false` 且不覆写 `ByObjInstanceMt.__eq`。 |

---

## A-Medium（14 项）与 A-Low（6 项）

- **A-M1（Mono 实测复现）**：一次 `LuaTable.Get<int>` 对带 `__index` 元方法的表触发两次 `__index`（[XLuaTable.cs:24-78](Runtime/Common/XLuaCompat/XLuaTable.cs#L24-L78) 快路径返回 `bool` 混淆 `nil` 与类型不匹配，回退路径重复查表；应改三态返回值保留首次结果）。
- **A-M2**：`LuaTable.ForEach<TKey, TValue>` 未按 `TValue` 过滤（[XLuaTable.cs:152-173](Runtime/Common/XLuaCompat/XLuaTable.cs#L152-L173)），且 IL2CPP `TableGetKeysInternal`/`TableGetEntriesInternal`（[XLuaCompatInternalCalls.cpp:1129-1203](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1129-L1203)）在值转换抛异常时永久泄漏剩余注册表引用（加 RAII 守卫并同步过滤键值类型）。
- **A-M3**：`LuaFunction.Func<TResult>` 快路径未排除 `decimal` 与含嵌套集合 POCO，且 `nil`/无返回值在 Mono/xLua 返回 `0` 但在 IL2CPP 快委托抛类型错（[XLuaFunction.cs:170-294](Runtime/Common/XLuaCompat/XLuaFunction.cs#L170-L294)）。
- **A-M4**：`DoString`/`LoadString`/`SetEnv`/`SetMetaTable` 未校验传入的 `LuaTable` 是否已 `Dispose`（[XLuaEnv.cs:103](Runtime/Common/XLuaCompat/XLuaEnv.cs#L103)、[XLuaFunction.cs:329](Runtime/Common/XLuaCompat/XLuaFunction.cs#L329)、[XLuaTable.cs:217](Runtime/Common/XLuaCompat/XLuaTable.cs#L217)）。
- **A-M5**：`xlua.load_assembly` 误清空用户通过 `LuaEnv.Alias` 注册的别名（[XLuaCompatLib.cpp:114-125](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L114-L125)、[MetadataUtil.cpp:252-265](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L252-L265)），且 `CS.*` 永久负缓存使后续 `load_assembly`/`Alias` 失效（[xluacompat.lua:21-36](ZLua~/lualib/xluacompat.lua#L21-L36)）。
- **A-M6**：`xlua.tofunction` 每次调用后未 `luaL_unref` 永久泄漏一个 `LUA_REGISTRYINDEX` 引用（[XLuaCompatLib.cpp:529-549](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L529-L549)）。
- **A-M7**：`xlua.setmetatable`/`xlua.metatable_operation` 在 `ZLUA_FAST_METATABLE == 1` 下直接 `lua_rawset` 未刷新/反密封 VM 缓存导致覆盖 `__index`/`__newindex` 静默失效，且对 `Nullable<T>` 返回 `nil` 元表崩溃（[XLuaCompatLib.cpp:483-527](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L483-L527)、[5.3.3.patch:299-478](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L299-L478)）。
- **A-M8**：`ObjectRegistry::CastInPlace` 多视图缓存误驱逐、异常撕裂及 `Nullable<T>` 剥离 `__gc` 永久泄漏 GC Root；Mono `xlua.cast(byVal, T)` 意外装箱（[ObjectRegistry.cpp:342-366](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L342-L366)、[ObjectRegistry.cs:303-314](Runtime/Mono/Marshaling/ObjectRegistry.cs#L303-L314)、[XLuaCompatLib.cs:333-347](Runtime/Mono/Lvm/XLuaCompatLib.cs#L333-L347)）。
- **A-M9**：IL2CPP `MetaBinding::EnablePrivateAccessible` 跳过已有公开构造/同名公开方法的私有重载（[MetaBinding.cpp:2025-2060](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L2025-L2060)）。
- **A-M10**：1-arg O(1) 重载分发忽略 `marshalType != Default`（[MetaBinding.cpp:1414-1493](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1414-L1493)）。
- **A-M11**：`zlua_fast_tbl_get/set_*` 对 41..127B ASCII key 每次分配未回收 `LUA_TLNGSTR` 且无 `luaC_checkGC`，写路径漏调 `invalidateTMcache`（[5.3.3.patch:609-737](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L609-L737)、[XLuaCompatInternalCalls.cpp:532-855](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L532-L855)）。
- **A-M12（Mono 实测复现）**：Lua 5.1 无法用 `pairs` 遍历 C# 数组/可枚举对象（报错 `table expected, got userdata`，缺 `__pairs` polyfill）、Mono 缺 ByVal `pairs` 且 `shouldUnbox` 锁死首元素（[TypeRegistryCommon.cs:294](Runtime/Mono/Mt/TypeRegistryCommon.cs#L294)、[xluacompat.lua:202-254](ZLua~/lualib/xluacompat.lua#L202-L254)）；同时 `GetInPath`/`SetInPath` 拒 userdata 中间节点且 Mono 用 ANSI `lua_pushstring` 破坏 UTF-8 路径（[XLuaCompatRuntimeMono.cs:685-730](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L685-L730)）。
- **A-M13**：Mono 兼容细节缺口：事件静态冒号/ByVal 丢回写/继承静态事件（[MemberTableEmitter.cs:183-221](Runtime/Mono/Emit/MemberTableEmitter.cs#L183-L221)）、`FunctionCall` 对 `typeof(void)` 错位（[XLuaCompatRuntimeMono.cs:892](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L892)）、`ObjectMarshal` 拒绝 `UserData` 转 `LuaBase`（[ObjectMarshal.cs:94](Runtime/Mono/Marshaling/ObjectMarshal.cs#L94)）、`typeof("...")` 忽略别名/嵌套类、非 ZLua userdata 在 `PopUntypedValue` 抛异常。
- **A-M14（Mono 实测复现）**：Lua 5.5 下 `GcPause` / `GcStepmul` 调参静默失效（设置 `144` 后读回 `200`）。两个后端均使用旧 `collectgarbage("setpause")` / `"setstepmul"` 选项并在失败时返回固定 `200`，未适配 Lua 5.5 的 `collectgarbage("param", "pause"/"stepmul", data)` 接口（[XLuaCompatRuntimeMono.cs:1005-1022](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1005-L1022)、[XLuaCompatInternalCalls.cpp:1327-1337](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1327-L1337)）。
- **A-L1**：[XLuaBase.cs:59-88](Runtime/Common/XLuaCompat/XLuaBase.cs#L59-L88) `Equals`/`GetHashCode` 在 `Dispose` 后违反自反性与哈希不变性（破坏 `HashSet`/`Dictionary` 移除）。
- **A-L2**：[XLuaTable.cs:470-565](Runtime/Common/XLuaCompat/XLuaTable.cs#L470-L565) `XLuaCompatFastHooks` 过度 `public` 可变字段且与 `TypedAccess` 静态构造存在时序耦合（应改 `internal`）。
- **A-L3**：[XLuaSignatureLoader.cs:8-52](Runtime/Common/XLuaCompat/XLuaSignatureLoader.cs#L8-L52) 缺空检查、硬编码 128 字节签名长度（拒 2048-bit RSA）、未实现 `IDisposable`。
- **A-L4**：[XLuaAttributes.cs:95-98](Runtime/Common/XLuaCompat/XLuaAttributes.cs#L95-L98) `HotfixDelegateAttribute` 为 `internal`，独立 `.asmdef` 下用户代码引用报 `CS0122`（应改 `public`）。
- **A-L5**：[XLuaCompatLib.cpp:469-475](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L469-L475) `xlua.get_generic_method` 每次向永久 `LuaMetadataAlloc` 泄漏内存；[StructMarshal.cpp:113-222](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L113-L222) 覆写 `readonly` 字段并重复调用覆盖虚 setter。
- **A-L6**：[5.3.3.patch:85-97](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L85-L97) V3 blittable `Udata` 跳过 `luaC_checkfinalizer` 且紧急 GC 不排空 `zlua_ud_freelist`。

---

# Part B：ZLua 原生核心问题清单（上游 `focus-creative-games/zlua` `53c47d0`，共 58 项）

## B-Critical（19 项 — IL2CPP 运行时 / Mono 运行时 / Lua VM 补丁 / Editor CodeGen）

### B-C1. Full Generic Sharing (FGS) 全线 ABI 错乱（属性/方法/虚调用/事件/构造桩）
- **位置**：[PropertyBridge.cpp:804-805](ZLua~/zlua-runtime/bridge/PropertyBridge.cpp#L804-L805) · [PropertyBridgeTemplates.h:336,355](ZLua~/zlua-runtime/bridge/PropertyBridgeTemplates.h#L336) · [MethodBridge.cpp:255-266](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L255-L266) · [MethodBridge.h:51-52](ZLua~/zlua-runtime/bridge/MethodBridge.h#L51-L52) · [MethodBridgeCodegen.cs:246-278](Editor/CppCodeGen/MethodBridgeCodegen.cs#L246-L278) · [PropertyBridgdeCodegen.cs:196-259](Editor/CppCodeGen/PropertyBridgdeCodegen.cs#L196-L259)
- **根因**：`PropertyBridge.cpp:804-805` 硬编码 `getterHasFullGenericSharing = false; setterHasFullGenericSharing = false;` 使 ~150 行 FGS 分发器成为死代码；即便开启，`PropertyBridgeTemplates.h:336,355` 对引用类型属性传 `{&value}` 而非 `{value}` 给 `invoker_method`（写入栈地址）；`MethodBridge` / `FastMetatable` / `MetaBinding` / CodeGen 均未检测 `HasFullGenericSharingSignature`。
- **修复建议**：所有直接/快路径/生成桩前检测 `HasFullGenericSharingSignature` 并路由至 `invoker_method`；修正 `PropertyBridgeTemplates.h` 引用参数为 `{value}`。

### B-C2. Lua 5.1–5.5 全版本 VM 补丁 `StkId`（`val`/`key`/`obj`）Use-After-Free
- **位置**：[5.5.0.patch:128-164](ZLua~/patches/lua/lua-5.5/5.5.0.patch#L128-L164) · [5.4.7.patch:173-183](ZLua~/patches/lua/lua-5.4/5.4.7.patch#L173-L183) · [5.3.3.patch:344-408](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L344-L408) · [5.2.4.patch:180-235](ZLua~/patches/lua/lua-5.2/5.2.4.patch#L180-L235) · [5.1.2.patch:208-365](ZLua~/patches/lua/lua-5.1/5.1.2.patch#L208-L365)
- **根因**：Lua 5.5 调 `zlua_vm_call_getter` 后直接解引用未恢复 `val`；Lua 5.1–5.5 `luaV_finishget` 调 `idx_tm` 后读取未恢复 `val` 和 `key`（`L->stack` 重分配即悬垂）；Lua 5.1 `zlua_vm_call_getter/setter` 先 `luaD_checkstack` 再拷贝栈上 `obj`/`val`。
- **修复建议**：调用前 `savestack`/`restorestack` 恢复 `val` 并值拷贝 `key`；Lua 5.1 先拷入 `EXTRA_STACK` 再 `luaD_checkstack(L, 0)`。

### B-C3. C++ UB：`longjmp`（`lua_error`/`luaL_error`）逃逸出活跃 `catch (Il2CppExceptionWrapper&)` 及 RAII 析构器
- **位置**：[LuaException.h:38-47](ZLua~/zlua-runtime/utils/LuaException.h#L38-L47) · [LuaException.cpp:94-111](ZLua~/zlua-runtime/utils/LuaException.cpp#L94-L111) · [FastMetatable.cpp:432-436](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L432-L436) · [LuaEnv.cpp:107-133](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L107-L133) · [TypeRegistryArray.cpp:64-287](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L64-L287) · [TypeRegistryCommon.cpp:107-760](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L107-L760) · [AssemblyRegistry.cpp:54-99](ZLua~/zlua-runtime/mt/AssemblyRegistry.cpp#L54-L99) · [XLuaCompatLib.cpp:117-668](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L117-L668)
- **根因**：Lua 按纯 C 编译（`longjmp`），在 `catch` 内直接 `lua_error` 在 Itanium ABI（iOS/Android/macOS/Linux/WebGL）跳过 `__cxa_end_catch()` 破坏 EH 异常链；在 `ZLUA_TRY_BEGIN()` 内调 `luaL_error`/`luaL_check*`/`lua_call` 跳过 `~StructPayloadCallScope` 与 `std::string`/`std::vector` 析构，持续泄漏 `StructRegistry::g_callDepth` 阻塞 `ByValPayloadPool` 回收。
- **修复建议**：`catch` 内仅捕获 `Il2CppException*`，离开 `try/catch` 及所有 RAII 作用域后再调用 `lua_error`；`ZLUA_TRY_BEGIN()` 内禁止直调 `luaL_error`/`luaL_check*`/`lua_call`。

### B-C4. 多个 `lua_CFunction` 入口缺少异常边界，C++/IL2CPP 异常穿透 C Lua VM 帧致 `std::terminate()`
- **位置**：[TypeRegistryCommon.cpp:764,865,908](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L764) · [TypeRegistryArray.cpp:237,249](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L237) · [LuaEnv.cpp:107](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L107)
- **修复建议**：全部套用安全异常捕获边界（配合 `B-C3` 修复）。

### B-C5. `ref` / `OpaqueValue` 返回值的 C++ 栈 UAF 与永久泄漏
- **位置**：[MethodBridge.cpp:167-195](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L167-L195) · [OpaqueValueMarshal.cpp:82-86](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L82-L86) · [MarshalMeta.cpp:712-715](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L712-L715)
- **根因**：`DefaultInvokeLuaMethod` 把 `alloca` 栈缓冲 `ret` 地址直接登记进 `s_opaqueParameterDataStack` 且无 `OpaqueParameterScope` 清理，返回后悬垂并永久泄漏（对 `ref T` 还误存 `&ptr_on_stack`）。

### B-C6. 尾部孤立 UTF-16 高代理项触发 `utf8::unchecked::utf16to8` 堆越界读/崩溃
- **位置**：[StringMarshal.cpp:170](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L170)
- **根因**：C# 字符串末尾为单个未配对高代理项（如 `"\uD800"`）时，`utf8::unchecked::utf16to8` 越过 `end` 无限读堆直至崩溃/OOM。

### B-C7. 双后端对 `lightuserdata` / 外部 userdata / 错误 `this` 未校验致空指针或野指针 SIGSEGV
- **位置**：[ObjectRegistry.cpp:334-335](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L334-L335) · [StructMarshal.h:71-72](ZLua~/zlua-runtime/marshal/StructMarshal.h#L71-L72) · [InstanceTarget.h:44-93](ZLua~/zlua-runtime/mt/InstanceTarget.h#L44-L93) · [ZLuaLib.cpp:75-82](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L75-L82) · [ObjectRegistry.cs:231-335](Runtime/Mono/Marshaling/ObjectRegistry.cs#L231-L335) · [StructMarshal.cs:72-81](Runtime/Mono/Marshaling/StructMarshal.cs#L72-L81)
- **根因**：`lua_touserdata`/`lua_isuserdata` 对 `lightuserdata` 均放行；未校验外部 C 库 userdata（如 `io.stdout`）元表/魔数/长度；`PopThis` 在 `arr.get(0)` / 点调用漏 `self` 时解引用 `null`，且未验 `self->klass` 兼容性。

### B-C8. 双后端弱值表（`__mode = "v"`）混用 `luaL_ref`/`luaL_unref` 致 Freelist 环路损坏与存活对象误驱逐
- **位置**：[ObjectRegistry.cpp:179-398](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L179-L398) · [ObjectRegistry.cs:164-170](Runtime/Mono/Marshaling/ObjectRegistry.cs#L164-L170) · [L418-L463](Runtime/Mono/Marshaling/ObjectRegistry.cs#L418-L463)
- **根因**：弱值被 GC 清除后 `luaL_ref` 复用旧槽位，旧 userdata `__gc` 随后按 `(obj, viewKlass)` 无条件删表并二次 `luaL_unref` 制造 freelist 环路并驱逐新存活 userdata；IL2CPP `Push` 还在 `AttachObjectMetatable` 前先注册 `s_objectSlots`，异常时永久泄漏 GC Root。

### B-C9. HybridCLR `ZLuaEnsureInvokable` 整段被注释，未初始化热更解释器方法调用崩溃
- **位置**：[HybridCLRCompatible.h:101-140](ZLua~/zlua-runtime/HybridCLRCompatible.h#L101-L140) · [MethodBridge.h:51-52](ZLua~/zlua-runtime/bridge/MethodBridge.h#L51-L52)
- **根因**：`hybridclr::InitAndGetInterpreterDirectlyCallMethodPointer(method)` 被注释，`ZLuaRequiresGenericInvoke` 未初始化时返回 `false`，直接调用未初始化解释器指针或热更虚重写方法崩溃。

### B-C10. `DelegateMarshal` 硬编码 `sizeof(MethodInfo)+24` 堆越界读 + FGS 委托 `Resolve`/`out`/`UnpackedValues` 损坏
- **位置**：[DelegateMarshal.cpp:53-60](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L53-L60) · [L255-L336](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L255-L336) · [DelegateBridgeCodgen.cs:367-400](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L367-L400)
- **根因**：盲拷 `+24` 跨 Unity 版本越界读；FGS 反射委托仍强行调 `DelegateBridge::Resolve` 抛错；`out string` 错解 `T**` 崩；`UnpackedValues` 错算 `PCall` 槽数。

### B-C11. `OpaqueValueMarshal` 协变 `ref` 破坏类型安全、值类型按位 reinterpret 为 `Il2CppObject*` 及缺 GC 写屏障
- **位置**：[OpaqueValueMarshal.cpp:88-229](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L88-L229)

### B-C12. `MetaBinding::RegisterGenericMethodGroup` 派生泛型方法遮蔽基类字段/属性时破坏 Tagged Union
- **位置**：[MetaBinding.cpp:948-960](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L948-L960) · [L1609-L1614](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1609-L1614)

### B-C13. 元数据越界读：`ReadDeclaredMarshalTypeFromToken` 误调 `il2cpp::vm::Method::GetParameterToken(method, -1)`
- **位置**：[MetadataUtil.cpp:1425,1497](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1425)
- **根因**：应调封装函数 `MetadataUtil::GetParameterToken`，却误调原生 `il2cpp::vm::Method::GetParameterToken(method, -1)`，在每个非 void 方法绑定时越界读前一方法参数 token 或数组前内存。

### B-C14. Editor CppCodeGen 三处致命生成缺陷
- **位置**：[CodegenCommon.cs:353-356](Editor/CppCodeGen/CodegenCommon.cs#L353-L356)（所有 `byref`/`OpaqueValue` 参数硬编码栈索引 `-1`） · [CodegenCommon.cs:207,222-225](Editor/CppCodeGen/CodegenCommon.cs#L207)（委托返回绑 `ByVal` `nil` 元表致 `__call`/`__gc` 失效并永久漏 GC Root） · [PropertyBridgdeCodegen.cs:56-69](Editor/CppCodeGen/PropertyBridgdeCodegen.cs#L56-L69)（`dnlib` `Parameters.Count` 含 `this` 致跳过全部实例属性，应改 `MethodSig.Params.Count`）

### B-C15. [Mono 核心] `ByValInstanceOps` & `PointerMethodInvoker` 生成非法 IL `unbox.any T`（`Nullable<T>` 崩溃）
- **位置**：[ByValInstanceOps.cs:186-210](Runtime/Mono/Emit/ByValInstanceOps.cs#L186-L210) · [PointerMethodInvoker.cs:122-150](Runtime/Mono/Emit/PointerMethodInvoker.cs#L122-L150)

### B-C16. [Mono 核心] `LuaEnv.Dispose()` 在 `lua_close()` 前销毁 `ClosurePin` & `~LuaEnv()` 终结器线程抛异常
- **位置**：[LuaEnv.cs:356-424](Runtime/Mono/Lvm/LuaEnv.cs#L356-L424) · [ClosurePin.cs:96-115](Runtime/Mono/Lvm/ClosurePin.cs#L96-L115)

### B-C17. [Mono 核心] `StructOpaqueScope.EncodeHandle` 32,767 次调用后触发 LuaJIT 47-bit Panic 且 32 位溢出
- **位置**：[StructOpaqueScope.cs:34,69-91](Runtime/Mono/Marshaling/StructOpaqueScope.cs#L34)

### B-C18. [Mono 核心] `AssemblyRegistry` 托管回调直调 `LuaDll.luaL_checkstring` 跨托管帧 `longjmp`
- **位置**：[AssemblyRegistry.cs:78,124](Runtime/Mono/Mt/AssemblyRegistry.cs#L78)

### B-C19. [Mono 核心] 默认配置（未设 `ZLUA_LUA_*` 宏）无法创建 `LuaEnv`（Mono 实测复现）
- **位置**：[LuaDllName.cs:48](Runtime/Mono/Lvm/LuaDllName.cs#L48) · [LuaDll.cs:58](Runtime/Mono/Lvm/LuaDll.cs#L58) · [LuaConsts.cs](Runtime/Mono/Lvm/LuaConsts.cs) · [EmmyLuaDebugger.cs](Runtime/Mono/Lvm/EmmyLuaDebugger.cs)
- **根因**：新工程未设置 `ZLUA_LUA_*` 版本宏时，`LuaDllName` 的 `#else` 默认加载 `lua55.dll`，而 `LuaDll`、`LuaConsts`、`EmmyLuaDebugger` 的 `#else` 分别落入非 5.5（导入 `luaL_openlibs`）/ 5.3–5.4 / 5.3。随包 `lua55.dll` 仅导出 `luaL_openselectedlibs`，首次执行 `new XLua.LuaEnv()` 即抛出 `EntryPointNotFoundException`。
- **修复建议**：所有 Mono 文件共用同一套默认版本判定宏。

---

## B-High（19 项 — IL2CPP 运行时 / Mono 运行时 / Editor & 构建链）

| 编号 | 模块 | 问题摘要 | 关键位置 | 修复要点 |
| :--- | :---: | :--- | :--- | :--- |
| **B-H1** | 双后端 | Lua 5.3+ `zlua_to_int64`/`PrimitiveMarshal` 把非整浮点(`1.5`)/`Inf`/`NaN` 静默变 `0` + 浮点强转 UB + `LuaCompatible.h:152` 误劫持 `luaL_tolstring` | [LuaCompatible.h:75-152](ZLua~/zlua-runtime/LuaCompatible.h#L75-L152) · [PrimitiveMarshal.h:67-222](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.h#L67-L222) · [PrimitiveMarshal.cs:52-162](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L52-L162) | 改用 `lua_tointegerx` + `isfinite`/边界检查；`luaL_tolstring` polyfill 仅限 `< 502 \|\| LUAJIT`。 |
| **B-H2** | IL2CPP | 多处缺少/延迟 GC 写屏障（Incremental GC 下 UAF） | [MetaBinding.cpp:668](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L668) · [ArrayMarshal.cpp:146-345](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L146-L345) · [StructMarshal.cpp:122-159](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L122-L159) · [OpaqueValueMarshal.cpp:215-229](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L215-L229) | 每次引用写入立即调用 `SetWriteBarrier`/`GenericStore`。 |
| **B-H3** | IL2CPP | 继承静态成员跳过基类 `.cctor` + `FieldBridge` 对 `[ThreadStatic]` (`offset == -1`) 越界读写 | [FieldBridge.cpp:29-33](ZLua~/zlua-runtime/bridge/FieldBridge.cpp#L29-L33) · [MetaBinding.cpp:1260-1266](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1260-L1266) · [FastMetatable.cpp:373-387](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L373-L387) | 对 `field->parent` 执行 `Runtime::ClassInit`；`THREAD_STATIC_FIELD_OFFSET` 走 `Field::StaticGetValue/SetValue`。 |
| **B-H4** | 双后端 | 多维数组缺逐维越界检查可读写错误元素 + 非零下界一维数组 (`T[*]`) 错判/转换崩溃 | [TypeRegistryArray.cpp:71-100](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L71-L100) · [ZLuaLib.cpp:271,396](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L271) · [TypeRegistryCommon.cpp:1068](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L1068) · [ArrayMarshal.cs:130-327](Runtime/Mono/Marshaling/ArrayMarshal.cs#L130-L327) | 展平前逐维校验下界与长度（如 `2×3` 数组中 `(0,3)` 不得映射为 `(1,0)`）；1D 有界数组用 `GetBoundedArrayClass` 且不进 `SZARRAY` 快路径；Mono 不把 `T[*]` 强转 `T[]`。 |
| **B-H5** | 双后端 | `Nullable<T>` 缺陷：`PushByType` 漏解包、默认参数 4B 堆越界读、构造损坏、Mono 委托 `nil` 变 `0` | [TypedMarshal.cpp:110-128](ZLua~/zlua-runtime/marshal/TypedMarshal.cpp#L110-L128) · [MetaBinding.cpp:332-337](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L332-L337) · [TypeRegistryValueType.cpp:260-261](ZLua~/zlua-runtime/mt/TypeRegistryValueType.cpp#L260-L261) · [CSharpToLuaBridgeExpressionBuilder.cs:515-619](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L515-L619) | 补全 `klass->nullabletype`、按字段偏移构造默认 `Nullable<T>`、Mono 返回先查 `lua_isnil`。 |
| **B-H6** | 双后端 | 泛型方法膨胀与约束错误（`zlua.inflate` 对 struct 传 `isByVal=false`、`IL2CPP_TYPE_VAR` 错索引、32 参栈溢出） | [MetaBinding.cpp:1945](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1945) · [MetadataUtil.cpp:1663-1751](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1663-L1751) · [ZLuaLib.cpp:223-234](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L223-L234) · [MetaBinding.cs:950](Runtime/Mono/Mt/MetaBinding.cs#L950) | 区分 ByVal/ByObj 膨胀；修正 `class_inst`/约束膨胀/`new()` 拒抽象类；`ZLuaMakeGenericType` 改动态缓冲。 |
| **B-H7** | IL2CPP | 直调 `GlobalMetadata::GetCustomAttributeTypeToken` 绕过 `MetadataCache`（破坏 HybridCLR 热更 `[LuaMarshalAs]`） | [MetadataUtil.cpp:1783](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1783) · [MarshalMeta.cpp:461,502](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L461) | 统一改调 `il2cpp::vm::MetadataCache::GetCustomAttributeTypeToken`。 |
| **B-H8** | CodeGen | `MarshalMetaUtil` 从声明类而非参数类型读 `[LuaMarshalAs]` + 生成桩忽略 XML `MarshalAs` | [MarshalMetaUtil.cs:203-209](Editor/CppCodeGen/MarshalMetaUtil.cs#L203-L209) · [MethodBridge.cpp:223-240](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L223-L240) | 检查 `paramDef.Type` 的 `TypeDef`，并在 `HasNonDefaultMarshalAs` 查 `MarshalAsXmlTable`。 |
| **B-H9** | CodeGen | 指针签名 `IntPtr`/`UIntPtr` 不一致编译失败 + 空 struct / `Explicit` 布局生成 C++ ABI 错配 | [MethodBridgeCodegen.cs:78,173](Editor/CppCodeGen/MethodBridgeCodegen.cs#L78) · [MetaUtil.cs:126,385](Editor/Utils/MetaUtil.cs#L126) · [ForwardDeclareStructsCodeGen.cs:173-215](Editor/CppCodeGen/ForwardDeclareStructsCodeGen.cs#L173-L215) | 统一指针签名；空 struct 补 1 字节占位匹配 IL2CPP；Explicit 布局按精确 pack 生成。 |
| **B-H10** | CodeGen | `ToCStringLiteral` 非 ASCII `\x` 编译错/吞十六进制字符 + `BuiltinScriptsCodegen` 逼近 MSVC C2026（16380B 上限） | [CompositeSpecializedCodegen.cs:596-600](Editor/CppCodeGen/CompositeSpecializedCodegen.cs#L596-L600) · [BuiltinScriptsCodegen.cs:36](Editor/CppCodeGen/BuiltinScriptsCodegen.cs#L36) | UTF-8 编码输出 3 位八进制转义；内置脚本改为 `unsigned char[]` 字节数组。 |
| **B-H11** | Editor | HybridCLR 裁剪 DLL 永不刷新、旧 DLL 不清理、`HybridCLRIntegration.Enabled` 忽略禁用设置、`MarkAsInstalled` 丢指纹 | [StrippedAotAssemblyDir.cs:54-57](Editor/Utils/StrippedAotAssemblyDir.cs#L54-L57) · [CopyStrippedAOTAssembliesHook.cs:79-86](Editor/MonoHooks/CopyStrippedAOTAssembliesHook.cs#L79-L86) · [HybridCLRIntegration.cs:109](Editor/Utils/HybridCLRIntegration.cs#L109) · [LocalInstaller.cs:171-182](Editor/LocalInstaller.cs#L171-L182) | 重建前先清理再镜像；`Enabled` 结合 `IsHybridCLREnabledInSettings()`；写入完整指纹。 |
| **B-H12** | Editor | `PatchApplier` / `LuaSourceCache` 进程管道死锁 + 全局 `%TEMP%` 竞态 + 非原子下载坏缓存 | [PatchApplier.cs:88-113](Editor/Utils/PatchApplier.cs#L88-L113) · [LuaSourceCache.cs:212-294](Editor/Utils/LuaSourceCache.cs#L212-L294) | 并发排空 stdout/stderr；`Guid` 临时文件并 `finally` 删除；先下 `.tmp` 再原子移动。 |
| **B-H13** | 跨平台 | iOS `luaconf.h` 全局 `#define system(s)` 污染 C++ + `AssemblyRegistry.cpp:30` 缺 `extern "C"` 毁 Lua 5.1/JIT + macOS `NEW_IL2CPP_PATH` 误指 `iOSSupport` | [LocalInstaller.cs:73-84](Editor/LocalInstaller.cs#L73-L84) · [5.3.3.patch:270](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L270) · [AssemblyRegistry.cpp:30](ZLua~/zlua-runtime/mt/AssemblyRegistry.cpp#L30) | `system` 宏仅限 `#if defined(loslib_c)`；删 `AssemblyRegistry.cpp:30` 冗余 include；按真实平台解析 `il2cpp`。 |
| **B-H14** | Mono | `LuaDll.cs` / `LuaDllExtension.cs` 默认 `CharSet.Ansi` 在 Windows 破坏中文等 UTF-8 字符串 | [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs) · [LuaDllExtension.cs](Runtime/Mono/Lvm/LuaDllExtension.cs) | 显式以 UTF-8 字节缓冲/封送替代 `CharSet.Ansi` 字符串 P/Invoke。 |
| **B-H15** | Mono | Blittable 结构体实例方法 `out` 参数崩溃；泛型/AutoLayout struct `StructureToPtr` 崩溃；`GetDataPointer` 返回未固定内部指针 | [ByValInstanceOps.cs:65-193](Runtime/Mono/Emit/ByValInstanceOps.cs#L65-L193) · [StructMarshal.cs:91-364](Runtime/Mono/Marshaling/StructMarshal.cs#L91-L364) | 补 `out` 回写、改用 `UnsafeUtility`/IL 拷贝替代 `StructureToPtr`、消除悬空非固定 `IntPtr`。 |
| **B-H16** | Mono | `MetaBinding` 未遍历接口继承链（`IList<T>`/`IDictionary<K,V>` 缺失 `.Count`/`:Add`/`:Clear`） | [MetaBinding.cs:678-1012](Runtime/Mono/Mt/MetaBinding.cs#L678-L1012) | `type.IsInterface` 时递归遍历 `type.GetInterfaces()`。 |
| **B-H17** | Mono | `NestedLuaCallPendingError` 在属性/构造/委托/事件/`ZLuaLib` 未检查，错误污染后续无关调用 | [PropertyEmitter.cs](Runtime/Mono/Emit/PropertyEmitter.cs) · [ConstructorEmitter.cs](Runtime/Mono/Emit/ConstructorEmitter.cs) | 在全部回调出口统一消费 `NestedLuaCallPendingError`。 |
| **B-H18** | Mono | 值类型 `= default` 可选参数抛 `ArgumentException`；`DelegateInvokerCache` 缺 `ref`/`out`/`params`/默认参数；`ClosurePin.TryGetMethodTag` 未验证 lightuserdata 即 `GCHandle.FromIntPtr` | [TypedBridgeEmit.cs:91-102](Runtime/Mono/Emit/TypedBridgeEmit.cs#L91-L102) · [DelegateInvokerCache.cs:64-160](Runtime/Mono/Mt/DelegateInvokerCache.cs#L64-L160) · [ClosurePin.cs:117-158](Runtime/Mono/Lvm/ClosurePin.cs#L117-L158) | 值类型默认参数用 `Expression.Default(type)`；补委托参数支持；验证 tag 归属后再 `FromIntPtr`。 |
| **B-H19** | Mono | 指针方法/字段/属性与 ByVal 可选参数发射崩溃 | [MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs) · [FieldEmitter.cs](Runtime/Mono/Emit/FieldEmitter.cs) · [PropertyEmitter.cs](Runtime/Mono/Emit/PropertyEmitter.cs) | 补齐指针成员反射/IL 分支及 ByVal 默认参数回填逻辑。 |

---

## B-Medium（12 项）与 B-Low（8 项）

- **B-M1**：Lua 5.1 [5.1.2.patch:254](ZLua~/patches/lua/lua-5.1/5.1.2.patch#L254) `luaV_settable` 误用 `luaH_set` 污染密封静态类型表（应改只读 `luaH_get`）。
- **B-M2**：IL2CPP [TypeRegistryCommon.cpp:600-1050](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L600-L1050) 访问 `MulticastDelegate`/开放泛型委托崩溃，且 `DelegateInstanceCall` 不支持默认参数/`params`。
- **B-M3**：IL2CPP [MethodOverloadResolver.cpp:44-68](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L44-L68) 对非 opaque 实参误匹配 `byref` 重载导致抢占有效重载。
- **B-M4**：IL2CPP 循环/递归内 `alloca` 栈溢出风险 & `ZLuaBox` 未拒 `Span<T>`/`void`/开放泛型（[StructMarshal.cpp:140](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L140)、[CompositeMarshal.cpp:135](ZLua~/zlua-runtime/marshal/CompositeMarshal.cpp#L135)、[ZLuaLib.cpp:98](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L98)）。
- **B-M5**：IL2CPP 多处资源泄漏与空指针：[DelegateMarshal.cpp:387](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L387) & [LuaInternalCalls.cpp:97](ZLua~/zlua-runtime/lvm/LuaInternalCalls.cpp#L97) 异常泄漏注册表 ref；[MetaBinding.cpp:1008](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1008) 关机漏释放 `zlua_strdup`；[LuaEnv.cpp:166-178](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L166-L178) 初始化失败半残；[LuaGlobalRefs.cpp:106-114](ZLua~/zlua-runtime/lvm/LuaGlobalRefs.cpp#L106-L114) 无保护 `lua_getfield`；[StringMarshal.cpp:239](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L239) 未判空 `obj`。
- **B-M6**：IL2CPP `FastMetatable` 允许从 Lua 写入 C# `readonly` / `static readonly` 字段（[MetaBinding.cpp:1268-1291](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1268-L1291) 未检 `FIELD_ATTRIBUTE_INIT_ONLY`）。
- **B-M7**：Editor Xcode 处理器（[AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs:44-68](Editor/BuildProcessors/AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs#L44-L68)）硬编码 `Unity-iPhone.xcodeproj` 且两版处理器均静默跳过 `visionOS`。
- **B-M8**：CodeGen [AotMethodAnalyzer.cs:210-213](Editor/CppCodeGen/AotMethodAnalyzer.cs#L210-L213) 并行访问非线程安全 `dnlib`，且 [NameUtil.cs:139](Editor/Utils/NameUtil.cs#L139) / [MarshalMetaUtil.cs:161](Editor/CppCodeGen/MarshalMetaUtil.cs#L161) 跨次保留静态缓存。
- **B-M9**：[CheckGenerateAll.cs:32-48](Editor/BuildProcessors/CheckGenerateAll.cs#L32-L48) 漏检 `AliasBindings`；[DirectoryUtil.cs:49-93](Editor/Utils/DirectoryUtil.cs#L49-L93) `RemoveDir` 吞删错且缺 Windows `MAX_PATH` 处理。
- **B-M10**：[CopyStrippedAOTAssembliesHook.cs:58-79](Editor/MonoHooks/CopyStrippedAOTAssembliesHook.cs#L58-L79) & [GetIl2CppFolderHook.cs:56-58](Editor/MonoHooks/GetIl2CppFolderHook.cs#L56-L58) 静态构造缺空校验且硬用 `activeBuildTarget`。
- **B-M11**：[Mono 核心] `CSharpToLuaBridgeExpressionBuilder` 忽略 `ActualTypeUserData`、`ParameterInfo` 强转 `MemberInfo` 抛异常、`Nullable<T>` byref 崩；`ZLuaLib`（`ZLuaToBytes`/`ZLuaNewSzArray*`/`ZLuaBox`）边界缺陷；静态 `const`/`enum` 挂在 `typeTable` 可被 Lua 覆写。
- **B-M12**：[Mono 核心] `DelegateMarshal` 死 `WeakReference` 与 ref 泄漏；`LuaCallbackBoundary.ToLuaError` 归零嵌套深度；`LuaCallbackGate` `dlsym(RTLD_DEFAULT)` 在 Linux/macOS `RTLD_LOCAL` 失败；`LuaArgMatcher` 对多维数组/浮点匹配宽松；`LuaMethod.Dispose` 非原子竞态。
- **B-L1 ~ B-L8**：[LocalInstaller.cs:891-933](Editor/LocalInstaller.cs#L891-L933) 全局正则误替换 `#define ZLUA_FAST_METATABLE`；[MsvcStdextWorkaround.cs:35-48](Editor/BuildProcessors/MsvcStdextWorkaround.cs#L35-L48) 污染全局 `_CL_` 且不还原；[LinkXmlProcess.cs:44](Editor/BuildProcessors/LinkXmlProcess.cs#L44) 忽略 `target`；[LuaVersionUtil.cs:161](Editor/Utils/LuaVersionUtil.cs#L161) / [UnityVersion.cs:40](Editor/Utils/UnityVersion.cs#L40) 解析脆弱；Mono `BytesMarshal` `lua_pushlstring(L, NULL, 0)` UB、`globals.lua` 可变 `debug.traceback`、`zlualib.lua` 缺 `zlua.signature`、32 位 `lua_Integer` P/Invoke ABI。

---

## 修复落地记录（全部 4 批均已完成，109 / 109 ✅）

1. **Batch 1 — ZXLua 二开 P0 止血（`80a7920..7a986f6`）✅**：
   - 修复默认无宏配置无法创建 `LuaEnv`（`B-C19`）与 IL2CPP 首个 `LuaEnv` 跳过帧泵/状态关闭（`A-C14`）。
   - 修复 `5.3.3.patch` V3 栈检查/重入保护/`luaV_finishget` UAF（`A-C1`, `B-C2`）及 `FastMetatable`/`MetaBinding` 装箱虚调用、`ref T` 返回、FGS 桩、`ExtractRefSelf` 校验、freelist 清零、`BlitF` 对齐检查（`A-C2`, `A-C3`, `A-H1`–`A-H5`）。
   - 修复 `XLuaCompatLib::XLuaAccess` 栈指针写字段（`A-C4`）、`StringMarshal` 写屏障（`A-C5`）、`DelegateBridgeCodgen` 恢复 `OpaqueParameterScope`（`A-C6`）、`ObjectMarshal::Pop` `LUA_TUSERDATA` 校验（`A-C12`）、`xlua.get_generic_method` 空指针与越界（`A-C11`）。
   - 修复 `LuaBase` `domainId`（`A-C7`）、`XLuaFunction` IL2CPP 缺失桥接回退与精确类型缓存（`A-C8`, `A-C9`）、受保护表访问与空/NaN 校验（`A-C10`）、`SetEnv` 上值修复（`A-C13`）。
2. **Batch 2 — ZLua 原生核心 P0（`7abd046..3dafd54`）✅**：
   - 修复 C++ `longjmp` 逃逸 `catch`/RAII（`B-C3`, `B-C4`）、FGS 全线 ABI（`B-C1`）、`MetadataUtil.cpp:1425` `-1` 越界读（`B-C13`）、`StringMarshal.cpp:170` 孤立代理越界（`B-C6`）、`ObjectRegistry` 弱表 `luaL_ref` 损坏（`B-C8`）、Editor CodeGen 三处致命缺陷（`B-C14`）及 Mono 核心 4 个 Critical（`B-C15`–`B-C18`）。
3. **Batch 3 — High 跨端一致性、Editor/CodeGen 与 GC 屏障加固（`d5c7760..49a406f`）✅**：
   - 双端统一数值/边界校验、逐元素 GC 写屏障、`Nullable<T>` 构造/返回/byref、`RawObject`/`Cast.*`、`uint64.*` 64 位无损、`List`/`Dictionary` 表转换、有界 1D 数组 `T[*]`、`CustomLoader` 真实路径/空脚本、`xluacompat.lua` 工具与 Lua 5.1 `pairs`、`BuiltinScripts.inc` 字节数组化。
   - Editor 补齐 `MarshalAs`/XML 参数查找、指针签名规范化、空/`Explicit` 结构体 ABI、UTF-8 八进制转义、`dnlib` 线程安全、HybridCLR 裁剪 DLL 刷新与配置开关、`PatchApplier`/`LuaSourceCache` 并发原子性、Xcode VisionOS/动态 `.xcodeproj` 及 macOS `NEW_IL2CPP_PATH`。
   - Mono 补齐 UTF-8 & 32 位 `lua_Integer` P/Invoke、接口继承链、`private_accessible` 全非公成员、重载索引器与兄弟泛型构造、安全跨类型 `__eq`、ByVal `out`/指针/委托可选参数及全回调 `NestedLuaCallPendingError` 消费。
4. **Batch 4 — Medium / Low 清理、IL2CPP 实机验证与热路径性能恢复（`4cfd788..411f84f`）✅**：
   - 清理 Mono `DelegateMarshal` 死 `WeakReference`/ref 泄漏、`LuaCallbackBoundary` 嵌套深度、`LuaCallbackGate` `RTLD_LOCAL` 回退、`LuaArgMatcher` 紧缩、`LuaMethod.Dispose` 原子化、`typeof` 别名/嵌套类查找，并用 IL `sizeof`/`ldfld`/`stfld` 支持泛型与 `AutoLayout` Blittable 结构体（`B-H15`）。
   - IL2CPP 实机验证修复 `LuaEnv::Initialize` 标准库初始化顺序（保证 `globals.lua` 捕获 `debug.traceback`/`tostring`）与 `RegisterStaticLiteralFields` 写入 `__index`/`smt` 实现静态常量/枚举只读不可变（`B-L6`, `B-M11`）。
   - 为 `XLuaBase` 与 `XLuaFunction` 引入静态 `ActiveDomainId` 与 `ExactTypeCache<T>.Type`，在保持 `A-C7`/`A-C9` 严格安全性的同时将 `LuaTable.Get/Set<int>` 与 `LuaFunction.Func<int,int,int>` 性能完整恢复至 17.8 / 17.0 / 25.1 ns（0.0 B GC）。
