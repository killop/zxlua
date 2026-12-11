# ZXLua 问题清单

点击原编号可查看原始问题记录。下表列出当前状态，详情中保留各次复现、修复与验证当时的结论。

| 问题（原编号） | 问题状态 |
| --- | --- |
| [`工作区复审-01`](#bug-r6-01) `[P0]` IL2CPP `CreateByRefParamMeta` 未给 `[LuaMarshalAs(OpaqueValue)] ref/in` 参数设置 `opaqueMeta->marshalType = OpaqueValue`，导致委托桥解引用值本身崩（SEGFAULT）及 8 字节越界写栈 | 已修复，Win64 IL2CPP Release Player 真机实测通过 |
| [`工作区复审-02`](#bug-r6-02) `[P0]` Mono `CompositeMarshal.PopTable` 与 `CompositeSpecialized` 裸调 `lua_getfield`，C#→Lua 委托返回含抛错 `__index` 表时触发 `lua_panic`/`abort()` | 已修复，4 版 Mono（Lua 5.5/5.4/5.3/5.1）实测通过 |
| [`工作区复审-03`](#bug-r6-03) `[P0]` IL2CPP `CompositeSpecializedCodegen` 生成的 C++ 表弹出代码裸调 `lua_getfield`，委托返回含抛错 `__index` 的 `[LuaMarshalAs(Table)]` 结构体时触发 `0xC0000409`/`lua_panic` | 已修复，Win64 IL2CPP Release Player 真机实测通过 |
| [`工作区复审-04`](#bug-r6-04) `[P1]` IL2CPP `MethodOverloadResolver` 拒绝 `UInt64.MaxValue` / `uint64.parse` 负位模式整数且缺 32 位 `IntPtr`/`UIntPtr` 范围裁剪 | 已修复，Win64 IL2CPP Release Player 真机实测通过 |
| [`工作区复审-05`](#bug-r6-05) `[P1]` IL2CPP `FastMetatable::RefObjFieldString` 在 `catch` 块内直接调用 `LuaException::CallLuaError`/`luaL_error`（C++ `longjmp` 逃逸 `catch` 违反 `B-C3`） | 已修复，IL2CPP C++ 94/94（FastMT 1/0）+ 真机验证通过 |
| [`工作区复审-06`](#bug-r6-06) `[P1]` `5.3.3.patch` 的 `zlua_vm_call_getter` 遗漏 `R5-A-C3` 的 `wasLuaCi`/`savedCiTop` 保护 | 已修复，`git apply` 到 Lua 5.3.3 并通过 MSVC C `/W3` 编译 |
| [`工作区复审-07`](#bug-r6-07) `[P1]` IL2CPP `StructMarshal` / `CompositeMarshal` 缺表循环/深度防护、裸调 `lua_getfield` 且多处 `XLuaCompatInternalCalls` 缺 `lua_checkstack` | 已修复，Win64 IL2CPP Release Player 真机实测通过 |
| [`工作区复审-08`](#bug-r6-08) `[P1]` Mono `DefaultParameterUtil` / `LuaArgMatchCandidate` / `DynamicBridgeFactory` 未按 `LuaMarshalAsXmlRegistry.Current` 失效缓存（`六轮-重载-01` 遗留） | 已修复，4 版 Mono XML 热重载实测通过 |
| [`工作区复审-09`](#bug-r6-09) `[P1]` Mono `StructMarshal.SafeGetTableField`、`ArrayMarshal.PopFromTable`、`TryPopValue` 异常路径泄漏 Lua 栈；`BuiltinPinGc` 缺回调属性/校验/多 state 复位 | 已修复，4 版 Mono 实测通过 |
| [`工作区复审-10`](#bug-r6-10) `[P1]` Mono `BridgeMarshaling` 仍排除原始 `[LuaMarshalAs]`、缺少 `Bytes`/`UserData` 返回回退、`DelegateInvokerCache` 反射路径丢失 `LuaMarshalBinding` | 已修复，4 版 Mono 实测通过 |
| [`工作区复审-11`](#bug-r6-11) `[P1]` `pairs()` 在接口集合（`IList<T>`/`IEnumerable<T>`/`IDictionary<string,T>` 含 `"GetEnumerator()"` 键）与显式 ref/struct `IEnumerator<T>` 上失配或报错；双端 `FindMethodBySignatureKey` 漏遍历继承接口 | 已修复，4 版 Mono + Win64 IL2CPP Release Player 实测通过 |
| [`工作区复审-12`](#bug-r6-12) `[P1]` AOT 代理 `XLuaInterfaceProxyCodegen` 未将 `IntPtr` 排除出缓存委托（破坏 `三轮-XLua-01`）、实参名可遮蔽基类成员/`Type`，且 dnlib 元数据路径对 `GenericInstSig` 调用 `TryGetTypeDefOrRef()` 返回 `null` | 已修复，反射+dnlib 双路径 Roslyn C# 9.0 + Win64 IL2CPP 真机通过 |
| [`工作区复审-13`](#bug-r6-13) `[P2]` `XLuaFunction` 与 AOT 代理未对派生 `List<T>`/`Dictionary<K,V>` 放行表转换（`A-H10` 遗留）；IL2CPP `IsGenericListOrDictionaryClass` 未校验公有无参构造 | 已修复，4 版 Mono + Win64 IL2CPP Release Player 实测通过 |
| [`工作区复审-14`](#bug-r6-14) `[P2]` `XLuaTable` 混合列表/字典转换未按 `CanProxyInterface` 和 1D 数组收窄 `convertTables`，且 `CastToType` 缺循环表最大深度防护 | 已修复，4 版 Mono + Win64 IL2CPP Release Player 实测通过（官方 IL2CPP UT 253→255/273） |
| [`工作区复审-15`](#bug-r6-15) `[P2]` 静态 `params object[]` 点号传类型表被误剥首参；Mono 静态重载存在二次剥离；IL2CPP `TryMaterializeDefaultParam` 缺 `Class::Init` 与 `isExplicitNull` 防护 | 已修复，4 版 Mono + Win64 IL2CPP Release Player 实测通过 |
| [`工作区复审-16`](#bug-r6-16) `[P2]` Mono `StructMarshal.PopValue<T>` 漏解包 `RawObject`、`ObjectMarshal.Push` 2参版未规范化装箱 64 位整数、`MetaBinding.GetInheritanceDistance` 多层接口距离算错 | 已修复，4 版 Mono 实测通过 |
| [`工作区复审-17`](#bug-r6-17) `[P2]` `adaptor.lua` 误判 `CS` 根表或覆写非 `CS` 根下引用的 `CS.*` 占位符 | 已修复，4 版 Mono 实测通过 |
| [`工作区复审-18`](#bug-r6-18) `[P2]` `XLuaInterfaceProxyCodegen` 未拒 C# 8/9 非公有抽象接口或 `internal get` 属性、未逐层更新泛型基类实参、asmdef `"autoReferenced"` 判断过脆 | 已修复，反射+dnlib 双路径 + Roslyn C# 9.0 验证通过 |
| [`工作区复审-19`](#bug-r6-19) `[P2]` `CheckGenerateAll.GetLinkXmlFingerprint` 未跳过 `Assets/` 下 `.`/`~` 隐藏目录且漏扫已注册 UPM 包中的 `link.xml` | 已修复，Editor 专项验证与真机构建通过 |
| [`工作区复审-20`](#bug-r6-20) `[P3]` `xluacompat.lua` `__zlua_xlua_clear_ns_cache` 先清空占位表再失效路径，导致已缓存局部命名空间表上的点分隔 `Alias` 重绑失效；`AddLil2cppSourceCodeToXcodeproj2022OrNewer` 去重正则仅匹配 2 次连续重复；IL2CPP `PushCachedBoxedInteger` 补 `lua_checkstack` | 已修复，4 版 Mono + Editor + Win64 IL2CPP 真机通过 |
| [`agy-数值-01`](#bug-c54895a0d3e2) Win64 IL2CPP 在 `DoString`、表与函数的 `object` 返回值以及批量读取中返回 `XLua.Cast` 包装对象，丢失实际装箱数值类型 | 已修复，最终快照独立验收通过 |
| [`十轮-原型-01`](#bug-7df1204d6f89) Lua 表转普通 C# 对象时复制了原型字段，并触发计算型 `__index` | 已修复，最终快照独立验收通过 |
| [`五轮-封送-01`](#bug-ffedd9b557cd) Mono 普通方法和委托忽略返回槽的 `UserData`、`Bytes`，委托的 `ActualTypeUserData` 也丢失实际派生类型 | 已修复，五版 Mono 和 Win64 IL2CPP 的返回值封送均通过最终快照独验 |
| [`五轮-封送-02`](#bug-05dddc7a64dc) Mono 将带合法 `Bytes` 字节数组形参的公有方法和构造器排除，Lua 无法调用 | 已修复，五版 Mono 和 Win64 IL2CPP 的字节串形参、委托及构造器均通过最终快照独验 |
| [`六轮-重载-01`](#bug-36f44348832e) Editor 重载 `MarshalAs` XML 后，已用过的委托类型继续按旧字段顺序封送 | 已修复，真实 Unity Editor 热重载 7/7、重启后 2/2，最终快照独验通过 |
| [`九轮-索引-01`](#bug-d0bcb0ca4f14) 索引属性声明的封送规则不会传给 `get_Item` 与 `set_Item` | 按已发布的显式访问器约定通过最终快照独验。原夹具 8/10，两条属性自动传播的旧断言仍失败 |
| [`agy-可选-02`](#bug-ab76f8f097ba) 省略 `decimal` 常量形参时，原版 xLua 取声明的默认值，ZXLua 对缺少 `HasDefault` 的形参要求显式传值 | 按现行 HasDefault 约定，最终快照独立验收通过 |
| [`agy-可选-03`](#bug-8391073f8f66) Win64 IL2CPP 在省略非空可空枚举形参时传入错误值 | 已修复，五版 Mono 和 Win64 IL2CPP 可空枚举专项各 28/28，最终快照独验通过 |
| [`四轮-加载-01`](#bug-72cb7caa0199) 自定义加载器未命中时，StreamingAssets 遮蔽了 `package.path` 首位的同名补丁 | 已修复，五版 Mono、Unity Editor 及三版 Win64 Player 的补丁优先和资源回退均通过最终快照独验 |
| [`四轮-加载-02`](#bug-355033f0e7d6) 新建另一 Lua 环境后，原环境的显式加载器被同名随包资源遮蔽 | 已修复，五版 Mono、Unity Editor 及三版 Win64 Player 的加载器隔离均通过最终快照独验 |
| [`四轮-委托-01`](#bug-1e9c21c2e976) Mono 动态委托桥丢失结构体封送规则，IL2CPP 桥传错 `in` 表并错误拒绝定向属性 | 已修复，五版 Mono 和 Win64 IL2CPP 各通过原 15/15 和补测 5/5，含原生 in 表与定向属性 |
| [`三轮链接-01`](#bug-fc9e0272ba8e) 修改业务 `link.xml` 后增量构建仍放行旧桥表，Player 调用新保留的委托失败 | 已修复，六种过期规则均触发预期拦截，重生成后 Win64 Player 返回 28，最终快照独验通过 |
| [`续审-10`](#bug-46201b536f89) Linux、macOS 桌面的动态模块加载与 POSIX I/O 宏配置有误 | 宏配置已修复并验证。Linux、macOS 均缺桌面构建模块、运行宿主和真实 Player 日志，实机验收受阻 |
| [`R5-B-H6`](#bug-9e49c749a99b) Mono 不能正确处理可空枚举和结构体默认参数，省略结构体时会调用显式无参构造器 | 历史子项已修复，结构体省略得 0、显式构造得 91，五版 Mono 和 Win64 IL2CPP 均通过最终快照独验 |
| [`R5-B-M2`](#bug-40fd73694271) Mono 用冒号调用静态重载时误剥首参，或因其他不适用的签名错过可用的 `int` 重载 | 已修复，冒号调用在五版 Mono 和 Win64 IL2CPP 均命中 int 重载，最终快照独验通过 |
| [`A-H10`](#bug-30ddc756de15) Lua 表转标准或派生列表、字典时会得到空集合，影响参数、返回值及嵌套字段 | 标准集合已修复，派生集合最终快照独立验收通过 |
| [`A-H13`](#bug-425468256a3c) 自定义加载器的路径、默认调试名、空脚本和 BOM 处理不正确 | 已修复，最终快照独立验收通过 |
| [`B-H4`](#bug-e94219dea8b9) 多维数组缺逐维边界检查，非零下界一维数组的类型识别、转换及 `to_table` 导出异常 | 索引与读写已验证，有界一维数组导出最终快照独立验收通过 |
| [`B-M11`](#bug-d4d198639e57) Mono 委托对 `ActualTypeUserData`、参数元数据及 `Nullable<T>` 的 byref 封送有误，数组 API 也有边界错误，静态常量可被覆盖，`to_bytes` 对布尔和字符数组的处理与 IL2CPP 不一致 | 历史子项已修复，拒绝布尔和字符数组字节导出已在五版 Mono 和 Win64 IL2CPP 通过最终快照独验 |
| [`六轮-映射-01`](#bug-b01fb195c8af) 混合序列转 `List<int>` 时，遇到不可赋值元素会抛错并中断整个列表转换 | 独立验收通过 |
| [`agy-可选-01`](#bug-ad3b1b36856d) Mono 调用含 17 个整数实参的方法或构造器时，错误排除唯一适用的 `params` 重载 | 独立验收通过 |
| [`三轮-XLua-01`](#bug-e7ef22952748) `IntPtr(7)` 与整数 7 共用一个表键，后写覆盖先写 | 独立验收通过 |
| [`三轮-XLua-02`](#bug-1b4acfe8420d) 带返回类型的 Call 会把短结果补齐到类型表长度 | 独立验收通过 |
| [`三轮-XLua-03`](#bug-b186bb7ccefd) 根表的空字符串键直接可读，按路径读取失败、写入抛错 | 独立验收通过 |
| [`R1`](#bug-a791366f6f62) 泛型扩展接收者的实例方法缺失 | 独立验收通过 |
| [`R2`](#bug-d653b016db1d) 交叉扩展重载的实例调用错误执行了业务方法 | 独立验收通过 |
| [`R3`](#bug-021bbd75cf65) 公开的 `Dispose(bool)` 遮蔽显式无参释放方法 | 独立验收通过 |
| [`R4`](#bug-ec7e008b5f4d) 返回具体枚举器时，显式接口成员无法遍历 | 独立验收通过 |
| [`R5`](#bug-d9a37366a195) 重挂别名时忽略已写入的业务值，误报成功 | 独立验收通过 |
| [`R6`](#bug-550a92e330a8) 挂载别名可遮蔽原始 C# 静态属性 | 独立验收通过 |
| [`P1`](#bug-fbeae7c18667) AOT 接口参数 `UnderlyingTable` 遮蔽代理持有的 Lua 表 | 独立验收通过 |
| [`P2`](#bug-acbbb742c752) 裁剪输入准备失败后旧成功标记仍可放行构建 | 独立验收通过 |
| [`首轮 01`](#bug-5e3782d733dd) 泛型继承重载遇到更深的派生类型时报歧义 | 独立验收通过 |
| [`首轮 02`](#bug-c3e65c472497) 已传类型前缀的泛型扩展方法仍报缺参，实例入口找不到方法 | 独立验收通过 |
| [`首轮 03`](#bug-64b697a7c9bc) Lua 函数转交 `sbyte[]` 时混淆有符号与无符号字节数组重载 | 独立验收通过 |
| [`首轮 04`](#bug-2922bb3b68ae) 工作线程释放 LuaFunction 被拒绝前已清空委托缓存 | 独立验收通过 |
| [`首轮 05`](#bug-06ec9880a249) AOT 接口代理遗漏闭合泛型接口与继承它的接口 | 独立验收通过 |
| [`首轮 06`](#bug-2362cce598bb) 同平台切换 Development 与 Release 后，构建仍放行旧产物 | 独立验收通过 |
| [`首轮 07`](#bug-ffcb6272ef7b) 显式枚举接口与有参同名方法并存时选错入口 | 独立验收通过 |
| [`首轮 08`](#bug-f6c1ebf5d9b9) C# 和 Lua 设置的闭包环境在没有 `_ENV` 上值时读回不一致 | 独立验收通过 |
| [`首轮 09`](#bug-8aa474bdc957) 预读命名空间后，合法的别名挂载被误判为冲突 | 独立验收通过 |
| [`首轮 10`](#bug-9384fb80a747) 先导出并读取嵌套类型，再导出外层类型时误报冲突 | 独立验收通过 |
| [`首轮 11`](#bug-6b6d7d8b69f5) IL2CPP 的 `decimal` 重载筛选遗漏装箱宽整数 | 独立验收通过 |
| [`首轮 12`](#bug-76b439508d71) Lua 5.4 的 `pairs` 丢失关闭值，提前退出不会释放 C# 枚举器 | 独立验收通过 |
| [`运行时续审-01`](#bug-cdb7737a2fd0) `GetFunction<T>` 可静默返回另一个模块的函数 | 已修复并验证通过 |
| [`运行时续审-02`](#bug-319c9379eedf) 已传入正确的泛型类型前缀，重载分派仍报缺少前缀 | 已修复并验证通过 |
| [`运行时续审-03`](#bug-0f60cb80645d) Mono 按实例调用扩展方法时，无法区分基类和派生类接收者 | 已修复并验证通过 |
| [`运行时续审-04`](#bug-7f5aaf76f938) 未配置 C# 加载器时，`GetFunction<T>` 拒绝绑定 Lua 已加载的模块 | 已修复并验证通过 |
| [`运行时续审-05`](#bug-7d4028d82925) 隐藏 Lua 全局 `collectgarbage` 会让 C# 的 GC 控制和内存读数一起失效 | 已修复并验证通过 |
| [`运行时续审-06`](#bug-a24cf3d112ea) 工作线程上的 `Dispose()` 被拒绝后，主线程重试也无法释放资源 | 已修复并验证通过 |
| [`运行时续审-07`](#bug-f2dfc7d4274e) Mono 的 `AddBuildin` 重复注册同名模块会保留所有旧委托 | 已修复并验证通过 |
| [`增量-01`](#bug-3eafb593b34c) Generate/All 中途失败后，混合了两次生成结果的目录仍能通过构建检查 | 已修复并验证通过 |
| [`增量-02`](#bug-f45ab31e9bcf) 迁移适配器挂载一个类型，会破坏已有命名空间或类型的成员查找 | 已修复并验证通过 |
| [`增量-03`](#bug-627274294d49) 关闭 ZLua 后，构建预处理会清空项目原有的自定义 IL2CPP 路径 | 已修复并验证通过 |
| [`增量-04`](#bug-8609c3dbf9a3) 缺少内置 Lua 脚本时，生成器会把空脚本当成有效产物 | 已修复并验证通过 |
| [`增量-05`](#bug-32dc763771ae) Mono 的通用传参把 `sbyte[]` 转成 Lua 二进制字符串 | 已修复并验证通过 |
| [`增量-06`](#bug-6fd98f799161) 脚本重新赋值 `_G` 后，新建 `LuaEnv` 的 `Global` 会指向另一张表 | 已修复并验证通过 |
| [`增量-07`](#bug-94d03d8cfcf8) Lua 5.1 中，存活的宽整数键超过 4,096 个后，每新增一个键都扫描整个装箱缓存 | 已修复并验证通过 |
| [`增量-08`](#bug-2f5d7e5eadab) `pairs` 不能遍历显式实现 `IEnumerable.GetEnumerator()` 的 C# 集合 | 已修复并验证通过 |
| [`增量-09`](#bug-c27c55104ce3) IL2CPP 对 Lua 对象计算哈希时，在 32 位目标上会将 32 位指针右移 32 位 | 已修复并验证通过 |
| [`增量-10`](#bug-24f0b1b223a3) 点分隔的导出路径已有业务值时，适配器会报告成功，却没有挂上目标类型 | 已修复并验证通过 |
| [`增量-11`](#bug-42f2edf39e91) Lua 5.2–5.5 的 `setfenv` 兼容实现会丢掉没有 `_ENV` 上值的函数环境 | 已修复并验证通过 |
| [`专项-01`](#bug-ba515e985025) 跨程序集继承的字段和属性会把 `MarshalAs` 规则应用到无关成员 | 已修复并验证通过 |
| [`专项-02`](#bug-c71de35631fe) 接口在 Editor 和 Player 的成员不同，会生成无法编译的 Player 代理 | 已修复并验证通过 |
| [`专项-03`](#bug-89e2cdce9346) Player 程序集内一处条件编辑器调用，能让整个程序集的接口代理消失 | 已修复并验证通过 |
| [`专项-04`](#bug-62c6449e56c9) 放在 Editor 目录的 `[CSharpCallLua]` 静态清单失效 | 已修复并验证通过 |
| [`专项-05`](#bug-7771738ce9f0) 直接标在预编译 DLL 接口上的 `[CSharpCallLua]` 被漏扫 | 已修复并验证通过 |
| [`专项-06`](#bug-a82016b3c33d) 只调整泛型重载声明顺序，就能改变 XML 别名指向的方法 | 已修复并验证通过 |
| [`专项-07`](#bug-9feacb186201) 未定义的 XML 封送类型通过校验，直到原生编译才报错 | 已修复并验证通过 |
| [`续审-01`](#bug-765fc63b4f4a) 安装指纹遗漏保留时间戳的原生源码改动 | 已修复并验证通过 |
| [`续审-02`](#bug-1904f5392751) 同版本重装会用旧基线替换新的干净 HybridCLR 源码 | 已修复并验证通过 |
| [`续审-03`](#bug-9d2526078497) Lua 5.1 的同值宽整数键不能稳定回读或覆盖 | 独立验收通过 |
| [`续审-04`](#bug-aa40f9a385f8) 域重置异常后帧末协程无法处理后续重置请求 | 已修复并验证通过 |
| [`续审-05`](#bug-1ab07e7dc11a) IL2CPP 裁剪整数构造器后，装箱宽整数转 `decimal` 可能损失精度 | 已修复并验证通过 |
| [`续审-06`](#bug-7029cb1e5bcd) Xcode 后处理误删不同的脚本阶段 | 已修复，Windows Editor 分支验证通过 |
| [`续审-07`](#bug-543a5ebfe9d4) IL2CPP 枚举转换无法正确读取名称、组合标志和数值字符串 | 已修复，原生解析函数复测通过 |
| [`续审-08`](#bug-e140297aa2ca) IL2CPP 的 UTF-8 解码丢失无效字节两侧的有效文本 | 已修复，原生解码函数复测通过 |
| [`续审-09`](#bug-206375d3f579) 基类同名方法遮蔽派生类声明的属性 | 已修复，Mono 实测与 IL2CPP 源码核验通过 |
| [`续审-11`](#bug-7bb496eb6691) Win64 ZLuaVM 允许给内联向量设置 uservalue | 已修复并验证通过 |
| [`联合复审 1`](#bug-5c046a96cdad) 生成 AOT 接口代理时，泛型签名检查对泛型定义自身递归 | 已修复并验证通过 |
| [`联合复审 2`](#bug-3b413fb7a0d6) AOT 生成器将 Editor 专用接口写入 Player 产物 | 已修复并验证通过 |
| [`联合复审 3`](#bug-6df3cb83a4ca) 只有空委托桥接桩时构建检查仍放行 | 已修复并验证通过 |
| [`联合复审 4`](#bug-0b85792fa67d) JIT 回退位置在第 65,535 条指令之后截断 | 已修复，源码核验通过 |
| [`联合复审 5`](#bug-ba4815459bf5) 超出 `int` 范围的 Lua 整数在数值重载间选错签名 | 已修复，Mono 实测与 IL2CPP 源码核验通过 |
| [`联合复审 6`](#bug-5c394a570389) Mono 未将 Lua 表正确匹配到自定义接口形参 | 已修复并验证通过 |
| [`联合复审 7`](#bug-f6341c4b34ef) IL2CPP 对 Lua 表匹配接口重载时忽略实际 AOT 代理注册情况 | 已修复，源码核验通过 |
| [`联合复审 8`](#bug-d1a07ee4ee2f) 批量枚举 Lua 表时遗漏装箱的宽整数键和值 | 已修复并验证通过 |
| [`联合复审 9`](#bug-ee92c88b3006) IL2CPP 静态调用扩展方法重载时未正确计入接收者 | 已修复，源码核验通过 |
| [`联合复审 10`](#bug-7da31ac5b9ac) 零字节键被错当成内联向量的第一个分量 | 已修复并验证通过 |
| [`联合复审 11`](#bug-dddd874aab25) 一个循环编译失败会阻止同函数内其他循环进入 JIT | 已修复并验证通过 |
| [`联合复审 12`](#bug-da4fa4408cc6) Lua 表转 C# 对象时写入私有 setter | 已修复并验证通过 |
| [`联合复审 13`](#bug-64f77d3e4c70) 完整遍历结束后未释放 C# 枚举器 | 独立验收通过 |
| [`联合复审 14`](#bug-b0b411043abf) `xlua.util.cs_generator` 耗尽后继续调用 `MoveNext()` 行为错误 | 已修复并验证通过 |
| [`联合复审 15`](#bug-ce0ea3b786cd) 迁移适配器导出外部类型和嵌套类型时依赖注册顺序 | 已修复并验证通过 |
| [`联合复审 16`](#bug-7680545278fe) 数组维长和下界转为 32 位整数时未校验范围 | 已修复，五版 Mono 和 Win64 IL2CPP 各通过数组范围专项 3/3，退出 0 |
| [`联合复审 17`](#bug-7a1c2569770b) 原生宽整数解析接受非法符号和含内嵌 NUL 的字符串 | 已修复并验证通过 |
| [`IL2CPP 原生运行时`](#bug-f24ca52fcbbc) 原生构建出现 C2665、C2660，另有 `ArrayMarshal.cpp` 相对引用导致 C1083 | 已关闭，编译通过 |
| [`Unity Editor / Mono`](#bug-c11d40e162b6) 对象缓存释放签名和数值读取方法可见性导致 CS7036、CS1061、CS0122 | 已关闭，编译通过 |
| [`R5-A-C1`](#bug-2673df9b4765) `OP_CALL` `ttisCclosure` 填充 IC 将 `ZLUA_IC_CALL_CTOR_F3` 的 `Il2CppClass*` (`ptrD`) 误强转为 `Table*` 写 `zlua_ic_cached \|= 1`（IL2CPP 类元数据破坏） | 已修复并验证通过 |
| [`R5-A-C2`](#bug-c54f09bfb742) `zlua_vm_call_indexer_set` 预装箱 `ZVEC` 后离开帧解除 GC 根再调 `luaD_checkstack(L, 5)`（`Udata*` 悬垂 UAF） | 已修复并验证通过 |
| [`R5-A-C3`](#bug-eeae453fc917) `RefObjFieldString` 在活跃 Lua 帧直接调用 `lua_checkstack(L, 2)` 导致 `ci->top` 永久增长（单循环栈暴涨至 `stack overflow`）且缺 `extern "C"` 异常兜底 | 已修复并验证通过 |
| [`R5-A-C4`](#bug-fad1d14dc9c7) Native JIT `OP_CALL` 未对未物化调用准备寄存器执行 `CheckRegSafeAfterDeopt`（`OP_IDIV`/`OP_MOD` 合法 Deopt 后崩溃/误调） | 已修复并验证通过 |
| [`R5-A-C5`](#bug-37cfc944afb4) Native JIT `OP_MOVE` 对 `JV_PTR` 漏更新 `regs[a].originPc`，绕过全部三处 Deopt 安全检查（崩溃/读写错误对象） | 已修复并验证通过 |
| [`R5-A-C6`](#bug-9ef6e2a20183) Mono `LuaTableInterfaceProxy` 动态生成接口方法漏转发 `modreq`/`modopt`（`in` 参数与 C# 9 `init` 必抛 `TypeLoadException`）且 `in` 键索引器发射非法 IL | 已修复并验证通过 |
| [`R5-A-H1`](#bug-c33678edeeaf) `zlua_fast_try_push_cs_str` 在 `luaD_checkstack(L, 1)` 前判空缓存槽（紧急 GC 清槽后空指针解引用）且 C 帧未更新 `L->ci->top` | 已修复并验证通过 |
| [`R5-A-H2`](#bug-11cb7890a59c) `OP_SETTABLE` 整数数组快路径漏判 `h->zlua_mt_kind == 0`，篡改密封 `List`/`T[]` 元表 `mt[1]`/`mt[2]` 绕过反密封与 IC 失效 | 已修复并验证通过 |
| [`R5-A-H3`](#bug-25ae6018b8f7) Native JIT `OP_GETUPVAL` `ZVEC3` 别名复用到循环临时槽后残留旧 `curLiveMask` 位，Deopt 守卫漏验 `ra.vreg == r` 致写回陈旧值 | 已修复并验证通过 |
| [`R5-A-H4`](#bug-c51bff74a803) `MetadataUtil::GetXLuaBaseLuaReference` 直读 `luaReference` 未验 `disposed`/`_disposedFlag`/`_domainId`，已释放对象回传 Lua 泄露复用的注册表槽 | 已修复并验证通过 |
| [`R5-A-H5`](#bug-46306b4c13a0) `byRefOutParamMask` 排除 `OpaqueValue` `out` 参数，静默丢弃 `i < 64` 的 `[LuaMarshalAs(OpaqueValue)] out T` 返回值 | 已修复并验证通过 |
| [`R5-A-H6`](#bug-f740ad47896d) `this ref MyStruct` 扩展方法写回误受 `byRefOutParamMask` 门控（bit 0 清零），结构修改静默丢失 | 已修复并验证通过 |
| [`R5-A-H7`](#bug-b9d7890e0f0f) `InvokeStaticMethodDispatch` 试探冒号去 `self` 命中单方法桶短路（无类型校验）破坏合法点号调用；`InvokeGtapThenFallback` 回退前破坏性 `lua_remove(L, 1)` | 已修复并验证通过 |
| [`R5-A-H8`](#bug-7c396b09b774) `5.3.3.patch` 遗漏 `lgc.c` `sweepstep` `GCestimate` 修复（`zlua_ud_freelist` 致 Debug 断言中止 / Release 无符号下溢永久停摆自动 GC） | 已修复并验证通过 |
| [`R5-A-H9`](#bug-6e6ee038ebf2) `XLuaInterfaceProxyCodegen` 对 5 类合法接口生成不可编译 C#（嵌套泛型、多参索引器、指针/`Span`/`ref` 返回、混合交错+多维数组、`_res`/`value` 碰撞与超 511 字符类名） | 已修复，C# 关键字成员专项验证通过 |
| [`R5-A-H10`](#bug-3983cd0feed5) AOT 缓存接口代理热路径违背多项 xLua 语义（值类型 `nil` 返回抛错、`byte[]` 推成 userdata、无默认构造 POCO 抛错、泄露原始 `LuaScriptException`、缺桥未回退及 Editor 下遮蔽 Mono 代理） | 已修复并验证通过 |
| [`R5-A-H11`](#bug-0686386b538c) 双端接口代理 `AddEvent`/`RemoveEvent` 均按抽象 `System.Delegate` 取表值，Lua 表存 Lua 函数或已订阅 Lua 委托时必崩 | 已修复并验证通过 |
| [`R5-A-H12`](#bug-838e6cddc4b8) Mono `PopTypedValue` / `CSharpToLuaBridgeExpressionBuilder` 三重回归：`Nullable<MyStruct>` 抛 `InvalidCastException`、含接口字段结构体失败、`decimal` 截断/溢出；`PopDelegateValue` 绕过 `NilReturnAsDefault` 破坏原生 ZLua 严格语义且 `[UserData]` 值类型 `nil` 返回 NRE | 已修复并验证通过 |
| [`R5-A-H13`](#bug-45198072c6a5) Mono xLua 兼容三项高危缺口：`LuaArgMatcher` 尾部 `out` 占位符反超精确元数重载并丢弃实参；`ConstructorEmitter` 漏改 `GetMaxLuaArity` 致多构造/单构造结构体 `out` 占位失败；`LuaTableInterfaceProxyFactory` 未过滤非 public/`ref` 返回/指针/`ByRefLike` 且 `TableCast` 异常泄漏 `ownedTable` | 已修复并验证通过 |
| [`R5-A-M1`](#bug-0ef7dd4a8106) `zlua_writeback_zvec_from_slot` 缺少 `rttype(dst) == origZvecTt`（及栈上界）校验，setter 重入改写变量后被写回覆写 | 已修复并验证通过 |
| [`R5-A-M2`](#bug-78a24bebd5d4) 密封后对 `mt.__index`/`mt.__newindex` 执行 `rawset`/热修复仅递增 `shape_ver`/`epoch` 未反密封，内联 `ZVEC2`/`ZVEC3` 字段访问仍直通绕过热修函数 | 已修复并验证通过 |
| [`R5-A-M3`](#bug-36c6fb92d920) Apple Silicon 多 `lua_State` 共存时 `DestroyCodePool` 未调用 `DrainPendingFrees(pool)`，永久泄漏共享 4 MiB `MAP_JIT` 池块直至全进程所有状态关闭 | 已修复并验证通过 |
| [`R5-A-M4`](#bug-979a008fa468) IL2CPP `ref`/`in` 与按值 `T` 同分致 `M(T)`+`M(in T)` 报 `ambiguous`，`StructMarshal::PopValue` / `Lua2CSMarshalUnityVector*` 未解包 `XLua.RawObject`；Mono `[LuaCallCSharp]` 扩展方法与同名实例方法并存报 `ambiguous` | 已修复并验证通过 |
| [`R5-A-M5`](#bug-42aa9cc3ce0a) `HasNestedCollectionMember` 漏检 `T[]`、`Nullable<T>` 及嵌套抽象/无参构造缺失类；Mono `ObjectMarshal.Push` 未解包 `IXLuaTableProxy`/`ILuaTableBackedProxy`（`object[]` 泄露代理类名）；Mono 代理硬编码 `"Item"` 忽略 `[IndexerName]` | 已修复并验证通过 |
| [`R5-A-M6`](#bug-9efcd4ff6bb1) `MirrorDirectoryVerified` 中断时，部分替换的 DLL 会污染禁用 HybridCLR 时使用的本地缓存 | 已修复并验证通过 |
| [`R5-A-M7`](#bug-94423dcc954f) 受保护元表干扰 `xlua.util.state`，清缓存未重置扩展类状态，接口形参匹配有误，`Decimal.ToDouble` 直调遗漏类初始化 | 已修复并验证通过 |
| [`R5-B-C1`](#bug-1ead749ec198) IL2CPP `TryMaterializeDefaultParam` 对 `in string` / `in object` 默认参数按值类型 `ZLuaObjectUnbox` 拷贝载荷作指针（调用即 SEGFAULT） | 已修复并验证通过 |
| [`R5-B-C2`](#bug-f3f4a9920983) Mono Pre-5.3 `LuaDll.lua_tointeger` / `lua_try_tointeger` 在 LuaJIT / 32 位 5.1 下截断 >32 位整数，且对 `NaN`/`Inf`/`1e20` 产生 C 浮点转整型 UB 垃圾值 | 已修复并验证通过 |
| [`R5-B-C3`](#bug-ebd466432627) Mono `ObjectRegistry.s_freeCacheKeys` LIFO 栈引发确定性 ABA：单次 `Push` 内复用的 `cacheKey` 被陈旧 `__gc` 误逐出存活对象并二次释放键 | 已修复并验证通过 |
| [`R5-B-H1`](#bug-298ce6c73101) IL2CPP `HasSameMethodSignature` 绑定 `staticMethods` 时也剥离扩展方法第 0 参，静默删除静态扩展类重载（如 `Enumerable.Sum`） | 已修复并验证通过 |
| [`R5-B-H2`](#bug-052a103cd95f) IL2CPP `DelegateBridge::PopDelegateByRefOut` 误检 `stackSlots <= 1`（`out` 恒为 `0`），首槽为 `nil` 时清空整个 `UnpackedValues` `out` 结构体；且 `CreateByRefParamMeta` 对 `out` 设 `requireWrite = false` | 已修复并验证通过 |
| [`R5-B-H3`](#bug-555da63f4129) Mono `CSharpToLuaBridgeExpressionBuilder` `long`/`ulong`/整数委托快路径绕过 `PrimitiveMarshal`（Pre-5.3 截断 `long.MaxValue`/装箱 `Int64` 变 `0`；Lua 5.3+ 浮点 `3.7` 转 `Func<int>` 静默返回 `0`） | 已修复并验证通过 |
| [`R5-B-H4`](#bug-66d44ebfcdee) Mono `LuaArgMatcher` 对装箱 `bool`/`Enum` 给出 20 分精确匹配，但 `PrimitiveMarshal.PopBool` 与 `TryReadBoxedOrRawNumeric` 拒收导致运行时抛错 | 已修复并验证通过 |
| [`R5-B-H5`](#bug-ce18f5d52a87) Mono `PrimitiveMarshal.PopDecimal` 边界校验用严格 `<`/`>`，`±2^96`（含 `PushDecimal(decimal.MaxValue)` 舍入值）漏判抛未捕获 `OverflowException` | 已修复并验证通过 |
| [`R5-B-M1`](#bug-27a0d35cc8d2) IL2CPP `FullGenericSharingReflectionInvoke` 仍对全部 `byref` 推送 `OpaqueValue` 并忽略多返回 `ref`/`out` 写回，与 `DelegateBridgeCodgen.cs` 不一致 | 已修复并验证通过 |
| [`R5-B-M3`](#bug-32560123fc75) 缺少 `lua_checkstack(L, nArgs + nRet + 4)`，且多返回 `ref`/`out` 写回硬编码 `LuaMarshalType.Default` 丢弃参数级 `[LuaMarshalAs]` | 已修复并验证通过 |
| [`R5-B-M4`](#bug-a0c6e77419e6) `PopFromLuaTable` 无保护 `lua_getfield`（`__index` `error` 跨反向 P/Invoke `longjmp` 崩溃）及循环表无限递归；`ByValInstanceOps.CreateBlittableInvoker` 对 `ref`/`out` 指针参数发射非法 `stelem.ref` | 已修复并验证通过 |
| [`R4-A-C1`](#bug-701279736f5c) `MethodBridge::DefaultInvokeLuaMethod<true>` 对所有 `out` 参数误按 `void` 解引用（IL2CPP 下段错误 / 堆破坏） | 已修复并验证通过 |
| [`R4-A-C2`](#bug-01cb81dab776) `zlua_jit_exec_or_compile_loop` 在 `consecDeopts >= 16` 时无活跃嵌套保护即 `delete meta`（递归 JIT 循环堆 UAF / Double-Free） | 已修复并验证通过 |
| [`R4-A-C3`](#bug-2e36b50464f2) `TypeRegistryArray::CreateTypeTable` 密封后写 `__len` 触发自动反密封，致全部 `T[]` 丧失 FastMT kind 3 / 数组 IC / JIT 数组快路径 | 已修复并验证通过 |
| [`R4-A-C4`](#bug-423e900a65a7) `SZARRAY_*`、`OBJ_FIELD_*`、`ZLUA_IC_CALL_INST_OBJ_R4` IC 与 JIT 缺失运行期 `obj->klass` / `arg0->klass` 校验（换元表类型混淆 / 任意堆读写） | 已修复并验证通过 |
| [`R4-A-H1`](#bug-9f1632538af4) `zlua_vm_call_indexer_set` 快路径在 `zlua_fast_leave_frame` 前写回闭合/C 上值 `ZVEC` 静默丢失 | 已修复并验证通过 |
| [`R4-A-H2`](#bug-e61a30edf584) `zlua_rt_populate_get_ic`/`set_ic` 无 `Protect` 直调 `TryGetOrRegisterInlineVecTag` 触发 `.cctor`/扩栈致 `base` 悬垂 | 已修复并验证通过 |
| [`R4-A-H3`](#bug-636d5de928d2) `LuaException::CallLuaError` 无 `lua_checkstack(L, 1)` 压栈抛错 + >2048B 报错 `std::string` 跨 longjmp 泄漏 | 已修复并验证通过 |
| [`R4-A-H4`](#bug-30cb05dd16c2) `StructMarshal` 与 `CompositeMarshal` 将含托管引用大结构体暂存至 Boehm GC 不可见的 C++ 原生堆 + 指针属性 ABI 漏判 `IsPointerType` | 已修复并验证通过 |
| [`R4-A-H5`](#bug-2d786f4ab5e3) PUC-Rio Lua 5.3 补丁 `5.3.3.patch` 未同步 V3 安全修复（残缺清零、哨兵帧 `nil`、缺 `L->nny`、OOM 无保护分配） | 已修复并验证通过 |
| [`R4-A-H6`](#bug-6b02845afedd) IL2CPP 委托桥（`DelegateBridgeCodgen.cs`）与 FGS 反射调用为展开参数分两次校验致 Lua 栈空间不足 | 已修复并验证通过 |
| [`R4-A-H7`](#bug-d24dab0e494a) Lua 5.1 装箱 `Int64`/`UInt64` 及精确装箱基元在 Mono/IL2CPP 重载决议中错选 `object` 重载 | 已修复并验证通过 |
| [`R4-A-H8`](#bug-669b8a106108) HybridCLR 镜像吞掉旧 DLL 删除异常且空源目录误复用旧缓存，导致新旧混合或陈旧 DLL 流入代码生成 | 已修复并验证通过 |
| [`R4-A-M1`](#bug-a2df306f86f3) IC 缓存未标记关联元表，元表回收后可能继续使用过期缓存 | 已修复并验证通过 |
| [`R4-A-M2`](#bug-104b701ff4e6) `Func<T>`、`Cast<T>` 与 `LoadString<T>` 的快速委托路径对 nil 返回值和含嵌套集合的类型处理错误 | 已修复并验证通过 |
| [`R4-A-M3`](#bug-b347849bb2af) 泛型导入接受非法类型实参，结构体全浮点构造快路径会绕过可选和变参重载 | 已修复并验证通过 |
| [`R4-A-M4`](#bug-71e9f56bde19) Native JIT 没有正确回收和复用已释放函数的代码块，反复热更新会耗尽代码池 | 已修复并验证通过 |
| [`R4-A-M5`](#bug-1b0ae6400dc2) Lua 5.1 的 `pairs` 会误用保护标记上的 `__pairs`，绕过真实元表 | 已修复并验证通过 |
| [`R4-A-M6`](#bug-633cf7c7f58d) 枚举键值对序列时误按字典迭代，首项键为空会提前终止遍历 | 已修复并验证通过 |
| [`R4-A-M7`](#bug-ce6471bf5acc) 向量快路径只按名称识别类型，将其他程序集中的同名结构体误内联 | 已修复并验证通过 |
| [`R4-B-C1`](#bug-6688f32e5cee) `TypeRegistryArray.cpp` `ArrayInstanceLen` 与 `GetArrayThis` 缺失运行期 `IL2CPP_CLASS_IS_ARRAY(obj->klass)` 校验（Release 构建任意内存读写） | 已修复并验证通过 |
| [`R4-B-C2`](#bug-24340238ba4d) IL2CPP `InstanceTarget.cpp` 与 Mono `StructMarshal.cs`/`InstanceTarget.cs` 对外部短 full userdata 缺失或倒置长度校验（堆越界读） | 已修复并验证通过 |
| [`R4-B-H1`](#bug-4216cce07e28) IL2CPP `DelegateMarshal::Push` 与 Mono `DynamicBridgeFactory.TryGetLuaMethod` 误将多播委托解包为单个 `LuaMethod`，丢失其余订阅者 | 已修复并验证通过 |
| [`R4-B-H2`](#bug-4441a253eaca) IL2CPP 与 Mono 委托创建失败触发 `LuaMethod` 终结器双重 `luaL_unref`（另附 Mono `GetFunction` 句柄泄漏） | 已修复并验证通过 |
| [`R4-B-H3`](#bug-eb41beca3a0f) Mono `LuaEnv.GetOrCreateModuleFunctionRef` 无保护 `lua_getfield` + Pre-5.3 `LuaDll.lua_isinteger` 将 `±Inf`/`1e30` 误判为整数 | 已修复并验证通过 |
| [`R4-B-M1`](#bug-5cafc1d7ccf1) 原生方法推送返回值与多个 `out` 值前未检查所需 Lua 栈空间 | 已修复并验证通过 |
| [`R4-B-M2`](#bug-623ed5418ca0) IL2CPP 无法按已选重载解包装箱结构体或向量，Mono 解释式调用器误接收 byref 返回类型 | 已修复并验证通过 |
| [`R3-A-C1`](#bug-3de740a31a59) 内联 `ZVEC` setter/indexer 回调后读取 `L->top` 之上的死槽（GC UAF / 覆写）+ 闭合上值写回静默丢失 | 已修复并验证通过 |
| [`R3-A-C2`](#bug-efc3e0d142bf) 伪造 0 字节 userdata 堆越界读 + IC/JIT 漏验 `IsByObj()` 魔数 + 复用过期 `ZLuaICSlot` 残留旧 `ptrF` | 已修复并验证通过 |
| [`R3-A-C3`](#bug-cc30298279b8) JIT `CommitCode` 整页 `RX↔RW` 翻转遇 C# 重入编译致 DEP/NX 崩溃 + macOS Apple Silicon 全局 `MAP_JIT` 池无锁数据竞争 | 已修复并验证通过 |
| [`R3-A-C4`](#bug-569533f79230) 循环中段 Deopt 读取未物化 `RS_IMM_*` 临时寄存器（读出 `nil`/旧值）+ `OP_MOVE` `originPc` 覆盖绕过预调用回写校验 | 已修复并验证通过 |
| [`R3-A-H1`](#bug-afaab47c9ecf) 密封元表 / IC / JIT 失效多处旁路（直接改元表不解封、`OP_CALL` 漏检元表、`OP_SELF`/静态方法覆盖已有键漏失效、JIT 缺运行期 `shape_ver` 守卫） | 已修复并验证通过 |
| [`R3-A-H2`](#bug-66302f4c53aa) Unity 6000.5.0+ 硬编译失败：4 处直调 `il2cpp::vm::Object::Unbox` 未走 `ZLuaObjectUnbox` | 已修复并验证通过 |
| [`R3-A-H3`](#bug-45a8ffbb9912) `zlua_fastmt.cpp` 4 个 VM 回调辅助缺少 `luaD_checkstack` | 已修复并验证通过 |
| [`R3-A-H4`](#bug-a023b1513d7e) `zlua_box_zvec_to_udata` 对伪索引（`lua_upvalueindex`）误用 `savestack/restorestack` 且缺 GC 写屏障 | 已修复并验证通过 |
| [`R3-A-H5`](#bug-0783d10e0db8) 8 个快速表写入函数与 `lua_setlocal` 在 JIT 循环内未递增 `zlua_ic_epoch` + `zlua_fast_intern_shortstr` 无 `pcall` 保护 | 已修复并验证通过 |
| [`R3-A-H6`](#bug-69ea8449b382) 双后端 `FunctionCall` 超 ~18 参数缺 `lua_checkstack` + `TableTryGet*` 异常泄漏栈槽 | 已修复并验证通过 |
| [`R3-A-H7`](#bug-52cb1b3debf9) `ObjectRegistry::OnReleaseObjectUserData` 每次正常 GC 无条件失效全部 IC 致 4 MiB `CodePool` 耗尽 | 已修复并验证通过 |
| [`R3-A-H8`](#bug-2ffe3ce3534c) `ObjectMarshal::Pop` 三处创建 `XLua` 包装对象无异常回滚致泄漏注册表引用 | 已修复并验证通过 |
| [`R3-A-M1`](#bug-b099794af571) 委托桥低估多槽参数和多返回值所需的 Lua 栈空间 | 已修复并验证通过 |
| [`R3-A-M2`](#bug-2e04e1c89cd7) JIT 循环和快速调用的异常路径未正确恢复调用帧及循环计数 | 已修复并验证通过 |
| [`R3-A-M3`](#bug-5a1d19f9feb4) 环境构造异常未回滚，部分表操作遗漏异常包装，Mono 转换视图更新顺序错误且无法读取装箱字符串 | 已修复并验证通过 |
| [`R3-A-M4`](#bug-c15dcab12596) `xlua.util.state` 在 C# 调用期间切换对象元表，IC 也遗漏对象方法命中及 nil 检查 | 已修复并验证通过 |
| [`R3-B-C1`](#bug-cfd1e32e7dd9) `StructRegistry::OnReleaseByValUserData` 无异常边界且未校验 userdata，抛 C++ 异常穿透 C Lua 帧致 `std::terminate()` | 已修复并验证通过 |
| [`R3-B-H1`](#bug-6dabbce1ccd7) FGS 引用类型属性配置 `LuaMarshalType::OpaqueValue` 传出悬空栈地址 `&ret`（Stack UAR）或抛错 | 已修复并验证通过 |
| [`R3-B-H2`](#bug-ed93e5a86e83) 全部 16 份上游 Lua 5.1–5.5 补丁存在 `savedKey` 跨 GC 堆 UAF + `zlua_vm_call_getter/setter` 缺栈检查 | 已修复并验证通过 |
| [`R3-B-H3`](#bug-565b247edf75) `ObjectRegistry` 7 处 `unsafe` 路径解引用 `(ZLuaObjectUserData*)lua_touserdata` 前未校验 `lua_rawlen` | 已修复并验证通过 |
| [`R3-B-M1`](#bug-437bac9cf823) 处理待释放的 Lua 引用时可能重复释放，或在互斥区域内触发回调 | 已修复并验证通过 |
| [`R3-B-M2`](#bug-44b35205bef8) 整数检查误收数字字符串、非有限数及越界值，数组创建也漏验秩上界和向量数组类型 | 已修复并验证通过 |
| [`R3-B-M3`](#bug-510a9523f7f8) 被过滤的方法会占用桩名称，阻止同签名的有效方法生成 AOT 桩 | 已修复并验证通过 |
| [`R3-B-M4`](#bug-32f9d8d1744f) 类型元数据检查未能识别自定义 `ref struct` | 已修复并验证通过 |
| [`R2-A-C1`](#bug-616eb2caa8f6) 循环 JIT 在检查容量前越界写入 `vregIsLuaReg[24]` | 已修复并验证通过 |
| [`R2-A-C2`](#bug-7740cfaae73b) x86-64 `JOP_ADD_ZVEC3` 在 `v = v + v`（`dx == ax == bx`）时误发 `subps` 归零 | 已修复并验证通过 |
| [`R2-A-C3`](#bug-521b01d65511) Win64 `EmitDirectCX64Bytes` 临时寄存器 `R10`/`R11` 覆盖活跃虚拟寄存器 `kMap[5..6]` | 已修复并验证通过 |
| [`R2-A-C4`](#bug-640d3cfe04d6) `OP_MOVE` 循环临时寄存器别名复用及外层局部变量赋值丢失 | 已修复并验证通过 |
| [`R2-A-C5`](#bug-2ebd2ebbd0a6) `JG_REG_F64` 无条件接受整数并强转 `double`，破坏 Lua 5.3 64 位整数类型与精度 | 已修复并验证通过 |
| [`R2-A-C6`](#bug-33d7bb0d1b71) `HoistUpvalObj`/`upvalTblGuarded` 复用漏验 `expectedMt`/`Table*` + `upvalTblGuarded[64]` 越界读写 | 已修复并验证通过 |
| [`R2-A-C7`](#bug-4bd499bfc4a1) `LoopBuilder::Build` 编译期未检 `zlua_shape_ver` 直接解引用已释放 `ic->ptrB`（Heap UAF） | 已修复并验证通过 |
| [`R2-A-C8`](#bug-77af2df0292c) `deoptRestartPc` 错算与未物化寄存器致 Deopt 调 `nil` 崩溃 / 双重副作用 | 已修复并验证通过 |
| [`R2-A-C9`](#bug-8748edfcd926) JIT 外部 C# 调用缺少 `CallInfo` 栈帧、`catch(...)` 防护与重入 `zlua_ic_epoch` 失效（`std::terminate` / 栈溢出 / 悬空对象 UAF） | 已修复并验证通过 |
| [`R2-A-C10`](#bug-6ed520e25748) 虚方法 / 接口 / 事件 / `arg0` / `List<T>` IC 仅守卫 Lua `metatable`（视图类型）而非具体 `Il2CppObject::klass` | 已修复并验证通过 |
| [`R2-A-C11`](#bug-2a1c66fbb762) `ZLUA_IC_OBJ_METHOD`/`STATIC_METHOD` 缓存 `mt->zlua_index` 裸 `TValue*` 致 UAF + `OP_CALL` IC 缓存可回收 `CClosure*` 无失效致 ABA 误调 | 已修复并验证通过 |
| [`R2-A-C12`](#bug-e73f290c6d7b) `OP_CALL` IC 填充期间在 Lua 帧无保护创建元表致 `L->stack` 重分配后 `ra`/`args`/`base` 悬空 UAF | 已修复并验证通过 |
| [`R2-A-C13`](#bug-7cf80c35c70a) 64 槽 `TString*` 键缓存双重 UAF（紧急 GC + `__gc` 重入驱逐）与 `Shutdown` 根泄漏 | 已修复并验证通过 |
| [`R2-A-C14`](#bug-44bc093965f9) 内联 `Vec2`/`Vec3` 探测 `ProbeInlineVecFlags` 对 `in Vec3` (`byref`) 运算符崩 SIGSEGV、缺 `Explicit`/`Pack` 校验并在注册期执行用户副作用代码 | 已修复并验证通过 |
| [`R2-A-C15`](#bug-3a73fc8a5756) `ldo.cpp` 零开销 C++ EH 未用 RAII 恢复 `L->errorJmp` + `lprefix.h` 破坏 macOS/Linux 编译 + `luaconf.h` `loslib_c` 破坏 iOS Lump 编译 | 已修复并验证通过 |
| [`R2-A-C16`](#bug-7561cb209425) `DelegateBridgeCodgen` 与 `MarshalMeta::EnsureInlineVecTagSlow` 忽略 XML `LuaMarshalAs` 规则，在 `UnpackedValues` 返回时截断并破坏 Lua 栈 | 已修复并验证通过 |
| [`R2-A-C17`](#bug-e9064cbc8e0a) `LuaAppDomain.ActiveDomainId` 跨多 `LuaEnv`/`Reset`/`ShutdownForXLua` `__gc` 重入被毒化 + `Reset` 后 `AddLoader` 失效 | 已修复并验证通过 |
| [`R2-A-H1`](#bug-0f1c868f7ae9) 切换 `enableNativeJit`/`enableInlineMathStructs` 后 `zlua_vm_config.h` 保持旧值且安装检查不提示重装 | 已修复并验证通过 |
| [`R2-A-H2`](#bug-61b4404ee8e7) 使用 `zluavm-5.3`/`ZLuaVM`/`luajit-2.1.*` 别名导致构建前检查无限报需重装 | 已修复并验证通过 |
| [`R2-A-H3`](#bug-ad9e0ea58491) macOS Apple Silicon Hardened Runtime 限单一 `MAP_JIT` 区域导致 64 KiB 用满无法扩容；`CommitCode` 失败残留不可执行页 & `JitVec` OOM 越界 | 已修复并验证通过 |
| [`R2-A-H4`](#bug-492d6590c0dd) 数值 `for` 循环外部变量 `i`（`R(forBaseReg + 3)`）赋值被 JIT 忽略（`300 → 3223`） | 已修复并验证通过 |
| [`R2-A-H5`](#bug-c5812b2b672e) 10+ 处 IR 生成直接覆写 `ir->vregType[a]` 致 ARM64 `V8..V15` 高 64 位破坏及 Deopt 槽类型错乱 | 已修复并验证通过 |
| [`R2-A-H6`](#bug-26f470a3e4c6) Roslyn 自动属性 `<Prop>k__BackingField` 绕过破坏 `new` 隐藏属性、枚举尺寸不匹配越界写及自定义/织入/`init` setter | 已修复并验证通过 |
| [`R2-A-H7`](#bug-f93be6dcb10c) `luaV_finishget`/`luaV_finishset` 仅 hop 0 检查密封元表/内联 `ZVEC`，代理表链式访问污染全局 `setterTable` 并泄漏裸 getter | 已修复并验证通过 |
| [`R2-A-H8`](#bug-cc3dbd55f97f) `OP_GETTABLE` `needAnchor` (`A == B`) 在 `__index` 协程 `yield` 时每轮泄漏 `+1` 栈槽致栈溢出 | 已修复并验证通过 |
| [`R2-A-H9`](#bug-f69f6a6aabfe) 静态表 IC 漏设 `h->zlua_ic_cached = 1` 且未验 `shape_ver`；JIT `EnsureLuaRegLoaded` 对小型非 ZLua userdata 堆越界读 | 已修复并验证通过 |
| [`R2-A-H10`](#bug-7cfca08226ff) `xlua.metatable_operation` 未失效内联 `ZVEC` 快路径；`Udata` uservalue 截断 `ZVEC` `tt_`/`z_`；`zlua_vm_call_setter`/`indexer_set`/`xlua.access` 丢弃 `ZVEC` 写回 | 已修复并验证通过 |
| [`R2-A-H11`](#bug-e22eadce34b6) `ZLUA_FAST_METATABLE == 0` 编译失败；`IsInlineVec3CandidateType` 漏拒 `ExplicitLayout` 致 12B `memcpy` 越界；`Lua2CSMarshalUnityVector2/3/4` 拒收 Lua 表；`xlua.cast` 同类型值类型多余装箱 | 已修复并验证通过 |
| [`R2-A-H12`](#bug-a0c31fd6cd73) `zlua_ud_freelist` 使 `sweepstep` 中 `g->GCestimate` 失步触发 `luaC_fullgc` 断言；`g->zlua_vtypes[i].mt` 未入 `markmt()` | 已修复并验证通过 |
| [`R2-A-H13`](#bug-3148677c27b9) Lua 5.1 兼容与集合遍历 4 项问题：有符号 `long` `2^53+1` 往返少 1；受保护元表 `pairs` 调 `rawget` 报错；非零下界 1D 数组 `pairs` 从 0 越界；含 `KeyValuePair` 混合 `ArrayList` 共享 `Object` 元表缓存误取 `.Key` 报错 | 已修复并验证通过 |
| [`R2-A-M1`](#bug-e6bac7570d2f) 循环 JIT 和 DirectC 共用状态造成互相禁用，代码池和反优化退避缺少限制，字节码与常量检查不完整 | 已修复并验证通过 |
| [`R2-A-M2`](#bug-203d6ce5d7cd) ARM64 `Asm::addImm`/`subImm`/`resolveAddr`/`mov` 潜在将 `SP` 与 `XZR` 混淆编码 | 已修复并验证通过 |
| [`R2-A-M3`](#bug-d9d252c452f8) `OP_CALL` 方法查找和构造器快速调用帧对调用类型的错误假设触发调试断言 | 已修复并验证通过 |
| [`R2-A-M4`](#bug-ce6939c1aeec) `luaV_finishget` 与 `zlua_vm_call_indexer_*` 在 C 栈持有未锚定 GC 对象跨回调/GC | 已修复并验证通过 |
| [`R2-A-M5`](#bug-10b749b0f7df) 内联 `ZVEC` 含 `NaN` 分量被接受为 Lua 表键，破坏 `pairs()`/`next()` | 已修复并验证通过 |
| [`R2-A-M6`](#bug-053ec64ff978) `xluacompat.lua` `bor2` 负数 `[Flags]` 枚举结果错误；`xlua.util.state` 对内联 `ZVEC` 静默失效 | 已修复并验证通过 |
| [`R2-A-M7`](#bug-ac28f1241af4) HybridCLR 禁用后 `StrippedAotAssemblyDir.EnsurePopulated` 仍用旧缓存覆盖 ZLua 产物，且源 DLL 被占用拷贝失败仍返回 `true` | 已修复并验证通过 |
| [`R2-A-M8`](#bug-608b21a5a8c3) 表形状版本与值标签未初始化，IC 非对齐读写、内存不足处理、构造器缓存和 Xbox/UWP 平台分支存在边界错误 | 已修复并验证通过 |
| [`R2-B-C1`](#bug-88fe76a8c3ff) Lua 5.3.1 补丁多个 hunk 行号与行数格式错误（含新文件 `@@ -0,2 +217,92 @@`），无法应用到 5.3.1 源码 | 已修复并验证通过 |
| [`R2-B-H1`](#bug-81458d5e8c56) IL2CPP `LuaMethod.Dispose` 非原子竞争致双 `luaL_unref` 破坏注册表空闲链表，且 `GetStateForInvoke` 未检 `disposed` | 已修复并验证通过 |
| [`R2-B-H2`](#bug-181a663a3b1f) `LuaMonoAppDomain.CreateEnv` 异常时缺回滚，将 `_luaEnv` 与 `ActiveDomainId` 锁死在半初始化态 | 已修复并验证通过 |
| [`R2-B-H3`](#bug-3eb33bdabdbb) `TypeRegistry::GetClassFromTypeTable` 调 `lua_getfield` 触发 `__index` 且未验 `LUA_TLIGHTUSERDATA`，致 `xlua.type` 污染命名空间/崩溃 | 已修复并验证通过 |
| [`R2-B-H4`](#bug-9505d87aaa02) `CommonPaths`、`BuiltinScripts.cs`、`EmmyLuaDebugger.cs` 硬编码 `Packages/com.code-philosophy.zlua`，破坏 UPM Git/Registry/`file:` 安装 | 已修复并验证通过 |
| [`R2-B-M1`](#bug-c073d5b6c768) `TypeRegistryCommon.cpp:953` 向 `Field::StaticSetValue` 传栈地址 `Il2CppObject` 而非 `Il2CppObject*`（且 `MetaBinding.cpp:1309` 未判 `static_fields` 空指针） | 已修复并验证通过 |
| [`R2-B-M2`](#bug-4bd4206c6985) `MethodOverloadResolver` 与 `ArrayMarshal::LooksLikeArrayUserData` 对非 ZLua userdata 抛异常中断重载评分 | 已修复并验证通过 |
| [`R2-B-M3`](#bug-989d0763eb01) `MetadataUtil::IsPublicProperty` 恒返 `true` 且 `MetaBinding::RegisterProperties` 暴露 `private set`/`get`/`init`（IL2CPP 与 Mono 分裂） | 已修复并验证通过 |
| [`A-C1`](#bug-3a6e9e53cb30) Lua 5.3 V3 快路径与 `zlua_fast_prepare_call` 缺少栈空间检查与 `L->ci->top` 维护（重入触发堆越界写） | 已修复并验证通过 |
| [`A-C2`](#bug-50c245d86cf1) `FastMetatable` & `MetaBinding` 对装箱值类型虚调用传错 `this` + `InvokeEventAccessor` 崩溃 + 漏检 FGS 桩 | 已修复并验证通过 |
| [`A-C3`](#bug-6143f159d48f) `FastMetatable` & `MetaBinding` 将 `ref T` / `ref readonly T` 返回属性和方法误判为值返回 | 已修复并验证通过 |
| [`A-C4`](#bug-6d1b8c605c26) `xlua.access`（IL2CPP）向 `Field::SetValue` / `StaticSetValue` 传入栈指针 `Il2CppObject` 致堆/GC 破坏 + 写 `const` 字段越界 | 已修复并验证通过 |
| [`A-C5`](#bug-1b90b6d87598) `StringMarshal::PopFromRawUtf8` 短字符串缓存写 `AllocateFixed` 缺少 GC 写屏障（Incremental GC 下 UAF） | 已修复并验证通过 |
| [`A-C6`](#bug-a1c546f88f90) 生成的委托桥遗漏按值 `OpaqueValue` 参数的 `OpaqueParameterScope` 清理（C++ 栈 UAF） | 已修复并验证通过 |
| [`A-C7`](#bug-bb6ad75d8ec6) 旧 `LuaTable` / `LuaFunction` 缺少 `domainId` 可能释放新状态存活引用 + `g_domainId` 跨线程 Data Race | 已修复并验证通过 |
| [`A-C8`](#bug-dd0ec1d7303c) `XLuaFunction.Action<T...>` / `Func<T..., TResult>` 快路径在 IL2CPP AOT 缺闭合委托桥接时直接崩溃（无回退） | 已修复并验证通过 |
| [`A-C9`](#bug-b584ef623912) `XLuaFunction` 委托缓存用 `is`（协变/逆变）而非精确类型比较，破坏封送并绕过 `FastDelegateEligibility` | 已修复并验证通过 |
| [`A-C10`](#bug-a16685a082a1) 表访问及托管回调中未受保护的 Lua C API 调用可终止宿主进程 + `PushTableAndGetFieldByIl2CppString` 空指针崩溃 | 已修复并验证通过 |
| [`A-C11`](#bug-6a4ddf6352c0) `xlua.get_generic_method`（IL2CPP）空指针崩溃 + 泛型实参数量/约束未校验致 IL2CPP 膨胀越界读 | 已修复并验证通过 |
| [`A-C12`](#bug-25dc388f0492) `ObjectMarshal::Pop` 新增快路径未验 `LUA_TUSERDATA` 直接解引用 `lua_touserdata`（`lightuserdata` 立即 SIGSEGV） | 已修复并验证通过 |
| [`A-C13`](#bug-6a4c8278e4f5) `SetChunkEnv` / `LuaFunction.SetEnv` 会改写闭包捕获的数据并在 Lua 5.2+ 污染兄弟闭包 `_ENV` | 已修复并验证通过 |
| [`A-C14`](#bug-ea1d1c8d7b7f) IL2CPP 首个 `LuaEnv` 跳过帧泵注册和状态关闭 | 已修复并验证通过 |
| [`A-H1`](#bug-52487d7e84b5) `ExtractRefSelf` 漏验类型兼容性 + `zlua_ud_freelist` 复用未清零 | 已修复并验证通过 |
| [`A-H2`](#bug-88fe07967490) `BlitF2/F3/F4` 在 `Explicit` / `Pack < 4` 结构体上 ABI 错乱 | 已修复并验证通过 |
| [`A-H3`](#bug-16237d3a36e2) 快速调用在更新 Lua 栈顶前触发 GC，终结器可覆盖已填充的返回槽 | 已修复并验证通过 |
| [`A-H4`](#bug-b40708afce49) 4 参结构体构造快路径（`Vector4`/`Color`/`Quaternion`/`Rect`）成为死代码 | 已修复并验证通过 |
| [`A-H5`](#bug-deab2a6d9cc1) `FastMetatable` `extern "C"` 钩子中 `ExtractStringArg` 位于 `try/catch` 之外 | 已修复并验证通过 |
| [`A-H6`](#bug-6a0b8ef2c07b) `xlua.release(obj)` 清空 `ud->obj` 但保留元表 -> Release 模式 SIGSEGV | 已修复并验证通过 |
| [`A-H7`](#bug-eb24c5037c12) IL2CPP 的 `xlua.access` 对装箱结构体、空实例和可空属性读取有误，Mono 的 `private_accessible` 漏掉私有访问器、事件和构造器 | 已修复并验证通过 |
| [`A-H8`](#bug-8d63354cca97) `XLua.RawObject` / `XLua.Cast.*` 在 C#→Lua Push 阶段提前解包 | 已修复，包装类型传入 Lua 已复测 |
| [`A-H9`](#bug-9eb8f127e0ee) `uint64.*` 精度丢失与强转 UB | 已修复并验证通过 |
| [`A-H11`](#bug-fe7e41f77965) `XLuaFunction` / `XLuaTable` 漏包 `LuaScriptException -> XLua.LuaException` | 已修复并验证通过 |
| [`A-H12`](#bug-d5a0130ae821) `LoadString<MulticastDelegate>` / `Cast<MulticastDelegate>` 致 IL2CPP 原生 SIGSEGV | 已修复并验证通过 |
| [`A-H14`](#bug-865ca6b13dc8) 创建 `XLua.LuaEnv` 会覆盖原生模块加载器 + 多 `LuaEnv` 生命周期泄漏及 `Reset` 失效 | 已修复并验证通过 |
| [`A-H15`](#bug-a3e2af6c5d59) `LuaTable.CastToType` IL2CPP 裁剪失效、原始类型静默返回默认值、嵌套表泄漏 ref、区域设置敏感 | 已修复并验证通过 |
| [`A-H16`](#bug-19dfa6c57b47) `xlua.util.state` 改写共享 setter，`setfenv(0)` 误改模块环境，协程入口误判主线程、丢失 nil 后续参数，Mono 内置加载器初始化异常未捕获 | 已修复，协程子项复测通过 |
| [`A-H17`](#bug-f75097caf344) Mono 与 IL2CPP 行为分裂：重载索引器、泛型构造语法、`__eq` 跨类型/装箱比较崩溃 | 已修复并验证通过 |
| [`A-M1`](#bug-791698b8d4bb) `LuaTable.Get<int>` 的回退路径对同一次读取调用两次 `__index` | 已修复并验证通过 |
| [`A-M2`](#bug-3100372b5d0c) `LuaTable.ForEach<TKey,TValue>` 未过滤值类型，IL2CPP 收集键值时若转换抛错会泄漏注册表引用 | 已修复并验证通过 |
| [`A-M3`](#bug-021c53d222d7) `LuaFunction.Func<TResult>` 快路径未排除 `decimal` 与含嵌套集合 POCO，且 `nil`/无返回值在 Mono/xLua 返回 `0` 但在 IL2CPP 快委托抛类型错 | 已修复并验证通过 |
| [`A-M4`](#bug-011f82f23b52) `DoString`/`LoadString`/`SetEnv`/`SetMetaTable` 未校验传入的 `LuaTable` 是否已 `Dispose` | 已修复并验证通过 |
| [`A-M5`](#bug-2a107cbb371e) `xlua.load_assembly` 误清空用户通过 `LuaEnv.Alias` 注册的别名，且 `CS.*` 永久负缓存使后续 `load_assembly`/`Alias` 失效 | 已修复并验证通过 |
| [`A-M6`](#bug-34eb0888cf4a) `xlua.tofunction` 每次调用后未 `luaL_unref` 永久泄漏一个 `LUA_REGISTRYINDEX` 引用 | 已修复并验证通过 |
| [`A-M7`](#bug-ce9a658e6596) `xlua.setmetatable`/`xlua.metatable_operation` 在 `ZLUA_FAST_METATABLE == 1` 下直接 `lua_rawset` 未刷新/反密封 VM 缓存导致覆盖 `__index`/`__newindex` 静默失效，且对 `Nullable<T>` 返回 `nil` 元表崩溃 | 已修复并验证通过 |
| [`A-M8`](#bug-914c78eba494) `ObjectRegistry::CastInPlace` 多视图缓存误驱逐、异常撕裂及 `Nullable<T>` 剥离 `__gc` 永久泄漏 GC Root；Mono `xlua.cast(byVal, T)` 意外装箱 | 已修复并验证通过 |
| [`A-M9`](#bug-8a660431ca00) IL2CPP `MetaBinding::EnablePrivateAccessible` 跳过已有公开构造/同名公开方法的私有重载 | 已修复并验证通过 |
| [`A-M10`](#bug-a0690205609c) 1-arg O(1) 重载分发忽略 `marshalType != Default` | 已修复并验证通过 |
| [`A-M11`](#bug-f8d7cfbf8fd0) `zlua_fast_tbl_get/set_*` 对 41..127B ASCII key 每次分配未回收 `LUA_TLNGSTR` 且无 `luaC_checkGC`，写路径漏调 `invalidateTMcache` | 已修复并验证通过 |
| [`A-M12`](#bug-cd5870c7fd9a) Lua 5.1 用 `pairs` 遍历 C# 集合及 Mono 的值类型枚举有误，UTF-8 路径和经过 userdata 的路径读写异常 | 已修复，路径读写复测通过 |
| [`A-M13`](#bug-13e6f3f36d5c) Mono 的事件订阅、值类型回写、`void` 返回类型位置、LuaBase 及类型别名转换有兼容缺口 | 已修复，`void` 首项独立验收通过，继承静态事件已复测 |
| [`A-M14`](#bug-2031d4e2853c) Lua 5.5 下 `GcPause` / `GcStepmul` 调参静默失效（设置 `144` 后读回 `200`）。两个后端均使用旧 `collectgarbage("setpause")` / `"setstepmul"` 选项并在失败时返回固定 `200`，未适配 Lua 5.5 的 `collectgarbage("param", "pause"/"stepmul", data)` 接口 | 已修复并验证通过 |
| [`A-L1`](#bug-8876e4aa96b0) 释放后的 `XLuaBase` 句柄不满足相等性和哈希稳定性要求 | 已修复，释放后相等性与哈希复测通过 |
| [`A-L2`](#bug-051c5d7a3c36) `XLuaCompatFastHooks` 的公开可变字段与 `TypedAccess` 静态构造存在时序耦合 | 已修复并验证通过 |
| [`A-L3`](#bug-3ecc74433399) `XLuaSignatureLoader` 缺少空值检查与资源释放，硬编码的签名长度不支持 2048 位 RSA | 已修复并验证通过 |
| [`A-L4`](#bug-1a6efe5c02d8) `HotfixDelegateAttribute` 的可见性导致单独程序集无法引用 | 已修复并验证通过 |
| [`A-L5`](#bug-2d35f14c80d8) `xlua.get_generic_method` 泄漏元数据内存，结构体封送可覆写只读字段并重复调用重写的 setter | 已修复并验证通过 |
| [`A-L6`](#bug-bdde7252f775) V3 blittable `Udata` 跳过 `luaC_checkfinalizer` 且紧急 GC 不排空 `zlua_ud_freelist` | 已修复并验证通过 |
| [`B-C1`](#bug-890613152cac) Full Generic Sharing (FGS) 全线 ABI 错乱（属性/方法/虚调用/事件/构造桩） | 已修复并验证通过 |
| [`B-C2`](#bug-53a4aa0901a4) Lua 5.1–5.5 全版本 VM 补丁 `StkId`（`val`/`key`/`obj`）Use-After-Free | 已修复并验证通过 |
| [`B-C3`](#bug-c64bfdf1d6bb) C++ UB：`longjmp`（`lua_error`/`luaL_error`）逃逸出活跃 `catch (Il2CppExceptionWrapper&)` 及 RAII 析构器 | 已修复并验证通过 |
| [`B-C4`](#bug-37a07ff3b63b) 多个 `lua_CFunction` 入口缺少异常边界，C++/IL2CPP 异常穿透 C Lua VM 帧致 `std::terminate()` | 已修复并验证通过 |
| [`B-C5`](#bug-1f78ebe9ff2d) `ref` / `OpaqueValue` 返回值的 C++ 栈 UAF 与永久泄漏 | 已修复并验证通过 |
| [`B-C6`](#bug-37c07fc7740d) 尾部孤立 UTF-16 高代理项触发 `utf8::unchecked::utf16to8` 堆越界读/崩溃 | 已修复并验证通过 |
| [`B-C7`](#bug-458482fd4200) 双后端对 `lightuserdata` / 外部 userdata / 错误 `this` 未校验致空指针或野指针 SIGSEGV | 已修复并验证通过 |
| [`B-C8`](#bug-cb4fe2e3b54f) 双后端弱值表（`__mode = "v"`）混用 `luaL_ref`/`luaL_unref` 致 Freelist 环路损坏与存活对象误驱逐 | 已修复并验证通过 |
| [`B-C9`](#bug-c97b7e5de39e) HybridCLR `ZLuaEnsureInvokable` 整段被注释，未初始化热更解释器方法调用崩溃 | 已修复并验证通过 |
| [`B-C10`](#bug-79cf78daf4ec) `DelegateMarshal` 硬编码 `sizeof(MethodInfo)+24` 堆越界读 + FGS 委托 `Resolve`/`out`/`UnpackedValues` 损坏 | 已修复并验证通过 |
| [`B-C11`](#bug-5d3728dd4e6d) `OpaqueValueMarshal` 协变 `ref` 破坏类型安全、值类型按位 reinterpret 为 `Il2CppObject*` 及缺 GC 写屏障 | 已修复并验证通过 |
| [`B-C12`](#bug-679eb3e204c9) `MetaBinding::RegisterGenericMethodGroup` 派生泛型方法遮蔽基类字段/属性时破坏 Tagged Union | 已修复并验证通过 |
| [`B-C13`](#bug-99a48feb1748) 元数据越界读：`ReadDeclaredMarshalTypeFromToken` 误调 `il2cpp::vm::Method::GetParameterToken(method, -1)` | 已修复并验证通过 |
| [`B-C14`](#bug-a98e741422c3) Editor 生成的桥接代码错取 byref 参数栈位、给委托返回值绑定错误元表，并漏掉实例属性 | 已修复并验证通过 |
| [`B-C15`](#bug-8ca4e5f076bb) [Mono 核心] `ByValInstanceOps` & `PointerMethodInvoker` 生成非法 IL `unbox.any T`（`Nullable<T>` 崩溃） | 已修复并验证通过 |
| [`B-C16`](#bug-236769228e65) [Mono 核心] `LuaEnv.Dispose()` 在 `lua_close()` 前销毁 `ClosurePin` & `~LuaEnv()` 终结器线程抛异常 | 已修复并验证通过 |
| [`B-C17`](#bug-808961a7408b) [Mono 核心] `StructOpaqueScope.EncodeHandle` 32,767 次调用后触发 LuaJIT 47-bit Panic 且 32 位溢出 | 已修复并验证通过 |
| [`B-C18`](#bug-d60169875d39) [Mono 核心] `AssemblyRegistry` 托管回调直调 `LuaDll.luaL_checkstring` 跨托管帧 `longjmp` | 已修复并验证通过 |
| [`B-C19`](#bug-1d4c22f9528f) [Mono 核心] 默认配置（未设 `ZLUA_LUA_*` 宏）无法创建 `LuaEnv` | 已修复并验证通过 |
| [`B-H1`](#bug-aec25cd69664) Lua 5.3+ `zlua_to_int64`/`PrimitiveMarshal` 把非整浮点(`1.5`)/`Inf`/`NaN` 静默变 `0` + 浮点强转 UB + `LuaCompatible.h:152` 误劫持 `luaL_tolstring` | 已修复并验证通过 |
| [`B-H2`](#bug-16b00720ccb3) 多处缺少/延迟 GC 写屏障（Incremental GC 下 UAF） | 已修复并验证通过 |
| [`B-H3`](#bug-f9aca38c5ab4) 继承静态成员跳过基类 `.cctor` + `FieldBridge` 对 `[ThreadStatic]` (`offset == -1`) 越界读写 | 已修复并验证通过 |
| [`B-H5`](#bug-bebc58037a52) `Nullable<T>` 缺陷：`PushByType` 漏解包、默认参数 4B 堆越界读、构造损坏、Mono 委托 `nil` 变 `0` | 已修复并验证通过 |
| [`B-H6`](#bug-e4bd343f8585) 泛型方法膨胀与约束错误（`zlua.inflate` 对 struct 传 `isByVal=false`、`IL2CPP_TYPE_VAR` 错索引、32 参栈溢出） | 已修复并验证通过 |
| [`B-H7`](#bug-51100f690f53) 直调 `GlobalMetadata::GetCustomAttributeTypeToken` 绕过 `MetadataCache`（破坏 HybridCLR 热更 `[LuaMarshalAs]`） | 已修复并验证通过 |
| [`B-H8`](#bug-2dc32e1b7674) `MarshalMetaUtil` 从声明类而非参数类型读 `[LuaMarshalAs]` + 生成桩忽略 XML `MarshalAs` | 已修复并验证通过 |
| [`B-H9`](#bug-c27ab19f7845) 指针签名 `IntPtr`/`UIntPtr` 不一致编译失败 + 空 struct / `Explicit` 布局生成 C++ ABI 错配 | 已修复并验证通过 |
| [`B-H10`](#bug-7085026091b5) `ToCStringLiteral` 非 ASCII `\x` 编译错/吞十六进制字符 + `BuiltinScriptsCodegen` 逼近 MSVC C2026（16380B 上限） | 已修复并验证通过 |
| [`B-H11`](#bug-02b4a8e4626d) HybridCLR 裁剪 DLL 永不刷新、旧 DLL 不清理、`HybridCLRIntegration.Enabled` 忽略禁用设置、`MarkAsInstalled` 丢指纹 | 已修复并验证通过 |
| [`B-H12`](#bug-3a7330ca84e3) `PatchApplier` / `LuaSourceCache` 进程管道死锁 + 全局 `%TEMP%` 竞态 + 非原子下载坏缓存 | 已修复并验证通过 |
| [`B-H13`](#bug-49dddbb4af3c) iOS `luaconf.h` 全局 `#define system(s)` 污染 C++ + `AssemblyRegistry.cpp:30` 缺 `extern "C"` 毁 Lua 5.1/JIT + macOS `NEW_IL2CPP_PATH` 误指 `iOSSupport` | 已修复并验证通过 |
| [`B-H14`](#bug-a604ca3e17a1) `LuaDll.cs` / `LuaDllExtension.cs` 默认 `CharSet.Ansi` 在 Windows 破坏中文等 UTF-8 字符串 | 已修复并验证通过 |
| [`B-H15`](#bug-2b7cac904ada) Blittable 结构体实例方法 `out` 参数崩溃；泛型/AutoLayout struct `StructureToPtr` 崩溃；`GetDataPointer` 返回未固定内部指针 | 已修复并验证通过 |
| [`B-H16`](#bug-6822468f170b) `MetaBinding` 未遍历接口继承链（`IList<T>`/`IDictionary<K,V>` 缺失 `.Count`/`:Add`/`:Clear`） | 已修复并验证通过 |
| [`B-H17`](#bug-38b4e71e6be2) `NestedLuaCallPendingError` 在属性/构造/委托/事件/`ZLuaLib` 未检查，错误污染后续无关调用 | 已修复并验证通过 |
| [`B-H18`](#bug-33405633f846) 值类型 `= default` 可选参数抛 `ArgumentException`；`DelegateInvokerCache` 缺 `ref`/`out`/`params`/默认参数；`ClosurePin.TryGetMethodTag` 未验证 lightuserdata 即 `GCHandle.FromIntPtr` | 已修复并验证通过 |
| [`B-H19`](#bug-01e2c2baf2cc) 指针方法/字段/属性与 ByVal 可选参数发射崩溃 | 已修复并验证通过 |
| [`B-M1`](#bug-d5f74b2f29ca) Lua 5.1 的 `luaV_settable` 用写操作查询密封静态类型表，改变了表内容 | 已修复并验证通过 |
| [`B-M2`](#bug-11f0c0a9acce) IL2CPP 访问 `MulticastDelegate`/开放泛型委托崩溃，且 `DelegateInstanceCall` 不支持默认参数/`params` | 已修复并验证通过 |
| [`B-M3`](#bug-f7650ec16110) IL2CPP 对非 opaque 实参误匹配 `byref` 重载导致抢占有效重载 | 已修复并验证通过 |
| [`B-M4`](#bug-f3cab7610f62) IL2CPP 循环/递归内 `alloca` 栈溢出风险 & `ZLuaBox` 未拒 `Span<T>`/`void`/开放泛型 | 已修复并验证通过 |
| [`B-M5`](#bug-de08c5d404d0) IL2CPP 的委托与内部调用异常路径泄漏 Lua 引用，关闭时字符串未释放，初始化失败残留状态，另有字段读取和对象判空缺失 | 已修复并验证通过 |
| [`B-M6`](#bug-855da0e846e9) IL2CPP 的 `FastMetatable` 允许从 Lua 写入 C# 的只读实例字段和静态字段 | 已修复并验证通过 |
| [`B-M7`](#bug-be642946b723) Editor Xcode 处理器硬编码 `Unity-iPhone.xcodeproj` 且两版处理器均静默跳过 `visionOS` | 已修复并验证通过 |
| [`B-M8`](#bug-28a88e560ddf) 代码生成并行读取非线程安全的 dnlib 元数据，名称及封送元数据缓存跨次残留 | 已修复并验证通过 |
| [`B-M9`](#bug-dc291a2fd1ac) 构建校验遗漏 `AliasBindings`，目录清理吞掉删除错误且未处理 Windows 长路径 | 已修复并验证通过 |
| [`B-M10`](#bug-db8c332e4907) 裁剪程序集复制和 IL2CPP 目录钩子的静态构造遗漏空检查，并硬编码当前构建目标 | 已修复并验证通过 |
| [`B-M12`](#bug-ca947c83ae73) [Mono 核心] `DelegateMarshal` 死 `WeakReference` 与 ref 泄漏；`LuaCallbackBoundary.ToLuaError` 归零嵌套深度；`LuaCallbackGate` `dlsym(RTLD_DEFAULT)` 在 Linux/macOS `RTLD_LOCAL` 失败；`LuaArgMatcher` 对多维数组/浮点匹配宽松；`LuaMethod.Dispose` 非原子竞态 | 已修复并验证通过 |
| [`B-L1`](#bug-3f699ae73b0c) `LocalInstaller` 的全局替换误改 `ZLUA_FAST_METATABLE` 定义 | 已修复并验证通过 |
| [`B-L2`](#bug-07cc91c09363) MSVC 兼容处理污染全局 `_CL_`，结束后未还原 | 已修复并验证通过 |
| [`B-L3`](#bug-fe9cc31a14dd) `LinkXmlProcess` 忽略 `target` | 已修复并验证通过 |
| [`B-L4`](#bug-5e212e0aeb9f) Lua 和 Unity 版本字符串解析对格式变化处理不当 | 已修复并验证通过 |
| [`B-L5`](#bug-8eeeac916dc7) Mono 的 `BytesMarshal` 向 Lua 传空指针构造零长度字符串，行为未定义 | 已修复并验证通过 |
| [`B-L6`](#bug-b19cd7dd71e6) 内置 `globals.lua` 依赖可被改写的 `debug.traceback` | 已修复并验证通过 |
| [`B-L7`](#bug-d2802c61a7fb) 内置 `zlualib.lua` 缺少 `zlua.signature` | 已修复并验证通过 |
| [`B-L8`](#bug-ed8cc2353964) 32 位目标的 `lua_Integer` 与 P/Invoke 声明 ABI 不一致 | 已修复并验证通过 |

## 收尾问题的最终快照实测

同一冻结版本的五版 Mono 和 Lua 5.5.0 Win64 IL2CPP Release Player 主套件各通过 133/133。数组与默认参数补充在五版 Mono 各通过 34/34，另建的 Win64 Player 连跑两次各通过 34/34。24 个阶段均退出 0。本组覆盖下列六个原编号。这六项的最终快照实测未覆盖其他原生 Lua 版本、平台、HybridCLR 或原版 xLua。[最终快照实测与日志](CODEX-REIVEW/停审收尾-最终快照-六项独立回归.zip)

- **agy-数值-01**　原 67 项逐一与修前 Player 的相同编号和业务期望比对。原失败 19 项现在均给出正确的装箱类型和值，原通过 48 项继续通过。另 11 项批量与相邻读取均通过，包括 Dictionary 和 ForEach 均得 System.Single/1.25。详见 numeric-history.csv 与 cases.csv。
- **A-H10**　原 16 项与另外 6 项派生集合对照全过。派生列表 3,5,8，派生字典及 SortedDictionary 均含 blue=5、red=3，嵌套计数 3/2。
- **A-H13**　未修改 filepath 得 @r4.plain，显式改写得 @custom/path.lua；@、= 前缀原样保留。空模块、UTF-8 BOM、仅 BOM、Resources 与 StreamingAssets 回退均成功。实际 Player 使用随构建打包的资源。
- **十轮-原型-01**　Cast、Get、指定返回类型的 Call、C# 业务形参在字段缺失时均得 8/local，有自有字段时均得 8/manual。四种转换合计触发计算型 __index 0 次，直接读取得到 computed，计数为 1。普通原型的直接与路径查询仍得 remote。
- **B-H4**　25 项数组断言通过，包括正下界 4–6 映射到 Lua 键 1–3、值 12,14,16；负下界 −2 的值为 40,15,-9。空有界数组、含 nil 的引用类型、结构体、独立副本和矩形数组拒绝项均符合约定。
- **agy-可选-02**　9 项通过。方法和构造器的可选 decimal 均无 CLR HasDefault，省略时均报告需要 1 个参数、实传 0 个；显式 1.25、2.50 均返回同值。普通整数默认值为 7，显式传 4 得 4。

同一冻结版本另有 12 个收尾编号按现行约定通过独立验收。「联合复审 16」另补齐 Win64 Player 三条数组范围断言。「续审-10」的 Linux、macOS 桌面 Player 验收受阻，仅平台宏已验证。[逐项回归报告](CODEX-REIVEW/2026-12-11-停审收尾-剩余问题最终回归.md) · [实际值、退出码与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-剩余问题最终回归.zip)

原夹具保留了四处与现行约定的差异。九轮索引器的两条旧断言要求属性规则自动传播，专项 8/10，联合进程退出 4。加载全套按旧文件路径匹配调试名，各 40/41，退出 1。可选参数全套的两条旧断言要求省略 decimal 时使用默认值，Mono 各 150/152、Win64 为 151/153，退出 1。五版 Mono 的旧数组夹具期待拒绝有界数组，各 18/19，退出 1。各项的原期望和实际值见逐项回归报告。

## 问题关联的源码与证据

- **agy-数值-01、A-H10**　[XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) · [XLuaTable.cs](Runtime/Common/XLuaCompat/XLuaTable.cs) · [ObjectMarshal.cs](Runtime/Mono/Marshaling/ObjectMarshal.cs) · [ObjectMarshal.cpp](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp) · [2026-12-11-停审收尾-修改1.zip](CODEX-REIVEW/2026-12-11-停审收尾-修改1.zip) · SHA-256 `6209aac1d23c6e0e332beb089e8c00ba1a9c0571a0b2a30e3d624126d13d451d`
- **五轮-封送-01/02、六轮-重载-01、四轮-委托-01、九轮-索引-01**　[TypedBridgeEmit.cs](Runtime/Mono/Emit/TypedBridgeEmit.cs) · [DelegateInvokerCache.cs](Runtime/Mono/Emit/DelegateInvokerCache.cs) · [BridgeMarshaling.cs](Runtime/Mono/Emit/BridgeMarshaling.cs) · [2026-12-11-停审收尾-修改2.zip](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs) · [CompositeMarshal.cs](Runtime/Mono/Marshaling/CompositeMarshal.cs) · [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs) · [DelegateBridge.cpp](ZLua~/zlua-runtime/bridge/DelegateBridge.cpp) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp) · [MetaBinding.h](ZLua~/zlua-runtime/mt/MetaBinding.h) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp) · [MarshalMeta.h](ZLua~/zlua-runtime/marshal/MarshalMeta.h) · SHA-256 `24da83d6df270ae4740106709ea109f41239ef02666e28699be47dbe33ec95a6`
- **R5-B-H6、R5-B-M2、B-M11**　[DefaultParameterUtil.cs](Runtime/Mono/Emit/DefaultParameterUtil.cs) · [MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs) · [ZLuaLib.cs](Runtime/Mono/Lvm/ZLuaLib.cs) · [2026-12-11-停审收尾-修改3.zip](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip)
- **B-H4、agy-可选-02**　[ZLuaLib.cpp](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp) · [ArrayMarshal.cpp](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp) · [SKILL.md](ZLua~/skills/zlua-array/SKILL.md) · [2026-12-11-停审收尾-有界数组及默认参数补充.zip](CODEX-REIVEW/2026-12-11-停审收尾-有界数组及默认参数补充.zip) · SHA-256 `74e9168b5e787d61b9b75d6ed5d2a93003fbde30aed61e9c9da2439887096b44`
- **A-H13、十轮-原型-01、九轮-索引-01**　[XLuaEnv.cs](Runtime/Common/XLuaCompat/XLuaEnv.cs) · [2026-12-11-停审收尾-兼容补充.zip](CODEX-REIVEW/2026-12-11-停审收尾-兼容补充.zip) · [XLuaTable.cs](Runtime/Common/XLuaCompat/XLuaTable.cs) · [StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs) · [StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp) · [LuaMonoAppDomain.cs](Runtime/Mono/Lvm/LuaMonoAppDomain.cs) · [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [LuaIl2CppAppDomain.cs](Runtime/Il2Cpp/LuaIl2CppAppDomain.cs) · [XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) · SHA-256 `8b7eeed3c2345496e24ea0cb82779259b61ca61df5521689918ef99e200127d0` · [SKILL.md](ZLua~/skills/zlua-marshal-as/SKILL.md)
- **六轮-映射-01**　[XLuaTable.cs](Runtime/Common/XLuaCompat/XLuaTable.cs) · [LuaMonoAppDomain.cs](Runtime/Mono/Lvm/LuaMonoAppDomain.cs) · [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [LuaIl2CppAppDomain.cs](Runtime/Il2Cpp/LuaIl2CppAppDomain.cs) · [XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) · [2026-12-11-六轮映射01修复.zip](CODEX-REIVEW/2026-12-11-六轮映射01修复.zip)
- **四轮-委托-01**　[CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs) · [DynamicBridgeFactory.cs](Runtime/Mono/DelegateImpl/DynamicBridgeFactory.cs) · [2026-12-11-四轮委托01修复.zip](CODEX-REIVEW/2026-12-11-四轮委托01修复.zip)
- **agy-可选-01**　[MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs) · [ConstructorEmitter.cs](Runtime/Mono/Emit/ConstructorEmitter.cs) · [ParamsArrayUtil.cs](Runtime/Mono/Emit/ParamsArrayUtil.cs) · [2026-12-11-agy可选01修复.zip](CODEX-REIVEW/2026-12-11-agy可选01修复.zip)
- **agy-可选-03**　[MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp) · [2026-12-11-agy可选03修复.zip](CODEX-REIVEW/2026-12-11-agy可选03修复.zip)
- **三轮-XLua-01/02/03、A-M13**　[XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) · [XLuaFunction.cs](Runtime/Common/XLuaCompat/XLuaFunction.cs) · [XLuaTable.cs](Runtime/Common/XLuaCompat/XLuaTable.cs) · [2026-12-11-三轮XLua修复.zip](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip)
- **R1–R6**　[MetaBinding.cs](Runtime/Mono/Mt/MetaBinding.cs) · [LuaArgMatcher.cs](Runtime/Mono/Emit/LuaArgMatcher.cs) · [BuiltinScripts.cs](Runtime/Mono/Lvm/BuiltinScripts.cs) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp) · [MethodOverloadResolver.cpp](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp) · [xluacompat.lua](ZLua~/lualib/xluacompat.lua) · [adaptor.lua](ZLua~/adaptors/adaptor.lua) · [BuiltinScripts.inc](ZLua~/zlua-runtime/generated/BuiltinScripts.inc) · [2026-12-11-二轮运行时修复.zip](CODEX-REIVEW/2026-12-11-二轮运行时修复.zip)
- **P1–P2**　[XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) · [PrebuildCommand.cs](Editor/Commands/PrebuildCommand.cs) · [2026-12-11-二轮Editor修复.zip](CODEX-REIVEW/2026-12-11-二轮Editor修复.zip)

## 原始问题记录与验证范围

以下保留各编号发现时的描述、源码位置、修复记录和各阶段的实测。

### 兼容行为约定

`A-H13` 的 xLua 自定义加载器未改写路径时采用原版模块调试名，显式改写时保留传回的名字。`十轮-原型-01` 的 xLua 转普通 C# 对象只复制 Lua 表自有字段，直接读键仍可取原型。索引器按包内方法分派约定显式配置访问器。

### agy代码审核 · 货位数组创建

Lua 创建一维、有界一维和二维整数货位数组，经 C# 按实际坐标读写，五版 Mono 各 14/14，新建 Win64 IL2CPP Lua 5.5.0 Player 两次各 14/14。 [货位实测](CODEX-REIVEW/2026-12-11-agy代码审核-货位数组创建.md) · [证据包](CODEX-REIVEW/2026-12-11-agy代码审核-货位数组创建-证据.zip)

### agy代码审核 · 业务数组导出

五版 Mono 各 16/19，Lua 5.5.0 Win64 IL2CPP Release 两次各 19/19。三项差异已补入 B-M11、B-H4。[数组实测](CODEX-REIVEW/2026-12-11-agy代码审核-业务数组导出.md) · [证据包](CODEX-REIVEW/2026-12-11-agy代码审核-业务数组导出-证据.zip)

### codex代码审核2 第十三轮 · 订单路径

核对公开 GetInPath、SetInPath、Get/Set 和两种索引器。五版 Mono 与新建 Lua 5.5.0 Win64 IL2CPP Release 各 29/29。原版 xLua v2.1.16 的 5 项差异均出现在路径经过 C# 对象后继续读写成员。七项补充对照在五版 Mono 与原版均通过。A-M12 路径子项已补证。[分项报告](CODEX-REIVEW/2026-12-11-codex代码审核2-订单路径.md) · [复跑证据](CODEX-REIVEW/2026-12-11-codex代码审核2-订单路径-证据.zip)

### codex代码审核2 第十四轮 · 仓库默认配置

通过 SetMetaTable 为两个仓库配置共享和替换默认值。ContainsKey 判定可读取的继承键，GetKeys 和 ForEach 只枚举自身条目。覆盖、删除回退、计算型默认值调用次数均符合预期。五版 Mono、原版 xLua v2.1.16 及 Lua 5.5.0 Win64 IL2CPP Release 各 21/21，未发现新问题。十轮-原型-01 处理转 C# 对象的行为，仍按原项记录。[实测报告](CODEX-REIVEW/2026-12-11-codex代码审核2-仓库默认配置.md) · [复跑证据](CODEX-REIVEW/2026-12-11-codex代码审核2-仓库默认配置-证据.zip)

### 2026-12-11 agy 审核 · 显式数值类型

<a id="bug-c54895a0d3e2"></a>**agy-数值-01，已修复，待独立验收**。Lua 5.5.0 Win64 IL2CPP Release 中，`DoString("return CS.XLua.Cast.Float(1.25)")[0]` 得到 `XLua.Cast.Float`；五版 Mono 和原版 xLua v2.1.16 均得到 `System.Single` 的 1.25。原生 `PopUntypedManaged` 直接返回托管 userdata 的包装对象。两次 Player 均有 19/67 项失败，涉及 `DoString`、`Get<object>`、`GetInPath<object>` 和函数的 object 返回值；其余 48 项通过。验收要求 19 个返回值均为正确的装箱数值，原有 48 项继续通过。原报告的 Player 覆盖 Lua 5.5.0。[分项报告](CODEX-REIVEW/2026-12-11-agy审核-显式数值类型.md) · [夹具和原始日志](CODEX-REIVEW/2026-12-11-agy审核-显式数值类型-证据.zip) **第十五轮修前补证。** 在修复前冻结副本上，Lua 5.1.5 和 5.4.8 的 Win64 IL2CPP Release 均在 DoString、表 Get<object>、函数 Call、Dictionary<string,object> 以及 ForEach<string,object> 五种入口返回 XLua.Cast.Float；业务方法的 object 形参和 object[] 元素均为 System.Single/1.25。两个批量读取入口在 Lua 5.5.0 Player 尚未复验。 [本轮实测](CODEX-REIVEW/2026-12-11-十三至十五轮审核1-集合与数值读取.md)。收尾自测在 Lua 5.1–5.5 的五版 Mono 和 Lua 5.1.5、5.4.8、5.5.0 Win64 IL2CPP Release 均通过原 67 项。原先失败的 19 项逐一返回正确的 CLR 装箱类型和值，另 48 项保持通过；第十五轮 11 项亦全部通过，含 Dictionary 和 ForEach 的 object 读取。其他平台、LuaJIT、HybridCLR、较高裁剪级别未测。[收尾夹具、源码及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改1.zip)

### codex代码审核1 第十二轮 · 数组转换

11 个业务用例在五版 Mono、原版 xLua 与 Lua 5.1.5 Win64 IL2CPP Release 上共得到 77 条一致结果。普通数组和交错数组两次转换各有独立副本，原表改动只反映到下一次转换。此范围未发现新问题。B-H4 的矩形多维数组、非零下界用例及 A-H10 的派生集合沿用原记录。[实测、原始记录位置与完整夹具](CODEX-REIVEW/2026-12-11-十二轮审核1-数组转换.md)

### codex代码审核1 第十三至十五轮 · 嵌套字典、句柄和显式数值

第十三轮在五版 Mono、原版及 Lua 5.1.5 Win64 IL2CPP 上核对标准嵌套字典的 10 种用法，覆盖传参、返回、空字典和副本修改，未发现新问题。第十四轮补证 A-L1。第十五轮将两个 Player 版本及两个批量读取入口补入 agy-数值-01。[逐项结果、源码及复跑说明](CODEX-REIVEW/2026-12-11-十三至十五轮审核1-集合与数值读取.md)

### codex代码审核1 第九、十轮自主审查

第九轮两项 Player 复现沿用 A-H10 与六轮-映射-01。第十轮比较普通 C# 配置对象的字段复制。 [报告](CODEX-REIVEW/2026-12-11-九十轮审核1-集合与配置原型.md) · [原始日志与夹具](CODEX-REIVEW/2026-12-11-九十轮审核1-集合与配置原型-证据.zip)。

| 编号 | 触发条件及实测 | 状态 |
| --- | --- | --- |
| <a id="bug-7df1204d6f89"></a>十轮-原型-01 | Lua 配置表自身只含 Quantity=8，其原型提供 Region=remote。转普通 C# 对象时，Cast、Get、带类型的 Call 和 C# 方法形参在五版 Mono 与 Win64 IL2CPP / Lua 5.4.8 均得到 8/remote，原版 xLua 2.1.16 四种均保留字段初值 8/local。计算型原型在转对象时分别调用 1 次和 0 次。 | 已复现。两个实现的直接读键都能读到原型值 **本包冻结时待产品裁决。** 现有兼容说明列出 POCO 映射，未规定是否采纳原型。选择一：保留 ZXLua 的原型默认值，四种复制入口均得 8/remote，计算原型调用 1 次。选择二：跟随原版，仅复制自有字段，得 8/local，调用 0 次。直接按键查询两边均能取 remote。原 12 项在五版 Mono、三版 Win64 Release 和原版 xLua v2.1.16 复跑。[收尾夹具、源码及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改1.zip) **已修复，待独立验收。** Cast、Get、带类型 Call 和业务形参仅复制自有成员，缺少 Region 时均得 8/local，自有覆盖时均得 8/manual。四种转换合计调用计算型 __index 0 次，随后直接读键得到 computed、累计调用 1 次；普通原型的直接读键与路径读仍为 remote。五版 Mono（Lua 5.1–5.5）及新建 Unity 2022.3.62f2 / Lua 5.5.0 Win64 IL2CPP Release 各通过 133/133，Player 安装、生成、构建、运行均退出 0。原版 xLua 2.1.16 复跑 125 项，与相应原版观察值一致。其他 Player 版本、平台、HybridCLR 未补测。[兼容补充、固定输入及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-兼容补充.zip) |

### codex代码审核1 第六、七轮自主审查

[报告](CODEX-REIVEW/2026-12-11-六七轮审核1-集合与协程.md) · [复跑证据](CODEX-REIVEW/2026-12-11-六七轮审核1-集合与协程-复跑证据.zip)。派生集合静默取空的证据已补入历史 A-H10，普通列表和字典通过。第七轮 10 个业务用例和 1 个主线程对照在 Lua 5.1–5.5 的 Mono 构建均符合预期，协程结果已补入历史 A-H16。

| 编号 | 触发条件与实测 | 状态 |
| --- | --- | --- |
| <a id="bug-b01fb195c8af"></a>六轮-映射-01 | 混合序列 `{3,false,8}` 转成 `List<int>` 时，五版 Mono 均抛出 `XLua.LuaException`，原版 xLua 2.1.16 返回 `[3,8]`。对同一张表转 `Dictionary<int,int>` 均保留第 1、3 项。列表逐项强类型读取，未应用元素可赋值检查。 | **独立验收通过。** A-M2 的 ForEach 和 A-H10 的空集合分别沿用原编号。第六轮仅测 Mono，第九轮 Player 见后文。[六轮复现](CODEX-REIVEW/2026-12-11-六七轮审核1-集合与协程.md) **第九轮记录修复前的 Player 行为。** Unity 2022.3.62f2 Win64 IL2CPP Release / Lua 5.4.8 对同一混合列表抛 XLua.LuaException，字典保留 1=3 与 3=8，后续标准列表读取完整。 [本轮实测](CODEX-REIVEW/2026-12-11-九十轮审核1-集合与配置原型.md) 修复自测使用同一份 22 项夹具。Cast、Global.Get 和指定返回类型的 LuaFunction.Call 在修前均抛错，修后均得到 [3,8]。全整数、空列表、字典、嵌套、字符串列表中间 nil 和构造器次数（2 次）通过。五版 Mono（Lua 5.1–5.5）与重新构建的 Lua 5.5.0 Win64 IL2CPP Release Player 各 22/22，进程均退出 0。原版 xLua 2.1.16 亦为 22/22。其他 IL2CPP 版本、平台、LuaJIT、ZLuaVM、HybridCLR 及性能未测。[修复、夹具与原始日志](CODEX-REIVEW/2026-12-11-六轮映射01修复.zip)。 2026-12-11 独立复验：五版 Mono（Lua 5.1–5.5）与新建 Lua 5.5.0 Win64 IL2CPP Release Player 各通过 22/22，共 132/132。三个入口均得 `[3,8]`，全整数、空表、两类字典与字符串列表中间的 `nil` 均符合预期。业务对象只构造两次，值依次为 21、34。抛错构造器执行一次，异常传至调用方，随后仍可读出 `[3,5,8]`。修前五版 Mono 的三个入口均复现异常。修后各编译与运行以及 Player 安装、生成、构建、运行均退出 0。已核对 760 个固定包文件、共享工作树五份修复源码、逐项结果与 24 个进程记录。独立复验未重建修前 Player，未复测原版 xLua、其他原生版本或平台、LuaJIT、ZLuaVM、HybridCLR 及性能。[独立验收证据包](<C:/Users/admin/.openmausbot-profiles/zxlua/workspaces/bc5366be-ce65-446f-a4cb-28d5d7797e4f/六轮-映射-01-独立验收.zip>)。 |

### 2026-12-11 审核2 · Lua 调用 C# 与 XML 重载

审核2第十至十二轮使用 Lua 5.5 比较 Mono Editor 和 Win64 IL2CPP Release。每端可空表的可选键、清空与重新写入通过 13/13 项；ref、out、in 的返回数、顺序及 nil 位置通过 8/8 项；同一结构体的类型、XML 和槽位特性优先级通过 10/10 项。所测范围无新增缺陷。历史 B-H5 的默认参数和委托问题另有原项。[逐轮报告](CODEX-REIVEW/2026-12-11-十至十二轮审核2-可空结构体封送.md) · [复跑证据](CODEX-REIVEW/2026-12-11-十至十二轮审核2-可空结构体封送-证据.zip)

| 编号 | 已核验的触发条件和影响 | 状态与验收 |
| --- | --- | --- |
| <a id="bug-ffedd9b557cd"></a>五轮-封送-01 | Mono 普通方法和 C# 委托的返回槽标注 UserData、Bytes，实际仍分别得到 string 和数组 userdata。声明基类的委托标注 ActualTypeUserData 后无法调用派生方法，普通方法同条件返回 73。两条快速路径均按声明类型入栈，普通方法仅特判实际类型。 | **已修复，待独立验收**。修复前： 五版 Mono 结果一致。Lua 5.5 Win64 IL2CPP 三种规则均通过。同签名交替调用、结构体多返回、ref/out 与默认基类对照通过。[报告](CODEX-REIVEW/2026-12-11-五六轮审核2-封送与重载.md) 第七轮边界对照：同样的 Bytes 规则用于 byte[] 实例字段和普通属性时，特性与 XML 的读写都保持逐字节内容，并能区分空串与 nil。Lua 5.5 Mono Editor 和 Win64 IL2CPP 各 24/24 通过，本次无新增缺陷。[实测报告](CODEX-REIVEW/2026-12-11-七轮审核2-字节字段和属性.md) · [原始日志](CODEX-REIVEW/2026-12-11-七轮审核2-字节字段和属性-证据.zip) 收尾自测：Lua 5.1–5.5 五版 Mono 与新建 Win64 IL2CPP 5.5 Release 的原业务组各 12/12，逐项同值。方法及委托的 UserData 均得 userdata，Bytes 均得 Lua string 及字节 0、65、255，实际类型返回均可调用派生方法得 73。默认声明类型、同签名委托、ref/out 对照通过。Lua 5.5 Mono 字节字段及普通属性另测 24/24。其他 IL2CPP 版本与平台未测。 [本次补丁、逐项断言与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip)。 |
| <a id="bug-05dddc7a64dc"></a>五轮-封送-02 | Mono 以表达式能否处理形参特性筛除公有方法。普通方法的 byte[] 形参仅添加合法 Bytes 特性后，Lua 调用报 member not found。同形参的 C# 委托收到 0、65、255 后返回 320。 | **已修复，待独立验收**。修复前： 五版 Mono 一致。Lua 5.5 Win64 IL2CPP 同一普通方法和委托均返回 320。[逐版日志与业务用例](CODEX-REIVEW/2026-12-11-五六轮审核2-封送与重载-证据.zip) 第八轮补证：同一筛选还会排除带 Bytes 形参的唯一公有构造器，Lua 调用类型表失败。二进制串、空串、nil 三种输入均复现；改用 XML 的构造器、XML 静态方法和带 out 的特性方法均按预期接收。Lua 5.5 Mono 10/16 通过，Win64 IL2CPP 16/16 通过。[构造器实测](CODEX-REIVEW/2026-12-11-八轮审核2-字节构造器.md) · [复跑证据](CODEX-REIVEW/2026-12-11-八轮审核2-字节构造器-证据.zip) 收尾自测：五版 Mono 及新建 Win64 IL2CPP 5.5 的公开实例方法、C# 委托接收 0、65、255 均返回 320。各端字节构造器及静态方法原 16/16，覆盖特性和 XML 的二进制串、空串与 nil、带 out 的方法和默认构造器对照。其他 IL2CPP 版本与平台未测。 [本次补丁、逐项断言与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip)。 |
| <a id="bug-36f44348832e"></a>六轮-重载-01 | 在 Editor 通过 Reload MarshalAs XML 把结构体输入顺序从 X,Y 改为 Y,X。注册表已更新，先调用过的委托类型仍返回 12,27，重取委托或新建 LuaEnv 同样复现。首次调用的另一类型及重启 Editor 后的原类型均返回预期的 17,22。 | **已修复，待独立验收**。修复前： Lua 5.5 Mono Editor。同一进程 4/7 通过，重启验证 2/2 通过。委托类型缓存保留编译时捕获的规则。[报告及复跑命令](CODEX-REIVEW/2026-12-11-五六轮审核2-封送与重载.md) 收尾自测：真实 Lua 5.5 Mono Editor 菜单热重载同进程 7/7，重启 2/2。规则 X,Y 改为 Y,X，原委托、新取同类型委托、首次调用的另一类型及新 LuaEnv 均返回 17,22。重载前原值 12,27。其余四版 Mono 未跑菜单热重载；Player 的规则在生成时确定。 [本次补丁、逐项断言与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip)。 |
| <a id="bug-d0bcb0ca4f14"></a>九轮-索引-01 | 索引属性声明 Table（特性或 XML Property）后，通过 get_Item 读结构体仍得 userdata:5,21。直接将规则设到 getter 返回槽得 table:5,21。独立读取元数据时，属性为 Table、getter 返回槽为 Default。 | **待产品裁决（未结）**。 Lua 5.5 Mono 和 Win64 IL2CPP 各有 2/10 项与属性规则应继承至 getter 的预期不符。普通属性及访问器 XML 对照通过。包内文档列出属性封送，也说明索引器按方法分派。[双端实测](CODEX-REIVEW/2026-12-11-九轮审核2-索引属性封送.md) · [原始日志](CODEX-REIVEW/2026-12-11-九轮审核2-索引属性封送-证据.zip) 复核包内 [调用约定第 45 行](ZLua~/skills/zlua-lua-call-csharp/SKILL.md#L45) 和 [封送说明第 11 行](ZLua~/skills/zlua-marshal-as/SKILL.md#L11)：前者规定索引器按方法分派，后者允许属性配置封送。两处均未规定属性规则是否传播到访问器。agy代码审核亦未在已审材料中找到明确约定。历史 A-H17 涉及重载选择。本条继续列为适用范围待确认。 收尾复测：五版 Mono 和新建 Win64 IL2CPP 5.5 各 8/10。原断言失败仅为 AttributeBook-get、XmlBook-get，各得 userdata:5,21；显式配置 get_Item 的 Return 得 table:5,21。Lua 5.5 Editor 的四组绑定元数据 4/4。两种选择：① 保持按访问器配置，属性规则不传播；② 未显式配置时让访问器继承属性规则，使现有两个 getter 的返回类型改为 table。包内未规定此优先级，保留原行为。联合进程实际退出 4，其余 48 个修复及委托用例均通过。未测多键索引器、其他平台或较早版 IL2CPP。 [本次补丁、逐项断言与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip)。 **收尾取值：采用显式访问器配置。** 包内封送说明已写明索引属性规则不传播，get_Item 返回槽与 set_Item 的 value 形参可分别设置。待最终快照按此约定独验，保留原 8/10 与进程退出码。 |

### 2026-12-11 尾部可选参数

Lua 调用 C# 方法和构造器时的尾部可选参数。用同一份 133 项断言夹具实跑五版 Mono（Lua 5.1–5.5，每版 124/133 通过）与 Unity 2022.3.62f2 Win64 IL2CPP Release Player（Lua 5.5.0，129/133 通过），覆盖必填 + 双尾部可选参数（int/string/bool）的方法与构造器、0 vs 2 与 1 vs 2 重载（正逆序）及扩展/`out`/泛型对照，核心正向用例双端全通过。[双端实测报告及复跑说明](CODEX-REIVEW/2026-12-11-agy审核-可选参数.md)。R5-B-H6 结构体默认值子项与 R5-B-M2 静态冒号去 self 子项均已在原行补证重开。

| 编号 | 实测与验收条件 | 状态 |
| --- | --- | --- |
| <a id="bug-ad3b1b36856d"></a>agy-可选-01 | 17 个整数调用重载方法或构造器，固定签名排除了唯一适用的 `params` 候选。修复前五版 Mono 均报参数错误；Win64 IL2CPP Release Player（Lua 5.5.0）、C# 和原版 xLua 均返回 `slots/15:1:2`。验收覆盖 16、17、18 个整数及真实订单对象。 | **独立验收通过。** 修改3 自测： Mono 方法和构造器在超过 16 参的已有候选列表中补入符合最少参数数目的 `params` 重载。五版 Mono（Lua 5.1–5.5）专项各从 21/25 到 25/25，修复后进程均退出 0。17 整数两条入口均得 `slots/15:1:2`；16/18 参、Shipment 订单、固定与变参同时适用时选择固定、24 参多个变参候选均通过。完整套件各 139/146，其余 7 项与各自修前基线一致（R5-B-M2、agy-可选-02、R5-B-H6）。复跑 Lua 5.5.0 Win64 IL2CPP Release Player，本项 12/12。新增 13 项仅测 Mono；其他原生版本、平台、LuaJIT 和 HybridCLR 未测。[补丁、日志及复跑夹具](CODEX-REIVEW/2026-12-11-agy可选01修复.zip) **独立复跑（2026-12-11）。** 固定快照修前、修后分别重编，五版 Mono 每版专项 21/25 → 25/25（退出 1 → 0），完整 135/146 → 139/146（均退出 1）。方法与构造器传 16、17、18 个整数分别得到 `slots/14:1:2`、`slots/15:1:2`、`slots/16:1:2`。Shipment 省略及给齐尾参、同时适用时固定签名优先、稀疏 24 参和多个 `params` 候选的选择均符合预期。逐项实际值仅 G6-03、G6-09、X-11、X-13 改变。修后余下 7 条失败与修前一致。独立复制并复跑原 Lua 5.5.0 Win64 IL2CPP Release Player，本项 12/12，C# 对照 CS-04 通过，完整 129/133（退出 1），4 条失败属 agy-可选-02/03。未重建 Player。新增 13 条仅测 Mono，其他原生版本、平台、LuaJIT、HybridCLR 及腾讯原版 xLua 本次未测。[独立验收日志、逐项实际值及校验脚本](CODEX-REIVEW/2026-12-11-agy可选01独立验收.zip) |
| <a id="bug-ab76f8f097ba"></a>agy-可选-02 | C# 与原版 xLua 省略 `decimal rate=1.25m` 均得 1.25，五版 Mono 与 Win64 IL2CPP Release Player（Lua 5.5.0）的方法、构造器均报缺参；显式传 1.25、2.50 双端均正确。当前包内说明限定 CLR HasDefault 标志。 | **现行 HasDefault 约定自测通过，待最终快照独立验收。** 本轮由协调人采用现行规则，未设置 HasDefault 的 decimal 参数须显式传入。原版 xLua 的两个省略用例返回 1.25，ZXLua 的两个省略用例报缺参。原始兼容性测试结果保留，最终验收另列包内约定的断言。五版 Mono 和 Win64 Lua 5.5.0 IL2CPP 均重现，2 次省略报缺参，4 次显式传值均正确。包内 [默认参数约定](ZLua~/skills/zlua-default-arguments/SKILL.md) 限定 CLR `HasDefault`。本轮沿用此约定。[实测](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip) 修改2补充自测：五版 Mono 与新建 Win64 IL2CPP Lua 5.5.0 Release（运行两次）各 9/9。反射确认方法和构造器的 decimal 形参均无 HasDefault。两条省略断言均核实需要 1 参而实传 0，四条显式传值分别保留 1.25、2.50；普通整数默认值及显式值也正确。原版腾讯 xLua 2.1.16 的独立兼容对照 6/6，两个 C# 对照 2/2，方法和构造器省略均返回 1.25。历史 G6-13、G6-16 的原期望与原始输出保留。整组 34/34，进程均退出 0。未测其他原生 Lua 版本、平台及 HybridCLR。[补充包、固定源码及逐项日志](CODEX-REIVEW/2026-12-11-停审收尾-有界数组及默认参数补充.zip)。 |
| <a id="bug-8391073f8f66"></a>agy-可选-03 | P1。Win64 IL2CPP Release Player（Lua 5.5.0）省略非空 `Nullable<Enum>` 默认参数（`PriorityMode? optMode = PriorityMode.Urgent`）时，业务代码收到未初始化栈垃圾值 `-802437328`（`HasValue=true`）；同调用普通枚举 `Fast` 与 `int?=7` 正常，五版 Mono 均返回 `Urgent`。根因：`MetaBinding.cpp:385` 调 `Parameter::GetDefaultParameterValueObject`，Unity `libil2cpp` 将 `Nullable<Enum>` 的 `typeOfDefaultValue` 覆写为 `IL2CPP_TYPE_VALUETYPE`，使 `BlobReader` 跳过解码并装箱未初始化栈内存。验收需 IL2CPP Player 覆盖 `int` 及 `byte`/`short`/`long` 底层枚举的 `Nullable<Enum>` 省略与显式传入对照。 | **固定交付版专项独验通过，待最终快照回归。** 五版 Mono 及新建 Win64 IL2CPP 5.5 Player 各 28/28，退出 0。[分项独验](CODEX-REIVEW/2026-12-11-停审收尾-汇合测试.md) 修改3 在 Unity 2022.3.62f2、Lua 5.5.0 Win64 IL2CPP Release 从两个新工程复测，专项由 22/28 提升至 28/28（运行退出 1→0）。int、byte、short、long 枚举省略实得 3、237、−2345、10000000003，显式传值实得 2、11、12001、−6000000007，显式 nil 均为 null。两个原业务用例均恢复 Urgent。普通枚举、可空整数及声明 null 的枚举对照通过。两次安装、生成、构建均退出 0。全夹具 145/153→151/153，剩余两项为 agy-可选-02；五版 Mono 各 28/28。其他 IL2CPP 版本、平台及 HybridCLR 未测。[自测和复跑包](CODEX-REIVEW/2026-12-11-agy可选03修复.zip)。已与 R5-B-H6、B-H5 按根因去重。[双端报告](CODEX-REIVEW/2026-12-11-agy审核-可选参数.md) |

### 第三轮 XLua 独立验收

三轮-XLua-01、02、03 以及 A-M13 的 `void` 子项沿用原编号。修改者的[自测包](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip)记录了五版 Mono 和 Lua 5.1.5、5.4.8、5.5.0 三版 Win64 IL2CPP Release Player 各通过 34 个原审核断言及 4 组相邻用例，三个 Player 退出码均为 0。

[2026-12-11-三轮XLua独立验收.md](CODEX-REIVEW/2026-12-11-三轮XLua独立验收.md) · [2026-12-11-三轮XLua独立验收证据.zip](CODEX-REIVEW/2026-12-11-三轮XLua独立验收证据.zip)。复测使用 `D:\tmp\zxlua-round3-xlua-final-mcd2t9gd\package` 的只读输入副本，旁边的 `sha256.json` 校验 770 个文件，清单 SHA-256 为 `c1a61a075f1f1245d9c107b1a1bc707d46e2a7f7f25cc787a868c759223b0762`。760 个实现、包配置和依赖文件与修改者自测清单逐一匹配，其余 10 个为文档及其元数据。

## 2026-12-11 第四轮问题记录

模块加载的验证范围包括多个加载器的顺序、模块名传递及正常回退。[2026-12-11-四轮审核1-模块加载.md](CODEX-REIVEW/2026-12-11-四轮审核1-模块加载.md) · [2026-12-11-三轮审核1-XLua接口-复跑证据.zip](CODEX-REIVEW/2026-12-11-三轮审核1-XLua接口-复跑证据.zip)

### 第四轮模块加载审核结果

| 编号 | 触发条件、实测与对照 | 状态与证据 |
| --- | --- | --- |
| <a id="bug-72cb7caa0199"></a>四轮-加载-01 | 自定义加载器全部未命中，补丁目录位于 `package.path` 首位，与 StreamingAssets 有同名文件。原版 xLua 2.1.16 读取补丁，ZXLua 先读取随包文件。 | **已修复，待独立验收**。补丁与随包文件重名时读到 patch，清缓存并撤掉补丁后读到 streaming，Resources 同名仍优先。补丁语法错误也按预期报错。 五版 Mono、真实 ZXLua Editor / Lua 5.3、Win64 IL2CPP Release 5.1.5/5.4.8/5.5.0 各 41 项通过，原版 xLua 2.1.16 Editor 33 项对照通过。5.2/5.3 Player、LuaJIT 和其他平台未测。[第四轮分项实测](CODEX-REIVEW/2026-12-11-四轮审核1-模块加载.md)・[修改者自测](CODEX-REIVEW/2026-12-11-四轮模块加载修复.zip) |
| <a id="bug-355033f0e7d6"></a>四轮-加载-02 | 创建空的环境 B 后，环境 A 首次请求与资源同名的模块。A 的显式加载器未被调用，得到资源版本；B 释放后恢复。前一个解析器排在当前环境的资源回退之后。 | **已修复，待独立验收**。B 存活时，A 的显式加载器收到请求并覆盖同名 Resources 和 StreamingAssets；所有显式加载器未命中时两种资源均能回退。乱序释放、Reset 及旧宿主加载器顺序对照通过。 五版 Mono、真实 ZXLua Editor / Lua 5.3、Win64 IL2CPP Release 5.1.5/5.4.8/5.5.0 各 41 项通过，原版 xLua 2.1.16 Editor 33 项对照通过。5.2/5.3 Player、LuaJIT 和其他平台未测。[第四轮分项实测](CODEX-REIVEW/2026-12-11-四轮审核1-模块加载.md)・[修改者自测](CODEX-REIVEW/2026-12-11-四轮模块加载修复.zip) |

### 第四轮委托桥审核结果

| 编号 | 触发条件、实测与对照 | 状态与证据 |
| --- | --- | --- |
| <a id="bug-1e9c21c2e976"></a>四轮-委托-01 | P2。Mono 动态委托桥将结构体 Table、UnpackedValues 规则退回默认，每个普通参数和返回值只计一个 Lua 栈槽。五版 Mono 同一用例分别得到 (12,15)、(6,9)、(3,5)，Win64 IL2CPP 按规则得到 (24,2)、(8,11)、(3,5)。独立单委托也复现。 | **验收通过**（Mono 动态委托桥，codex最终汇合测试独立复验）。**原生两项已修复，待独立验收**。修复前：Lua 5.1–5.5 Mono 每版 10/15 通过，Lua 5.5 Win64 IL2CPP Release 15/15 通过。其他 Player 未测。[报告与逐项日志](CODEX-REIVEW/2026-12-11-四轮审核2-委托桥.md) 修复后，五版 Unity Mono Editor 每版原 15/15、相邻 5/5。逐次实测 Lua 输入→结果槽：Table 入参 1→1 得 23、展开参数加尾随整数 3→1、Table 返回 0→1 得 (3,4)、展开返回 1→2 得 (8,9)。同签名正反绑定、独立 Cast、闭合泛型、同/不同闭包、模块绑定、两种多播、ref/out/in 和出错恢复均与重跑的原 Win64 IL2CPP 5.5 Player 逐项一致。相邻 5 项在 Mono 覆盖展开 ref/out（4→7）、两个展开参数、可空表、nil 首成员和只读/只写属性。上述修改者自测仅在 Mono 运行新增 5 项。[修复差异、逐例栈槽及可复跑证据](CODEX-REIVEW/2026-12-11-四轮委托01修复.zip)。 独立验收核对了 758 个固定输入文件及两处修复源码。Lua 5.1–5.5 五版 Mono 每版原 15/15、相邻 5/5，实测调用每版 42 次，共 210 次。已有及新建 Win64 IL2CPP Lua 5.5 Release 的原 15 项业务值逐项一致；原生端未插桩核对栈槽。新建 Player 的相邻用例 3/5 通过，两项失败在另建诊断 Player 重现，待原生侧定位。① 混合 ref/out/in 输入共 4 槽，展开整数 2、3 和尾随 9 正确，in 表 X、Y 与期望 (4,5) 不符，Lua 返回前断言失败，原生返回值及 ref/out 写回未验证。② 定向属性用例在 Cast 时拒绝只读输入属性 ReadOnly，未进入 Lua，也未执行只写 out 属性赋值。已有 Player 仅含原 15 项，两项差异的引入版本未定。未测 Lua 5.1–5.4 IL2CPP、其他平台、LuaJIT、ZLuaVM、HybridCLR 和 XML 热重载。[独立逐例报告](<C:/Users/admin/.openmausbot-profiles/zxlua/task-workspaces/42b66e6e-b19d-44ad-85d2-6badcecf5cef/49b02dbb-1325-43eb-9b9a-4c85e56ae222/inbox/codex/8607cd86-ce3b-42df-8293-ae393174acc4-returned/四轮-委托-01-独立验收.md>)、[独立证据包](<C:/Users/admin/.openmausbot-profiles/zxlua/task-workspaces/42b66e6e-b19d-44ad-85d2-6badcecf5cef/49b02dbb-1325-43eb-9b9a-4c85e56ae222/inbox/codex/8607cd86-ce3b-42df-8293-ae393174acc4-returned/四轮-委托-01-独立验收证据.zip>)。 收尾自测：新建 Win64 IL2CPP 5.5 Release（High）与五版 Mono 均为原 15/15、相邻 5/5。混合委托收到展开整数 2、3，in 表 (4,5) 及尾随 9，得到返回 (70,80)、ref (11,12)、out (22,21) 和 99，in 保持 (4,5)。定向属性输入 8、out 写回 11。安装、生成和构建分别退出 0。未对本次原生 pcall 插桩，未测 Lua 5.1–5.4 IL2CPP、其他平台及 HybridCLR。 [本次补丁、逐项断言与原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改2.zip)。 |

## 2026-12-11 第三轮审查与修复

[XLua 接口报告](CODEX-REIVEW/2026-12-11-三轮审核1-XLua接口.md) · [link.xml 审核报告](CODEX-REIVEW/2026-12-11-三轮审核2-linkxml.md)

审核1 报告在五版 Mono（Lua 5.1–5.5）逐版执行 34 个断言，每版 9 个失败；这 9 个断言在原版 xLua 2.1.16 / Lua 5.3 均通过。新增 3 项。历史 A-M13 的 `void` 首项另按原编号重开。该报告只核对了 IL2CPP 源码，Player 实测待补。

| 编号 | 观察到的行为 | 修复后的验收条件 |
| --- | --- | --- |
| <a id="bug-e7ef22952748"></a>三轮-XLua-01 | `IntPtr(7)` 与整数 7 共用一个表键，后写覆盖先写 | XLua 的 Set、Get、Call 和 Lua 侧均能辨别两个键，分别读回两个值；核对既有 ZLua 指针封送契约。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5、原版 xLua 2.1.16 对照。句柄键与整数键独立，覆盖读写、枚举、删除及基础 ZLua 指针整数封送。其他平台及 5.2/5.3 Player 未测。[修复自测](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip) 独立复验在五版 Mono 和三版 Win64 Player 各通过 34 个原断言、4 组相邻用例及 7 个新增断言。Lua 对调两键后 C# 分别读回，双向删除互不影响。 [三轮独立验收](CODEX-REIVEW/2026-12-11-三轮XLua独立验收.md)・[独立证据](CODEX-REIVEW/2026-12-11-三轮XLua独立验收证据.zip) |
| <a id="bug-1b4acfe8420d"></a>三轮-XLua-02 | 带返回类型的 Call 会把短结果补齐到类型表长度 | 零返回、单个 nil、单个 7、四项且含尾部 nil 与原版逐项一致；Func 与 Action 的用例继续通过。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5、原版 xLua 2.1.16 对照。零返回、单 nil、单 7 与含尾 nil 的四项分别保留；Func/Action 对照通过。其他平台及 5.2/5.3 Player 未测。[修复自测](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip) 独立复验在五版 Mono 和三版 Win64 Player 各通过 34 个原断言、4 组相邻用例及 7 个新增断言。同函数依次返回 false 和两个 nil、单 nil、零返回，分别得到长度 3、1、空引用。 [三轮独立验收](CODEX-REIVEW/2026-12-11-三轮XLua独立验收.md)・[独立证据](CODEX-REIVEW/2026-12-11-三轮XLua独立验收证据.zip) |
| <a id="bug-b186bb7ccefd"></a>三轮-XLua-03 | 根表的空字符串键直接可读，按路径读取失败、写入抛错 | 根表与嵌套表的空键均可按路径读取并更新；单独检查 null 路径。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5、原版 xLua 2.1.16 对照。根与嵌套空键按路径读写通过；null 路径抛 ArgumentNullException。其他平台及 5.2/5.3 Player 未测。[修复自测](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip) 独立复验在五版 Mono 和三版 Win64 Player 各通过 34 个原断言、4 组相邻用例及 7 个新增断言。根空键、末段空键和相邻普通键均直接读回复核。 [三轮独立验收](CODEX-REIVEW/2026-12-11-三轮XLua独立验收.md)・[独立证据](CODEX-REIVEW/2026-12-11-三轮XLua独立验收证据.zip) |
| <a id="bug-fc9e0272ba8e"></a>三轮链接-01 | P2，**已修复，待独立验收**（codex代码修改2）。仅扩展业务 link.xml 后 Win64 增量构建成功，旧桥表缺七参委托，真实 Player 调用报 Delegate bridge not found。重新 Generate/All 后同一裁剪 DLL、同一脚本返回 28。[报告与原始日志](CODEX-REIVEW/2026-12-11-三轮审核2-linkxml.md) | 增删改保留规则时识别过期桥表，出包前提示重生成或自动刷新。当前对照无生成失败，区别于二轮 P2、增量-01；两次均为 Release，区别于首轮 06。 自测采用 Unity 2022.3.62f2、Win64 IL2CPP Release / High、Lua 5.5.0。新增、删除或修改项目规则，修改或删除 ZLua 包规则，以及无指纹的旧标记共 6 种情况均在出包前拦截；规则未变、仅改时间戳或无关 XML 均放行。重生成后七参委托桥从 0 条变 1 条，真实 Player 返回 28，退出 0。其他平台、Unity 6 和本条真实 HybridCLR 未实建。[源码](Editor/BuildProcessors/CheckGenerateAll.cs) · [自测及三阶段产物](CODEX-REIVEW/2026-12-11-三轮链接修复.zip)。 |


## 2026-12-11 第二轮复核

审核基线为 `5970715` 加审核时的工作树修改。第二轮 R1–R6、P1–P2 共 8 项均已通过独立验收。另有一个相邻用例失败：Lua 5.1.5 Win64 IL2CPP Player 使用相同的有符号宽整数键不能读回或覆盖表值。第五轮已按根因重开历史「续审-03」。见[独立验收报告](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)及[原始证据](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip)。

- R1–R6：已核对[运行时修复包](CODEX-REIVEW/2026-12-11-二轮运行时修复.zip)的五版 Mono 矩阵、Lua 5.4.8 Win64 IL2CPP Release Player 通过日志和退出码 0。包内 8 份源码哈希与当时工作树一致，其中 7 份有修改。
- P1–P2：修改者的[自测证据](CODEX-REIVEW/2026-12-11-二轮Editor修复.zip)覆盖两种代理生成入口、真实 Player 及裁剪输入故障夹具。独立汇合测试随后在真实 HybridCLR 9.0.0 工程补验了 P2 引导、输入故障及恢复过程，结果见下表两条原编号。
- 独立验收由 codex最终汇合测试负责。使用当时复制的包 `D:\tmp\zxlua-round2-final-2ruuh09q\package`，770 份文件逐字节核对，旁边的 `sha256.json` 的 SHA-256 为 `349ad98fd492323bc8d98321291141ed10223f27ed4d9ee394a3c1a6979ba785`。复验范围为五版 Mono、Lua 5.1/5.4/5.5 Win64 IL2CPP Release Player 及真实 HybridCLR 的 P2 故障恢复。逐项记录通过、失败或未测。

| 编号 | 审核发现 | 修复后的验收条件 |
| --- | --- | --- |
| <a id="bug-a791366f6f62"></a>R1 | 泛型扩展接收者的实例方法缺失 | `Box<int>` 的实例及静态调用均返回 73，错误类型参数被拒绝。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。静态与实例均得 73，错误参数被拒，派生接收者及接口对照得 75、74。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-d653b016db1d"></a>R2 | 交叉扩展重载的实例调用错误执行了业务方法 | 静态和实例语法均报歧义，两种实现的调用次数均为零。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。两种语法均报歧义，业务调用为 0；接收者独自更具体时均选 Mid。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-021bbd75cf65"></a>R3 | 公开的 `Dispose(bool)` 遮蔽显式无参释放方法 | 五版完整遍历均恰好释放一次；5.4、5.5 提前退出及抛错时也只释放一次。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。完整遍历恰释放 1 次；5.4/5.5 提前退出或抛错也释放 1 次，5.1–5.3 提前退出为 0。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-ec7e008b5f4d"></a>R4 | 返回具体枚举器时，显式接口成员无法遍历 | 原集合直接遍历得到 1、2，保留公开无参枚举入口。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。直接遍历得 1、2，另验公开 Current 及结构体枚举器释放。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-d9a37366a195"></a>R5 | 重挂别名时忽略已写入的业务值，误报成功 | 改写后报冲突并保留业务值；仍指向原目标时可再次挂载。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。原目标可重挂，字符串、false 和已删除的值均保留并报冲突。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-550a92e330a8"></a>R6 | 挂载别名可遮蔽原始 C# 静态属性 | 冲突挂载被拒，两个入口都能读取原属性，合法嵌套导出通过。 **验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5。拒绝遮蔽 Environment.NewLine，两个入口保留原值，合法嵌套导出通过。 [独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md)・[日志](CODEX-REIVEW/2026-12-11-二轮汇合测试证据.zip) |
| <a id="bug-fbeae7c18667"></a>P1 | AOT 接口参数 `UnderlyingTable` 遮蔽代理持有的 Lua 表 | **验收通过**。元数据与反射入口共编译 18 份代理，缓存、回退和 out 共 24 次断言通过。真实 Win64 IL2CPP Player 验到 int 41、self 为 owner、业务参数为 payload、out 73，业务调用 5 次。[独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md) |
| <a id="bug-acbbb742c752"></a>P2 | 裁剪输入准备失败后旧成功标记仍可放行构建 | **验收通过**。真实 HybridCLR 9.0.0 首次无标记引导成功，恢复 38 个裁剪 DLL 后普通构建仍拦截旧产物；重生成后只含 FreshAlias，Win64 Player 调用返回 73。[独立验收](CODEX-REIVEW/2026-12-11-二轮汇合测试.md) |

Lua 5.1 Mono 的 6,144 个宽整数键回读、覆盖和数量对照通过。Lua 5.1.5 Win64 IL2CPP Player 在同一用例中回读失败，覆盖后新增一项。首轮 01–12 的验收结果见下节。最终测试由 codex最终汇合测试独立执行。

[运行时分项报告](CODEX-REIVEW/2026-12-11-二轮审核1-运行时.md) · [五版运行时证据](CODEX-REIVEW/2026-12-11-二轮审核1-运行时证据.zip) · [Editor 分项报告](CODEX-REIVEW/2026-12-11-第二轮-Editor生成链路.md) · [Editor 隔离证据](CODEX-REIVEW/2026-12-11-第二轮-Editor生成链路-证据.zip)

## 2026-12-11 首轮复核已完成

本轮按 01–12 统计，共 12 项通过验收，待返修 0 项。01、02 的返修和复验均计入原编号。验收基线为 `main` 的 `5970715` 加本轮未提交修改。

### 逐项结果

| 编号 | 审查项 | 修复与验收结果 |
| --- | --- | --- |
| <a id="bug-5e3782d733dd"></a>01 | 泛型继承重载 | 首轮 IL2CPP 对 C 报歧义。返修后三版 Player 中，B、C 均选中 B 重载；无关接口和交叉参数仍按预期报告歧义。 |
| <a id="bug-c3e65c472497"></a>02 | 泛型扩展方法 | 首轮 IL2CPP 仅静态调用成功。返修后三版 Player 的静态与实例调用均返回 `Int32:7`，缺类型前缀与同名实例方法优先级对照也通过。 |
| <a id="bug-64b697a7c9bc"></a>03 | 有符号与无符号字节数组重载 | 五版 Mono 及三版 Player 分别选中与数组声明类型一致的签名，并保留 −1 和 255。 |
| <a id="bug-2922bb3b68ae"></a>04 | 工作线程释放 LuaFunction | 跨线程释放被拒绝后，原委托缓存仍可用，两种调用都返回 47。所属线程随后正常释放。 |
| <a id="bug-06ec9880a249"></a>05 | AOT 接口代理 | 三版 Player 均注册闭合、派生和普通接口代理，三个 Cast 均读回 61。开放泛型接口保持未注册。 |
| <a id="bug-2362cce598bb"></a>06 | Development / Release 构建标记 | Win64 两个切换方向均拦截旧标记，重新生成后均可构建。返修复验核对了首轮双向日志，本轮三次 Release 构建均成功。 |
| <a id="bug-ffcb6272ef7b"></a>07 | 显式枚举器与同名重载 | 显式接口方法与公开有参方法并存时选到无参枚举入口，依次读出 3、4，创建与释放各一次。 |
| <a id="bug-f6c1ebf5d9b9"></a>08 | C# 和 Lua 设置闭包环境 | 两种入口交替设置后都能读回；普通局部变量与兄弟闭包的环境保持原值。 |
| <a id="bug-8aa474bdc957"></a>09 | 预读命名空间后挂载别名 | 预读路径后仍可挂载目标类型，已有业务值与伪造占位表均受保护。 |
| <a id="bug-9384fb80a747"></a>10 | 分次挂载内外类型 | 先挂内层再挂外层成功，两次挂载间读取路径也通过，真实名称冲突仍被识别。 |
| <a id="bug-6b6d7d8b69f5"></a>11 | 装箱宽整数转 decimal | Lua 5.1 Player 的单签名与重载均精确保留 `9007199254740993`。Minimal 裁剪保留了两个整数构造器，构造器缺失时的后备分支由原生隔离测试覆盖。 |
| <a id="bug-76b439508d71"></a>12 | 提前退出枚举时释放 | Lua 5.4、5.5 中，首项 break 与循环体抛错均恰好释放一次。5.1–5.3 的提前退出记录为零次，符合对应版本行为。 |

联合复审第 13 项单独做了回归。五版 Mono 与三版 Player 均读完两个元素，两种真实 C# 枚举器各释放一次。该历史问题继续关闭，不计入本轮 12 项。

### 进度与测试范围

| 北京时间 | 进度 |
| --- | --- |
| 12:27 | 两份隔离回归包均以退出码 0 完成。 |
| 12:43 | 五版 Mono 通过。三个版本的真实 Windows IL2CPP Player 均暴露 01、02，退出码 1。03–12 及原第 13 项通过。 |
| 12:53–12:54 | 01、02 完成原生返修。修改者在 Lua 5.1 Player 自测 30 组通过，随后交由最终测试独立重建。 |
| 13:00 | 独立复验完成。Lua 5.1.5、5.4.8、5.5.0 的 Windows IL2CPP Release Player 分别通过 30、29、29 组检查，合计 88 组，三版退出码均为 0。 |

返修复验使用 Unity 2022.3.62f2。五版 Mono 的结果取自首轮测试。历史增量-07 的宽整数缓存性能本轮未重测。

### 报告与测试材料

- [首轮复核报告](CODEX-REIVEW/2026-12-11-首轮复核.md)
- [首轮汇合测试及退回依据](CODEX-REIVEW/2026-12-11-首轮汇合测试.md)
- [返修独立复验及逐版原始日志](CODEX-REIVEW/2026-12-11-首轮返修复验.md)
- [返修复验证据包](CODEX-REIVEW/首轮返修复验证据.zip)
- [01–06 回归包](CODEX-REIVEW/Fix01-06-regression-final.zip)、[07–12 回归包](CODEX-REIVEW/ZXLua-07-12-regression.zip)、[01、02 返修补充用例](CODEX-REIVEW/ZXLua-01-02-native-return-checks.zip)

---

以下保留各轮的原始编号、修复结果和验证范围。跨轮复核同一问题时，以根因归并，历次验收记录只用于追踪进展。

## 2026-12-11 模块加载、方法分派与资源释放复审

对照整份报告按根因去重，本轮新增 **1 项 P1、6 项 P2**。以 `5970715` 和审核时的工作区为基线，在独立的 Windows x64 Unity 2022.3.60f1 Editor 工程中分别运行 Mono + Lua 5.4、5.5，两版均复现以下七项。
- **修复状态**：**7 / 7 ✅ 全部已修复并双端实测通过**（Mono Lua 5.5 / 5.3 / 5.1 全部对抗测试通过 + 真实 **Unity 2022.3.62f2 IL2CPP Release Player** `XLuaOfficialUT_IL2CPP.exe` 全项实测通过，`ExitCode = 0`）。

### P1

| 编号 | 触发条件与实测结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-cdb7737a2fd0"></a>运行时续审-01 | **`GetFunction<T>` 可静默返回另一个模块的函数。** 模块 `a` 的导出 `b::c` 返回 17，模块 `a::b` 的导出 `c` 返回 29。Lua 直接调用得到 17、29，C# 按此顺序绑定却得到 17、17。用一组新模块名反向绑定，两次都得到 29。 | **✅ 已修复并双端实测通过。** Mono 改用 `readonly struct ModuleFunctionKey(ModuleName, MethodName)`，IL2CPP 改用 `ModuleFunctionKey{moduleName, methodName}` + 复合哈希，彻底消除 `"::"` 拼接碰撞。Mono（Lua 5.5/5.3/5.1）与真实 IL2CPP Player 均返回 `17`/`29`。[Mono 缓存](Runtime/Mono/Lvm/LuaEnv.cs) · [IL2CPP 缓存](ZLua~/zlua-runtime/lvm/LuaGlobalRefs.cpp) |

### P2

| 编号 | 触发条件与实测结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-319c9379eedf"></a>运行时续审-02 | **已传入正确的泛型类型前缀，重载分派仍报缺少前缀。** 同时声明 `Test<T>(Base)`、`Test<T>(Derived)`，在 Lua 传入 `typeof(CS.System.Object)` 和派生类实例时，报错称缺少 `System.Type` 前缀。用同一前缀调用只保留派生类签名的方法成功。普通重载和显式 C# 泛型调用也都选中派生类版本。 | **✅ 已修复并双端实测通过。** 双端改为按类型前缀数量对开放泛型候选分桶，对消费相同类型前缀的闭合候选运行完整重载评分（`LuaArgMatcher.SelectMethod` / `MethodOverloadResolver::ResolveCandidates`），真实歧义时报告冲突候选签名。Mono 与真实 IL2CPP Player 均命中 `Test<Object>(Derived)`。[Mono 候选评分](Runtime/Mono/Emit/MethodEmitter.cs) · [IL2CPP 候选评分](ZLua~/zlua-runtime/mt/MetaBinding.cpp) · [IL2CPP 解析器](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp) |
| <a id="bug-0f60cb80645d"></a>运行时续审-03 | **Mono 按实例调用扩展方法时，无法区分基类和派生类接收者。** 只注册 `Tag(this Base)` 和 `Tag(this Derived)`，两个类型均无同名实例方法。同一派生类实例在 C# 调用命中派生类版本，在 Lua 执行 `ex:Tag()` 却报 `ambiguous method found`。 | **✅ 已修复并双端实测通过。** Mono 在 `LuaArgMatcher` 实例扩展重载评分中比较 slot 1 接收者匹配分及最具体接收者继承关系；IL2CPP 在 `MetaBinding.cpp` 修正 `HasSameMethodSignature` 不再令同参数扩展方法互相隐藏，并在 `MethodOverloadResolver.cpp` 补齐接收者转换级别与多级继承特异性判定（`Base`/`Derived`/`GrandChild` 均命中最近派生扩展，无关接口与同接收者重复扩展仍报歧义）。Mono（5.5/5.3/5.1）与真实 IL2CPP Player 均通过。[Mono 候选与评分](Runtime/Mono/Emit/LuaArgMatcher.cs) · [IL2CPP 扩展收集](ZLua~/zlua-runtime/mt/MetaBinding.cpp) · [IL2CPP 接收者评分](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp) |
| <a id="bug-7f5aaf76f938"></a>运行时续审-04 | **未配置 C# 加载器时，`GetFunction<T>` 拒绝绑定 Lua 已加载的模块。** `LuaAppDomain.Initialize(null)` 后把模块放入 `package.preload`，Lua 已通过 `require` 调用导出并得到 61。同域的 C# 绑定仍报 `Lua module loader is not configured`。仅创建一个未提供该模块源码的 `XLua.LuaEnv` 后，相同绑定即返回 61。 | **✅ 已修复并双端实测通过。** 移除双端 `require` 前的 `moduleLoader == null` 提前拦截，直接交由 Lua `require` 解析 `package.loaded` / `package.preload` 与已注册 searcher，仅在 `require` 真正失败时抛出实际错误。[Mono 加载入口](Runtime/Mono/Lvm/LuaEnv.cs) · [IL2CPP 加载入口](ZLua~/zlua-runtime/lvm/LuaGlobalRefs.cpp) |
| <a id="bug-7d4028d82925"></a>运行时续审-05 | **隐藏 Lua 全局 `collectgarbage` 会让 C# 的 GC 控制和内存读数一起失效。** 保存原函数并清空全局后，`LuaEnv.Memory` 从非零降为 0，`StopGc()` 正常返回，原函数的 `isrunning` 仍为真。恢复全局后再次调用 `StopGc()`，`isrunning` 变为假。 | **✅ 已修复并双端实测通过。** 双端在 `luaL_openlibs` 后立即将原始内置 `collectgarbage` 函数固定至注册表引用，GC 控制与内存读数统一通过该受保护引用调用，隐藏/覆盖全局 `collectgarbage` 不再影响宿主控制；Mono 与真实 IL2CPP Player 均实测通过。[Mono GC 引用](Runtime/Mono/Lvm/LuaEnv.cs) · [Mono GC 调用](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [IL2CPP GC 引用](ZLua~/zlua-runtime/lvm/LuaEnv.cpp) · [IL2CPP GC 调用](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) |
| <a id="bug-a24cf3d112ea"></a>运行时续审-06 | **工作线程上的 `Dispose()` 被拒绝后，主线程重试也无法释放资源。** 在工作线程释放唯一的 `LuaEnv` 得到主线程限制异常，回到主线程后环境已标记为释放，再次释放后底层域仍然存活。另用 Lua 弱值表跟踪两个 `LuaTable`，两轮完整 GC 后，经历失败再重试的表仍在，只从主线程释放的对照表已回收。 | **✅ 已修复并双端实测通过。** 在 `XLuaEnv.Dispose(true)` 与 `XLuaBase.Dispose(true)` 修改 `_disposed` / `_disposedFlag` / `s_liveEnvs` 之前前置 `LuaMainThread.EnsureMainThread()` 校验；工作线程抛错后对象所有权保持完好，主线程重试可彻底释放。Mono 与真实 IL2CPP Player 均实测通过。[环境释放](Runtime/Common/XLuaCompat/XLuaEnv.cs) · [引用释放](Runtime/Common/XLuaCompat/XLuaBase.cs) |
| <a id="bug-f2dfc7d4274e"></a>运行时续审-07 | **Mono 的 `AddBuildin` 重复注册同名模块会保留所有旧委托。** 给同一模块连续注册 8 个不同加载器，`require` 只调用最后一个。执行 Lua 和托管 GC 后，弱引用显示 8 个目标仍全部存活。关闭唯一环境并再次 GC 后，存活数降为 0。长寿命域中，每次替换都可能多保留一个加载器及其引用的对象。 | **✅ 已修复并实测通过。** 移除永久持有全部旧委托的静态列表，改为为每个注册闭包绑定带 `__gc` 元方法的 `GCHandle` userdata 上值，在旧闭包被替换并经 Lua+托管 GC 回收时自动释放旧委托目标，同时确保脚本显式持有的旧闭包依然有效。Mono（Lua 5.5/5.3/5.1）弱引用复测存活数随 GC 释放。[Mono 闭包绑定](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) |

---

## 2026-12-11 增量复审 · 生成失败恢复、迁移适配器与运行时

基线为 `5970715` 及本轮验证时的工作区。对照本文件的联合复审、续审、XML/AOT 专项及历史条目，新增 **11 个独立根因，其中 P1 两项、P2 九项**。两个子审分别复现的 `sbyte[]` 问题合并为增量-05。此前问题的修复状态与补充用例已更新在各自原编号下。
- **修复状态**：**11 / 11 ✅ 全部已修复并实测通过**（覆盖 Editor 真实生成/构建、Mono Lua 5.5/5.3/5.1 实测、IL2CPP 94/94 翻译单元编译及真实 Unity 2022.3.62f2 IL2CPP Release Player 运行）。

### P1

| 编号 | 触发条件与结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-3eafb593b34c"></a>增量-01 | **Generate/All 中途失败后，混合了两次生成结果的目录仍能通过构建检查。** 首次成功生成，再同时修改游戏侧的 MarshalAs 与 Alias XML。暂时独占打开 `AliasBindings.cpp` 使第二次生成抛出 `IOException`。此时 MarshalAs 产物已更新，Alias 仍是旧内容，旧成功标记也保留。释放文件后直接调用本地安装检查及生成检查，两者都通过。再次成功生成后，新别名才出现在产物中。 | **✅ 已修复并实测通过。** `PrebuildCommand.GenerateAll()` 在生成开始前先删除旧成功标记，将全部 C++ 绑定先生成至独立暂存目录 `generated_staging_<guid>`，仅在全部生成器成功且全部目标文件替换完成后才写入新成功标记；模拟文件锁中断时构建检查可靠拦截。[暂存提交与标记](Editor/Commands/PrebuildCommand.cs) · [标记校验](Editor/BuildProcessors/CheckGenerateAll.cs) |
| <a id="bug-f45ab31e9bcf"></a>增量-02 | **迁移适配器挂载一个类型，会破坏已有命名空间或类型的成员查找。** 导出 `GameObject` 后，未缓存的 `CS.UnityEngine.Transform` 变成 nil，`xlua.import_type` 仍能取到同一个真实类型。另一个用例先读到 `System.Environment.NewLine`，再仅导出嵌套枚举 `SpecialFolder`，此后连原始 `CSharp.mscorlib` 入口也读不到 `NewLine`。Mono / Lua 5.1、5.5 均复现。 | **✅ 已修复并实测通过。** 重构 `ZLua~/adaptors/adaptor.lua`：对已有命名空间节点保留并链式转发原元表 `__index`/`__call`/`__newindex`（避免覆盖 `cs_ns_mt` 动态查找），对已解析的 ZLua 类型表保持原元表不被覆写（`System.Environment.NewLine` 等静态成员不受影响），且弱键登记表防止内存滞留。Mono（Lua 5.5/5.3/5.1）实测通过。[迁移适配器](ZLua~/adaptors/adaptor.lua) |

### P2

| 编号 | 触发条件与结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-627274294d49"></a>增量-03 | **关闭 ZLua 后，构建预处理会清空项目原有的自定义 IL2CPP 路径。** 在未装 HybridCLR 的 Unity Editor 中设置 `UNITY_IL2CPP_PATH`，先用 Unity 自身的 `GetIl2CppFolder` 确认它选中了该目录。执行已禁用 ZLua 的生产预处理器后，变量被清空，同一个 Unity API 改为选择 Editor 自带工具链。 | **✅ 已修复并实测通过。** `SetupIl2CppEnv` 改用 `SessionState` 记录是否由 ZLua 写入过覆盖路径及其前值，禁用 ZLua 时仅撤销 ZLua 自己施加的覆盖并恢复前值，不再清空项目原有的 `UNITY_IL2CPP_PATH`。独立测试与真实 Unity 2022.3.62f2 Editor 均通过。[构建预处理](Editor/BuildProcessors/SetupIl2CppEnv.cs) |
| <a id="bug-8609c3dbf9a3"></a>增量-04 | **缺少内置 Lua 脚本时，生成器会把空脚本当成有效产物。** 在隔离包移走 `xluacompat.lua` 后，真实 Generate/All 成功，生成检查通过，`BuiltinScripts.inc` 中该脚本的内容只有终止符。原生初始化会执行这段空内容，兼容层未加载。Mono 读取同类缺失文件会报告文件名。 | **✅ 已修复并实测通过。** `BuiltinScriptsCodegen.ReadRequiredScript` 严格校验 3 份必需脚本存在且非空，缺失或为空立即抛出含精确路径的 `FileNotFoundException` / `InvalidDataException`。[内置脚本生成](Editor/CppCodeGen/BuiltinScriptsCodegen.cs) |
| <a id="bug-32dc763771ae"></a>增量-05 | **Mono 的通用传参把 `sbyte[]` 转成 Lua 二进制字符串。** `sbyte[]{-1,2}` 经 `LuaTable.Set` 后无法用 `Get<sbyte[]>` 读回。经 `LuaFunction.Call(object[])` 传入，Lua 看到字符串，首字节为 255。经声明返回 `sbyte[]` 的 C# 方法传入则得到 userdata，首项为 -1。Lua 5.1、5.5 均复现。 | **✅ 已修复并双端实测通过。** Mono `XLuaCompatRuntimeMono.PushAny` 与 `LuaEnv.cs` 均改为精确判断 `value.GetType() == typeof(byte[])`（替代会匹配 `sbyte[]` 的 `value is byte[]`）。Mono（5.5/5.3/5.1）与真实 IL2CPP Player `sbyte[]` 往返均保持 userdata 与 `-1/2` 原值。[Mono 通用入栈](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [LuaEnv 入栈](Runtime/Mono/Lvm/LuaEnv.cs) |
| <a id="bug-6fd98f799161"></a>增量-06 | **脚本重新赋值 `_G` 后，新建 `LuaEnv` 的 `Global` 会指向另一张表。** 实际全局有 `actual_value=7`，执行 `_G={actual_value=93}` 后创建第二个实例。该实例的 `DoString("return actual_value")` 仍读到 7，自己的 `Global.Get<int>` 却读到 93。Mono / Lua 5.1、5.5 实测一致，IL2CPP 也按普通全局变量名取表。 | **✅ 已修复并双端实测通过。** `GetGlobalTableRef` 改按 Lua 版本直取真实全局表句柄（5.1/LuaJIT 用 `LuaGlobalsIndex` / `LUA_GLOBALSINDEX`，5.2–5.5 用 `LuaRidxGlobals = 2` / `lua_pushglobaltable(L)`），不再通过可写全局变量名 `_G` 读取。Mono 与真实 IL2CPP Player 均实测通过。[常量定义](Runtime/Mono/Lvm/LuaConsts.cs) · [Mono](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [IL2CPP](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) |
| <a id="bug-94d03d8cfcf8"></a>增量-07 | **Lua 5.1 中，存活的宽整数键超过 4,096 个后，每新增一个键都扫描整个装箱缓存。** 三个独立 Editor 进程中，每批向同一张表新增 512 个不同宽整数键。已有 3,328 个时耗时 1.05–2.90 ms，已有 4,352 个时耗时 153.28–157.91 ms。后一批普通 int 键约 0.1 ms。表持有所有键，清扫无法释放条目，连续新增的总成本随键数呈平方增长。 | **✅ 已修复并实测通过。** 为有符号与无符号装箱缓存均引入自适应倍增清扫阈值（`s_nextInt64PruneThreshold` / `s_nextUInt64PruneThreshold`），单次清扫后按存活条目数倍增下次阈值，将连续插入均摊至 O(1) 同时完整保留同值身份语义。Lua 5.1 实测连续插入 5,000 个存活宽整数键耗时降至 **2–7 ms**。[自适应清扫](Runtime/Mono/Marshaling/PrimitiveMarshal.cs) |
| <a id="bug-2f5d7e5eadab"></a>增量-08 | **`pairs` 不能遍历显式实现 `IEnumerable.GetEnumerator()` 的 C# 集合。** Unity / Lua 5.5 中，公开实现可把两个元素 3、4 求和为 7。显式实现报找不到 `GetEnumerator`。将同一对象转成 `IEnumerable` 后，遍历结果也是 7。这里在创建枚举器时即失败，联合复审第 13 项跟踪的是遍历后的释放。 | **✅ 已修复并双端实测通过。** `ZLua~/lualib/xluacompat.lua` 在对象缺失公开 `GetEnumerator` 时回退经 `xlua.cast(obj, typeof(CS.System.Collections.IEnumerable)):GetEnumerator()` 取得枚举器，并保留完整 `IDisposable` 释放语义，已同步重生成 `BuiltinScripts.inc`。Mono 与真实 IL2CPP Player 均求和得 `7` 且 `DisposeCount == 1`。[兼容脚本](ZLua~/lualib/xluacompat.lua) · [原生嵌入](ZLua~/zlua-runtime/generated/BuiltinScripts.inc) |
| <a id="bug-c27c55104ce3"></a>增量-09 | **IL2CPP 对 Lua 对象计算哈希时，在 32 位目标上会将 32 位指针右移 32 位。** Unity Android NDK Clang 的优化结果中，ARMv7 的该返回值是未定义值，ARM64 正常。在 32 位隔离程序中，四个不同身份值均得到相同哈希。依赖哈希分布的 `Dictionary`、`HashSet` 可能退化。 | **✅ 已修复并通过编译检查。** 先将 `uintptr_t` 显式拓宽为 `uint64_t` 再执行 `p ^ (p >> 32)`，彻底消除 32 位目标（ARMv7/x86）右移位数等于字长的 UB。[原生哈希计算](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) |
| <a id="bug-24f0b1b223a3"></a>增量-10 | **点分隔的导出路径已有业务值时，适配器会报告成功，却没有挂上目标类型。** 先设置 `Legacy.Service='previous value'`，再将真实的 `System.String` 导出到该路径。初始化正常返回，读取仍为旧字符串。此处已有叶子值且没有已登记的所有者，代码只登记新归属便返回。 | **✅ 已修复并实测通过。** `ZLua~/adaptors/adaptor.lua` 统一复用冲突判定，点分导出路径叶子已有非目标类型值时直接抛出冲突错误，仅在已有值与目标类型一致时接受幂等重注册。Mono（Lua 5.5/5.3/5.1）实测通过。[冲突判定](ZLua~/adaptors/adaptor.lua) |
| <a id="bug-42f2edf39e91"></a>增量-11 | **Lua 5.2–5.5 的 `setfenv` 兼容实现会丢掉没有 `_ENV` 上值的函数环境。** 向 `function() return 42 end` 设置环境后，setter 成功返回该函数，`getfenv` 却返回全局表。包内 Lua 5.2–5.4 及 Unity / Lua 5.5 均复现。相同代码在 Lua 5.1 能取回设置值，有全局变量读取的闭包在各版也正常。 | **✅ 已修复并双端实测通过。** 在 `ZLua~/lualib/xluacompat.lua` 为无 `_ENV` 上值的函数维护弱键回退表 `fenv_fallback[fn]`，`setfenv` 写入后 `getfenv` 可准确读回，已同步重生成 `BuiltinScripts.inc`。Mono（Lua 5.5/5.3/5.1）与真实 IL2CPP Player 均实测通过。[环境兼容](ZLua~/lualib/xluacompat.lua) · [原生嵌入](ZLua~/zlua-runtime/generated/BuiltinScripts.inc) |

---

## 2026-12-11 XML 绑定与 AOT 接口代理专项复审

基线为 `5970715` 及审核时的工作区修改。新增 **3 项 P1、4 项 P2**，另有 2 个复测结果归入历史编号（`B-H10` 与 `R5-A-H9`）。
- **修复状态**：**7 / 7 + 2 / 2 历史关联项 ✅ 全部已修复并实测通过**（覆盖跨程序集 XML 绑定测试、Unity 2022.3.62f2 Editor + `PlayerBuildInterface.CompilePlayerScripts` 目标元数据编译、Unity Roslyn、MSVC 94/94 翻译单元及真实 **Unity 2022.3.62f2 IL2CPP Release Player** 运行）。

### P1

| 编号 | 触发条件与实测结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-ba515e985025"></a>专项-01 | **跨程序集继承的字段和属性会把 `MarshalAs` 规则应用到无关成员。** 在派生类的 XML 下给继承的 `byte[]` 字段和属性配置 `Bytes`，校验通过。随后查询实际封送方式，两者均为 `Default`，派生类自己声明且没有配置的字段和属性却都变成 `Bytes`。两份 DLL 各自的首个字段和属性恰好复用 token `04000001` 和 `17000001`。 | **✅ 已修复并实测通过。** Mono `LuaMarshalAsXmlRegistry` 改为 `BindingFlags.DeclaredOnly` 并对继承成员给出明确配置错误；IL2CPP `MarshalAsXmlTable.cpp` 与 `AliasXmlTable.cpp` 改为仅按声明类型本身成员绑定（属性遍历兼容 Tuanjie `Class::GetProperties`）并以成员真实声明 image 与 token 建键。[Mono 绑定](Runtime/Mono/Xml/LuaMarshalAsXmlRegistry.cs) · [原生 MarshalAs](ZLua~/zlua-runtime/marshal/MarshalAsXmlTable.cpp) · [原生 Alias](ZLua~/zlua-runtime/mt/AliasXmlTable.cpp) |
| <a id="bug-c71de35631fe"></a>专项-02 | **接口在 Editor 和 Player 的成员不同，会生成无法编译的 Player 代理。** 同一个公开接口在 `#if UNITY_EDITOR` 下声明 `EditorOnly()`，在 `#else` 下声明 `PlayerOnly()`。生成的代理只实现前者。Unity 的 Windows Player 脚本编译同时报 CS0539、CS0535。临时让代理按相同条件切换实现，编译返回 4 个程序集。 | **✅ 已修复并实测通过。** `XLuaInterfaceProxyCodegen` 在 Unity Editor 下调用 `PlayerBuildInterface.CompilePlayerScripts` 编译真实目标 Player 程序集，经 `dnlib` 直接读取 Player 目标元数据（保留 `in`/`init` `CModReqdSig`），并将 `RegisterAll()` 主体及所有 `internal sealed class Proxy_*` 统一包裹在 `#if !UNITY_EDITOR` 中，确保条件编译接口在 Editor 与 Player 构建均零报错。已在真实 Unity 2022.3.62f2 Editor + IL2CPP Release Player 实测调用 `PlayerOnly()` 通过。[AOT 接口代理生成](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) |
| <a id="bug-89e2cdce9346"></a>专项-03 | **Player 程序集内一处条件编辑器调用，能让整个程序集的接口代理消失。** 测试用游戏 asmdef 在 Player 程序集清单中，接口本身只有一个 `int` 属性。同程序集的另一个类在 `#if UNITY_EDITOR` 内调用 `AssetDatabase.Refresh()` 后，生成结果遗漏该接口。移除这处 Editor API 引用，接口立即被收录。 | **✅ 已修复并实测通过。** 废除按 Editor 版本 `GetReferencedAssemblies()` 推测平台的脆弱逻辑，直接采信 `CompilationPipeline.GetAssemblies(AssembliesType.PlayerWithoutTestAssemblies)` 与 `CompilePlayerScripts` 产物清单；含 `#if UNITY_EDITOR` 调用 `AssetDatabase.Refresh()` 的 Player asmdef 接口已在真实 Unity 2022.3.62f2 Editor 与 IL2CPP Player 实测生成并运行通过。[AOT 程序集判定](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) |

### P2

| 编号 | 触发条件与实测结果 | 修复状态、说明与位置 |
| --- | --- | --- |
| <a id="bug-62c6449e56c9"></a>专项-04 | **放在 Editor 目录的 `[CSharpCallLua]` 静态清单失效。** 用 Editor 清单和运行时清单分别指定一个位于游戏程序集的公开接口，只有后者生成代理。将前者也列入运行时清单后，同一个接口成功生成。 | **✅ 已修复并实测通过。** 静态 `[CSharpCallLua]` 配置清单改为扫描全 `AppDomain` 非框架程序集（含 `Assembly-CSharp-Editor` 等 Editor 程序集），再将清单给出的接口类型回映射到目标 Player 元数据中校验可见性并生成代理。已在真实 Unity 2022.3.62f2 Editor 与 IL2CPP Player 实测通过。[静态清单扫描](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) |
| <a id="bug-7771738ce9f0"></a>专项-05 | **直接标在预编译 DLL 接口上的 `[CSharpCallLua]` 被漏扫。** `PluginContracts.dll` 已列入 `Assembly-CSharp.compiledAssemblyReferences`，其带特性的公开接口仍未生成代理。对照中，把同一 DLL 接口显式加入游戏清单后即可生成。 | **✅ 已修复并实测通过。** 将 Player 脚本程序集可达的非框架 `compiledAssemblyReferences` 预编译插件 DLL 同时纳入可访问集合与 `[CSharpCallLua]` 特性扫描集合。已使用独立编译的 `Spec05Plugin.dll` 在真实 Unity 2022.3.62f2 Editor 与 IL2CPP Player 实测生成并调用通过。[预编译插件扫描](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) |
| <a id="bug-a82016b3c33d"></a>专项-06 | **只调整泛型重载声明顺序，就能改变 XML 别名指向的方法。** 同类声明 `Fetch()` 和 `Fetch<T>()`，XML 用 `Fetch`、`()` 配置别名。两次配置校验均通过，交换声明顺序后，`TryGetAlias` 的命中从普通方法变为泛型方法。 | **✅ 已修复并实测通过。** `LuaMarshalAsXmlLoader`、`LuaAliasXmlLoader`、双端 Registry 与 IL2CPP `MetadataUtil.cpp` 统一支持 `name="Fetch`0"` / `name="Fetch`1"`、`genericArity="N"` 及 `signature="<N>(...)"` / `` `N(...) `` 精确区分泛型元数，并在旧格式匹配到多个不同元数重载时立即报错拒绝歧义。[MarshalAs Loader](Runtime/Mono/Xml/LuaMarshalAsXmlLoader.cs) · [Alias Loader](Runtime/Mono/Xml/LuaAliasXmlLoader.cs) · [MarshalAs Registry](Runtime/Mono/Xml/LuaMarshalAsXmlRegistry.cs) · [Alias Registry](Runtime/Mono/Xml/LuaAliasXmlRegistry.cs) · [IL2CPP 签名匹配](ZLua~/zlua-runtime/utils/MetadataUtil.cpp) |
| <a id="bug-9feacb186201"></a>专项-07 | **未定义的 XML 封送类型通过校验，直到原生编译才报错。** `<MarshalAs type="999"/>` 通过加载和程序集校验，生成器输出 `LuaMarshalType::999`。MSVC 在该行报 C2589。仅将生成的枚举成员改成 `Bytes`，同一翻译单元通过语法编译。 | **✅ 已修复并实测通过。** `LuaMarshalAsXmlLoader` 改为严格校验枚举成员名称（拒绝数字字面量及未定义枚举名并附文件与原始值报错），`MarshalAsCodegen` 同步补充 `Enum.IsDefined` 防御性检查。[XML 校验](Runtime/Mono/Xml/LuaMarshalAsXmlLoader.cs) · [C++ 生成校验](Editor/CppCodeGen/MarshalAsCodegen.cs) |


---

## 2026-12-11 继续复审 · `5970715` 与修复中的工作区

本轮由三名子审和主审交叉核对 VM、Mono、IL2CPP 与 Editor，按独立根因新增 **11 项，其中 P1 六项、P2 五项**。前次联合复审的 17 项已在原行更新。类型别名重绑的补充案例归入历史 A-M5（亦已修复）。
- **最新状态**：第五轮重开的「续审-03」已通过 Lua 5.1.5 Win64 IL2CPP Release Player 独立验收。其余 10 项沿用此前验收记录，含 `续审-05` 的 128 位 `Decimal` 字段直写兜底。

### P1 · 构建中断、使用过期代码或数据错误

| 编号 | 触发条件与实际影响 | 修复方向与位置 |
| --- | --- | --- |
| <a id="bug-765fc63b4f4a"></a>续审-01 | **已修复，安装指纹可检测保留时间戳的内容更新。** 在隔离工程中修改原生文件并恢复原时间戳，指纹随内容改变。随后只更新 README，指纹保持相同。 | 安装输入的相对路径、长度和内容现计入 SHA-256。[指纹实现](Editor/LocalInstaller.cs#L1237) |
| <a id="bug-1904f5392751"></a>续审-02 | **已修复，同版本重装保留新的干净 HybridCLR 源码。** 同一版本标记下，依次提供内容不同的两份 `vm/Runtime.cpp`，第二次调用生产方法后文件仍为第二份。 | 干净树刷新基线，已叠加补丁的树才考虑恢复。[基线判定](Editor/Utils/HybridCLRBaseline.cs#L128) |
| <a id="bug-9d2526078497"></a>续审-03 | **已修复，独立验收通过。** 修复涉及 PrimitiveMarshal.cpp、PrimitiveMarshal.h。 在 Mono / Lua 5.1、5.5 写入 `9007199254740993L` 后，`ContainsKey` 返回 true，能读回原值。同值再次写入后，Lua `pairs` 只数到 1 项。 | 装箱缓存按数值复用。缓存清扫的复杂度已在增量-07 优化为自适应均摊 O(1)。[装箱复用](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L63) **第五轮修复前复现（Lua 5.1.5 Win64 IL2CPP）。** 强类型标量往返精确；相同 ±(2⁵³+1) 两次入栈的 userdata 身份不同，查找为 nil，覆盖后 2 项，按同值删除后仍有 2 项。6 个有符号、2 个无符号宽值组失败，4 个边界/窄值组通过。再次运行归档 Player，6,144 个宽键全部回读为 nil，重复写后有 6,145 项。五版 Mono 及新建的 5.4.8 Win64 IL2CPP Player 各通过 12/12。5.2、5.3、5.5 和 LuaJIT 原生 Player 未在本轮测试。[第五轮用例、命令与证据](CODEX-REIVEW/2026-12-11-五轮审核1-宽整数表键.md) **修改3 自测（2026-12-11）。** 原生端按完整 8 字节和有无符号类型在各 Lua 注册表的弱值表中复用装箱 userdata。Lua 5.1.5、5.4.8 Win64 IL2CPP Release Player 和五版 Mono 各通过 12/12 组边界；6,144 个键全部逐键读回，逆序覆盖后仍为 6,144 项且新值全部正确，逐键删除后均为 0 项，7 个进程均退出 0。5.1.5 Player 另验证已无引用的 userdata 可回收，同值再次入栈仍能复用。其余原生版本、其他平台及 HybridCLR 本轮未测。[修复源码](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp) · [自测证据与复跑夹具](CODEX-REIVEW/2026-12-11-续审03-宽整数表键修复.zip) **最终汇合测试独立验收（2026-12-11）。** 使用固定源码包独立构建 Lua 5.1.5 Win64 IL2CPP Release Player。从 9007199254740993 起连续 6,144 个键全部读回正确，逆序覆盖后仍为 6,144 项且新值逐键一致；逐键删除后均查不到，最终 0 项。12/12 组有符号与无符号边界通过。安装、代码生成、构建和 Player 运行均退出 0。修改3 已核对逐键 CSV、原始日志与修复源码指纹。[独立验收证据 ZIP](<C:/Users/admin/.openmausbot-profiles/zxlua/workspaces/f6a9ac72-2812-41e6-8e61-0c9fcd88d387/续审-03-Win64-独立验收证据.zip>) |
| <a id="bug-aa40f9a385f8"></a>续审-04 | **已修复，域重置失败后帧末协程能处理下一次请求。** 在 Mono / Lua 5.1、5.5 中，以错误配置触发重置异常，再修正配置重新请求。同一个生产枚举器仍可继续，待重置状态被清除。 | 逐帧捕获并记录异常。[帧末循环](Runtime/Common/LuaFramePump.cs#L100) |
| <a id="bug-1ab07e7dc11a"></a>续审-05 | **✅ 已完全修复，IL2CPP 即使裁剪 `decimal(long)`/`decimal(ulong)` 构造器元数据亦精确无损。** 当托管 `Decimal(int64)`/`Decimal(uint64)` 构造器不存在时，不再回退至会丢失精度的 `double` 路径，而是直接按 `System.Decimal` 托管字段布局（`flags`/`hi`/`lo`/`mid`）精确写入 128 位整数表示。已在真实 Unity 2022.3.62f2 IL2CPP Release Player 验证 `9007199254740993` 无损传输。 | 保留整数构造器快路径，并在构造器缺失时启用字段级 128 位无损直写兜底。[Decimal 无损构造](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp) |
| <a id="bug-7029cb1e5bcd"></a>续审-06 | **已修复，两个不同的 Xcode 脚本阶段会被保留。** 在 Unity 2022 的生产后处理函数上复测，相同 ID 的两个阶段留下 1 个，不同 ID 留下 2 个，均未抛错。 | 测试覆盖 Windows Editor 中启用的平台分支。[去重判断](Editor/BuildProcessors/AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs#L95) |

### P2 · 后端兼容性与 VM 行为

| 编号 | 触发条件与实际影响 | 修复方向与位置 |
| --- | --- | --- |
| <a id="bug-543a5ebfe9d4"></a>续审-07 | **已修复，IL2CPP 枚举转换支持原用例。** 重新编译当前原生 `EnumCastFrom`，向 `FileAccess` 传 `"Read"`、`"Read, Write"`、`"3"` 分别得到 1、3、3。 | 测试使用实际解析函数和枚举元数据夹具。[枚举解析](ZLua~/zlua-runtime/mt/TypeRegistryValueType.cpp#L422) |
| <a id="bug-e140297aa2ca"></a>续审-08 | **已修复，IL2CPP 字符串解码保留无效字节两侧的有效文本。** 当前原生解码函数对 `left`、字节 `0xFF`、`right` 的组合返回 `left�right`，合法 ASCII 与 `é` 对照通过。 | 测试使用实际解码函数。[UTF-8 解码](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L335) **第十一轮合法文本补证。** Win64 IL2CPP / Lua 5.4.8、五版 Mono 和原版 xLua 共 84 项输出一致，包含中文、emoji 与内嵌零字符的表值、函数返回、非 ASCII 路径和独立表键。本轮未重测无效字节。[实际输入、输出及夹具](CODEX-REIVEW/2026-12-11-十一轮审核1-文本往返.md) |
| <a id="bug-206375d3f579"></a>续审-09 | **已修复，Lua 成员读取优先保留派生类声明。** 在 Unity / Mono / Lua 5.5 中，基类 `Points()` 返回 10，派生类同名属性为 90。当前 Lua 读取的类型为 `number`、值为 90。IL2CPP 的继承距离判断已从源码核验。 | [Mono 成员登记](Runtime/Mono/Mt/MetaBinding.cs#L1406) · [原生成员登记](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1894) |
| <a id="bug-46201b536f89"></a>续审-10 | **已修复至宏配置验证范围。** 当前源码按平台宏预处理，Linux、macOS 桌面均启用动态模块加载与 POSIX I/O，Android、iOS 对照未开启这两个桌面开关。 | 完整 Linux/macOS Player 加载测试仍待运行。[桌面平台判断](ZLua~/zlua-vm/luaconf.h#L67) |
| <a id="bug-7bb496eb6691"></a>续审-11 | **已修复，Win64 ZLuaVM 拒绝给内联向量设置 uservalue。** 重编 VM 后，Vec3 调用 `debug.setuservalue` 得到明确错误，普通 userdata 能写入并读回同一张表。 | [调试接口检查](ZLua~/zlua-vm/ldblib.cpp#L83) |

验证环境为 Windows x64、Unity 2022.3.60f1、Mono / Lua 5.1 与 5.5，以及独立 ZLuaVM。帧末测试直接驱动生产协程的枚举器，HybridCLR 测试使用模拟安装目录和版本标记。原生枚举和 UTF-8 测试替换了宿主元数据或分配接口。桌面 Unix 结论来自源码和预处理检查。本轮没有运行完整 IL2CPP Player、Xcode 导出或 Linux/macOS Player。

---

## 2026-12-11 全库联合复审 · `5970715` 与未提交修复

前次联合复审登记了 **9 项 P1、8 项 P2**，原始用例现均已通过运行回归或对应范围的源码核验。第 13 项在本轮补测中通过，表内标明各项验证范围。

### 编译错误的复核结果 · 已关闭

| 范围 | 实际诊断及修复位置 |
| --- | --- |
| <a id="bug-f24ca52fcbbc"></a>IL2CPP 原生运行时 | 先前快照中的 C2665、C2660 已消失。本次 10:51 的快照因 `ArrayMarshal.cpp` 的头文件相对路径错误报 C1083，工作区已修正。北京时间 **10:57:17** 使用 Unity 2022.3.60f1 的头文件及 MSVC 重新进行 C++17 语法编译，**54/54 通过，零错误、零警告**。复编后核对运行时和 VM 的源码及头文件，内容与验证快照一致。[已更正的引用](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L27) |
| <a id="bug-c11d40e162b6"></a>Unity Editor / Mono | 中间快照曾因对象缓存释放签名和数值读取方法可见性报 CS7036、CS1061、CS0122。更新隔离工程的包源码后，Lua 5.1 和 5.5 两种配置均可编译并进入运行测试，Unity 两次均以 0 退出。[对象缓存释放](Runtime/Mono/Marshaling/ObjectRegistry.cs#L415) · [数值读取](Runtime/Mono/Marshaling/TypedMarshal.cs#L292) |

### P1 · 构建与运行正确性

| 编号 | 问题、证据及修复方向 |
| --- | --- |
| <a id="bug-5c046a96cdad"></a>1 | **已修复，AOT 泛型签名实测通过。** 原检查对泛型定义自身递归。当前隔离工程中，带 `List<string>` 形参的游戏接口能完成生成并写入代理文件。[递归终止条件](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs#L314) |
| <a id="bug-3b413fb7a0d6"></a>2 | **已修复，AOT 生成器排除了 Editor 专用接口。** 同一工程内放置游戏接口和 Editor 接口，生成到 `Assets/Generated` 后只收录前者，Player 程序集清单也排除了后者所在程序集。[程序集筛选](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs#L135) · [扫描入口](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs#L452) |
| <a id="bug-6df3cb83a4ca"></a>3 | **已修复，只有空桥接桩时构建检查会拒绝。** 隔离工程只执行 Install，委托桥有效条目为 0。当前生产检查抛出 `BuildFailedException`，要求运行 Generate/All。[生成记录校验](Editor/BuildProcessors/CheckGenerateAll.cs#L144) |
| <a id="bug-0b85792fa67d"></a>4 | **已修复，源码核验。** 长函数中原本会在第 65,535 条指令后截断的回退位置，现在从构建到 IR 字段均为 32 位。[IR 字段](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L164) · [回退位置赋值](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1819) |
| <a id="bug-ba4815459bf5"></a>5 | **已修复，Mono 实测及原生源码核验。** Lua 5.5 的 `3000000000` 在 `int/uint`、`int/long` 两组重载中分别选中 `uint`、`long`。IL2CPP 评分也已先检查取值范围。[Mono](Runtime/Mono/Emit/LuaArgMatcher.cs#L347) · [IL2CPP](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L178) |
| <a id="bug-5c394a570389"></a>6 | **已修复，Mono 接口形参接受 Lua 表。** Lua 5.1 和 5.5 中，显式 `Cast<I>()` 和单接口形参均读回 `Count=17`。接口与 `object` 重载同时存在时，两版均选中接口。[代理能力](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L279) · [形参封送](Runtime/Mono/Marshaling/ObjectMarshal.cs#L256) |
| <a id="bug-f6341c4b34ef"></a>7 | <a id="native-table-interface"></a>**已修复，源码核验。** IL2CPP 对普通自定义接口查询 AOT 代理注册表；遇到未注册的接口会继续考虑 `object` 候选。第五轮 R5-A-M7 的接口匹配部分统一在此跟踪。[原生评分](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L349) · [注册表查询](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L357) |
| <a id="bug-d1a07ee4ee2f"></a>8 | **已修复，宽整数的批量读取通过。** Lua 5.1、5.5 的 `ForEach<string,long>` 和字典转换均保留 `42L`、`9007199254740993L`，`GetKeys<long>()` 也能枚举宽整数。续审-03 跟踪同值键重复写入的问题。[批量收集](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1149) · [类型过滤](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1642) |
| <a id="bug-ee92c88b3006"></a>9 | **已修复，源码核验。** IL2CPP 创建封送上下文时已区分静态和扩展调用。通过静态类型调用重载扩展方法时，接收者参与形参计数及评分。[上下文参数](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L642) · [重载建桶](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1608) |

### P2 · 边界行为与性能

| 编号 | 问题、证据及修复方向 |
| --- | --- |
| <a id="bug-7da31ac5b9ac"></a>10 | **已修复，Win64 复测。** 修改向量元表后，单字节 NUL 键不会再读出或覆盖第一个分量。读写快速路径均先排除零字符。[读取](ZLua~/zlua-vm/lvm.cpp#L662) · [写入](ZLua~/zlua-vm/lvm.cpp#L737) |
| <a id="bug-dddd874aab25"></a>11 | **已修复，Win64 复测。** 同一函数先执行含 `math.abs` 的循环，再运行普通求和循环 25 次，后者已能编译。失败状态现按 `FORLOOP` 位置保存。[循环入口](ZLua~/zlua-vm/lvm.cpp#L2595) · [单循环状态](ZLua~/zlua-vm/jit/zlua_jit.cpp#L2236) |
| <a id="bug-da4fa4408cc6"></a>12 | **已修复，Lua 表转换跳过私有 setter。** 在 Mono / Lua 5.1、5.5 中，显式 Cast 和表形参转换后 `Balance` 都保留初值 7。公共转换已检查 setter 的公开性。[公共转换](Runtime/Common/XLuaCompat/XLuaTable.cs#L503) |
| <a id="bug-64f77d3e4c70"></a>13 | **已修复，完整遍历后会释放枚举器。** Mono / Lua 5.1、5.5 的原用例都读出两个元素并恰好调用一次 `Dispose`。增量-08 的显式接口用例发生在创建枚举器时。[释放路径](ZLua~/lualib/xluacompat.lua#L415) |
| <a id="bug-b0b411043abf"></a>14 | **已修复，生成器耗尽后继续返回 false。** Lua 5.1、5.5 的单元素 `xlua.util.cs_generator` 连续调用 `MoveNext()` 均依次得到 `true`、`false`、`false`。[结束状态](ZLua~/lualib/xluacompat.lua#L534) |
| <a id="bug-ce0ea3b786cd"></a>15 | **已修复，适配器能同时导出外部和嵌套类型。** 用包内 Lua 5.1 执行实际适配器，以测试表提供类型对象。`Ns.Outer` 和 `Ns.Outer+Inner` 两种注册顺序都能取回原外部、内部类型对象且保留外部成员。[嵌套类型加载](ZLua~/adaptors/adaptor.lua#L84) · [注册入口](ZLua~/adaptors/adaptor.lua#L138) |
| <a id="bug-7680545278fe"></a>16 | **数组数值校验已修复。** Mono / Lua 5.1、5.5 均拒绝原用例的下界 `4294967296` 和维长 `4294967297`，合法下界 1 能正确读回。IL2CPP 源码也已在转为 `int32_t` 前检查范围，对应翻译单元已通过编译，完整 Player 尚未运行。[Mono](Runtime/Mono/Lvm/ZLuaLib.cs#L983) · [IL2CPP](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L85) |
| <a id="bug-7a1c2569770b"></a>17 | **已修复，原生解析函数复测通过。** MSVC 编译当前函数后，`+-1`、`0x-1`、含内嵌 NUL 的 `12\0suffix` 均被拒绝，合法的 `UInt64.MaxValue` 解析成功。[长度感知解析](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L746) · [Lua 入口](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L899) |

### 已通过的回归与审查边界

- Win64 ZLuaVM 的协程、整数除法、取模以及上轮的循环计算用例通过。持续加载、预热并回收同一段代码 30,000 次后，新的函数仍能编译。上轮报告中的 Windows 代码池耗尽问题已通过复测。
- Unity Editor / Lua 5.1 中，已装箱的 `9007199254740993L` 传回 C# 如今会选中 `long` 重载。第 5 项是另一条数值范围问题，第 8 项发生于批量读取。
- 28 份干净的 PUC Lua 发行源码均成功应用对应补丁，合计 913 个 C 编译单元通过 MSVC 语法检查。三份内置 Lua 脚本与原生嵌入内容一致。4 个 asmdef、3 个 XML 及包清单可解析，292 份 Unity 元数据未发现重复 GUID。
- Windows 实测覆盖 Unity 2022.3.60f1 Editor、Lua 5.1/5.5 和独立 x64 ZLuaVM。IL2CPP 的验证包括源文件编译检查、生成物检查及指定函数测试。完整 IL2CPP Player、macOS、Linux、ARM64 设备行为及第三方插件二进制内部实现尚未验证。报告保留第五轮原文，未逐项重判其中 39 条历史记录。

---

## 2026-12-11 第五轮全量深度审核（基线：`7fab645..5970715` 全部 9 个新提交）

- **审查基线**：`main` 分支 `5970715`（覆盖 `4beb6d6`–`5970715` 全部 9 个提交：IL2CPP 40 项专项调优、AOT/Mono `[CSharpCallLua]` 接口代理、官方 xLua 273 项 UT 适配及第三/四轮修复残留），交叉核查 `ZLuaVM` 核心、字节码 IC、内联 `ZVEC`、Native JIT（x64 Win64/SysV + ARM64）、IL2CPP 运行时/封送桥、Mono 运行时/Emit/代理、C# 兼容层、Editor/CodeGen、内置 Lua 脚本及 16 份 Lua 5.1–5.5 补丁。
- **修复状态**：**39 / 39 ✅ 全部已修复并验证通过**（Part A `26 / 26 ✅` + Part B `13 / 13 ✅`，含专项复核 `R5-A-H9` C# 关键字接口成员转义）。
- **全链路实测矩阵（最终代码编辑后全量复验）**：
  - **Unity 4 个 C# 程序集**（`ZLua.Common` / `ZLua.Il2Cpp` / `ZLua.Mono` / `ZLua.Editor`）：**4 / 4 通过（0 错误）**。
  - **IL2CPP 原生 C++ 运行时**（`FastMT=1` 与 `FastMT=0` 双配置）：**94 / 94 翻译单元通过（0 错误、0 警告）**。
  - **ZLuaVM 7 配置整块编译 + 4 跨平台 W^X / iOS 模拟 + `续审-10` 4 平台预处理**：**全通过**。
  - **ZLuaVM + Native JIT 实机套件**：**47 / 47 通过**（R2 12/12 + R3 8/8 + R4 5/5 + R5/Inc/Cont 13/13 + OptEdge 9/9）。
  - **Mono/Compat 28 项对抗套件 × 3 Lua 版本（5.5 / 5.3 / 5.1）**：**84 / 84 通过**；**5 版本 Mono 回归矩阵**：**130 / 130 通过**；**Mono Lua 5.3 官方 xLua UT**：**249 / 273 通过（0 回归）**。
  - **真实 Unity 2022.3.62f2 Editor + 完整 IL2CPP Release Player（`XLuaOfficialUT_IL2CPP.exe`）**：`PrepareAndInstall`、`GenerateAndBuild` 与实机 Player 均 `ExitCode = 0`；官方 xLua UT **253 / 273 通过（0 回归）**，`IL2CPP_SPEC_02_03_04_05_AND_KEYWORDS_PASSED`、`IL2CPP_RT_01_TO_06_AND_INC2_CHECKS_PASSED`、`IL2CPP_R5_AND_INCREMENTAL_CHECKS_PASSED` 与 `IL2CPP_EXTRA_SANITY_PASSED` 全部实机通过。

### 总览统计（按归属区分：ZXLua 二开 vs ZLua 原生核心）

| 模块归属 | Critical（崩溃/UAF/堆破坏/类型混淆/UB） | High（严重失效/内存安全/编译失败/语义破坏） | Medium（边界缺陷/泄漏/不一致） | 合计 | 状态 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Part A：ZXLua 二开**（`ZLuaVM` / IC / `ZVEC` / Native JIT / 兼容层 / AOT&Mono 接口代理 / 补丁 / Editor） | **6** | **13** | **7** | **26** | **26 / 26 ✅** |
| **Part B：ZLua 原生核心**（IL2CPP 运行时与封送 / Mono 运行时与 Emit） | **3** | **6** | **4** | **13** | **13 / 13 ✅** |
| **第五轮总计** | **9** | **19** | **11** | **39** | **39 / 39 ✅** |

---

### Part A：ZXLua 二开问题清单（26 项）

#### R5-A-Critical（6 项）

1. <a id="bug-2673df9b4765"></a>**R5-A-C1 · `OP_CALL` `ttisCclosure` 填充 IC 将 `ZLUA_IC_CALL_CTOR_F3` 的 `Il2CppClass*` (`ptrD`) 误强转为 `Table*` 写 `zlua_ic_cached |= 1`（IL2CPP 类元数据破坏）**
   - **位置**：[lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L2459-L2464) · [FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2287)
   - **根因**：`zlua_rt_populate_call_ic` 在处理 `zlua_fast_call_struct_ctor` 时将 `binding->klass`（`Il2CppClass*`）写入 `ic->ptrD`；当 Lua 直接取出 `getmetatable(Vector3).__call` 并以 `(Vector3, x, y, z)` 调用时进入 `OP_CALL` 的 `ttisCclosure` 分支，`lvm.cpp:2464` 误将其强转为 `(Table*)` 并在偏移 `+13`（64 位 `Il2CppClass::gc_desc`）执行 `|= 1` 破坏元数据。
   - **修复建议**：`lvm.cpp` 在 `ttisCclosure` 填充分支拦截 `ccl->f == zlua_fast_call_struct_ctor`，并防卫性拒绝 `ic->kind == ZLUA_IC_CALL_CTOR_F3 || (ic->flags & 4) != 0` 写入 `Table*`。

2. <a id="bug-c54f09bfb742"></a>**R5-A-C2 · `zlua_vm_call_indexer_set` 预装箱 `ZVEC` 后离开帧解除 GC 根再调 `luaD_checkstack(L, 5)`（`Udata*` 悬垂 UAF）**
   - **位置**：[zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L1505-L1584)
   - **根因**：对内联 `Vector3` 写索引器（如 `v[0] = 5`）时，1507 行先在 `pinned + 1` 预装箱新建白色 `Udata* u`，1511 行 `zlua_fast_invoke_indexer_set` 因仅支持 `ByObj` 必返回 `0`，1514 行把 `u` 拷入 C 局部变量 `objCopy` 后，1530 行 `zlua_fast_leave_frame` 回退 `L->top` 使 `u` 彻底失根；随后 1560 行 `luaD_checkstack(L, 5)` 触发紧急 GC 释放 `u`，1563–1581 行解引用已释放 `Udata*`。
   - **修复建议**：当 `objIsZvec` 为真时直接跳过仅支持 `ByObj` 的快速索引器路径（删除失效的 `preboxedFast` 分支），直走 1559 行路径（先 `luaD_checkstack(L, 5)` 再预装箱并保持 `baseSlot + 0` 始终扎根）。

3. <a id="bug-eeae453fc917"></a>**R5-A-C3 · `RefObjFieldString` 在活跃 Lua 帧直接调用 `lua_checkstack(L, 2)` 导致 `ci->top` 永久增长（单循环栈暴涨至 `stack overflow`）且缺 `extern "C"` 异常兜底**
   - **位置**：[FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L383-L391) · [zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L1268-L1314)
   - **根因**：`zlua_vm_call_getter` 未切入合成 C 帧即直调 `zlua_fast_direct_get`，此时 `L->ci` 是活跃 Lua 帧且 `L->top == ci->top`。`RefObjFieldString` 每次未命中缓存（如空串 `""`、`len > 128` 或轮转 >64 串）调用 `lua_checkstack(L, 2)` 令 `ci->top += 2`，下条 `OP_CALL` 又把 `L->top` 推至 `ci->top`，循环 50 万次即爆 `LUAI_MAXSTACK`；且 `StringMarshal::Push` 无 `try/catch` 兜底，C++ 异常会穿透 `extern "C"` 边界。
   - **修复建议**：在 `zlua_vm_call_getter` 保存/恢复 Lua 帧 `savestack(L, L->ci->top)`；在 `FastMetatable.cpp:389` 为 `StringMarshal::Push` 补齐 `try/catch` 并先恢复 `ci->top` 再 `CallLuaError`。

4. <a id="bug-fad1d14dc9c7"></a>**R5-A-C4 · Native JIT `OP_CALL` 未对未物化调用准备寄存器执行 `CheckRegSafeAfterDeopt`（`OP_IDIV`/`OP_MOD` 合法 Deopt 后崩溃/误调）**
   - **位置**：[zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1822-L1890) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1642)
   - **根因**：`OP_SELF`/`OP_GETTABUP`/`OP_LOADK` 将 callee、`self` 与常量参数留在未物化状态；新增 `JOP_IDIV_I64`/`JOP_MOD_I64` 具有 `OpCanDeopt == true` 但 `OpHasSideEffect == false`，`OP_CALL` 未检验 `CheckRegSafeAfterDeopt(ai)` 及 `restartPc <= lastDeoptPc`。如 `obj:Add(i // d)` 在 `d == -1` 时于 `OP_IDIV` 合法 Deopt，解释器算完 `1 // -1` 进 `OP_CALL` 时 `base[a..a+1]` 为 `nil` 或旧值导致崩溃/误调。
   - **修复建议**：`OP_CALL` 对 `ai in [a .. a + b)` 全量校验 `CheckRegSafeAfterDeopt(ai)` 并拒绝 `(int)restartPc <= lastDeoptPc`；`OP_SELF` 同步更新 `regs[a + 1].originPc`；对正 2 的幂常量 `IDIV`/`MOD` 可豁免更新 `lastDeoptPc` 保性能。

5. <a id="bug-37cfc944afb4"></a>**R5-A-C5 · Native JIT `OP_MOVE` 对 `JV_PTR` 漏更新 `regs[a].originPc`，绕过全部三处 Deopt 安全检查（崩溃/读写错误对象）**
   - **位置**：[zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1276-L1284)
   - **根因**：`OP_MOVE` 的 `JV_PTR` 分支仅执行 `regs[a] = src;` 而遗漏 `if (IsRegMaterializedForDeopt(b)) regs[a].originPc = (uint16_t)pc;`。将外层对象/数组局部拷到循环临时槽 `local o = obj` 后，`originPc` 仍为 `0 < loopStartPc`，导致 `IsRegMaterializedForDeopt`、`CheckRegSafeAfterDeopt`、`NoteRegReadAtPc` 全部误判其已物化，触发 `OP_IDIV`/越界 Deopt 时 `base[a]` 为 `nil` 或陈旧对象。
   - **修复建议**：在 `zlua_jit.cpp:1282` 补齐 `if (IsRegMaterializedForDeopt(b)) regs[a].originPc = (uint16_t)pc;`。

6. <a id="bug-9ef6e2a20183"></a>**R5-A-C6 · Mono `LuaTableInterfaceProxy` 动态生成接口方法漏转发 `modreq`/`modopt`（`in` 参数与 C# 9 `init` 必抛 `TypeLoadException`）且 `in` 键索引器发射非法 IL**
   - **位置**：[LuaTableInterfaceProxy.cs](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L369-L376) · [LuaTableInterfaceProxy.cs](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L394-L444)
   - **根因**：C# 7.2+ `in` 参数带有 `modreq(InAttribute)`，C# 9 `init` setter 带有 `modreq(IsExternalInit)`；4 参 `tb.DefineMethod` 丢弃自定义修饰符，CLR `DefineMethodOverride` 校验签名必抛 `TypeLoadException`；同时 `this[in MyKey k]` 未先 `EmitLdind` 解引用即把 `MyKey&` 托管指针压作 `object`，生成不可验证非法 IL。
   - **修复建议**：改用 9 参 `tb.DefineMethod` 转发 `ReturnParameter` 与各形参的 `GetRequiredCustomModifiers()`/`GetOptionalCustomModifiers()`，并为 `IsByRef` 索引器键先 `EmitLdind` 再装箱。

#### R5-A-High（13 项）

| 编号 | 问题摘要 | 关键位置 | 根因与修复建议 |
| :--- | :--- | :--- | :--- |
| <a id="bug-c33678edeeaf"></a>**R5-A-H1** | `zlua_fast_try_push_cs_str` 在 `luaD_checkstack(L, 1)` 前判空缓存槽（紧急 GC 清槽后空指针解引用）且 C 帧未更新 `L->ci->top` | [zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L308-L322) | `luaD_checkstack` 触发紧急 GC 可令 `luaS_clearcache` 置空 `zlua_cs_str_val[slot]`，316 行即解引用 `NULL->tt`；且 C 帧 `L->top` 可超过 `ci->top`。需在 `luaD_checkstack` 后重读复检并维护 `!isLua(L->ci)` 的 `ci->top`。 |
| <a id="bug-11cb7890a59c"></a>**R5-A-H2** | `OP_SETTABLE` 整数数组快路径漏判 `h->zlua_mt_kind == 0`，篡改密封 `List`/`T[]` 元表 `mt[1]`/`mt[2]` 绕过反密封与 IC 失效 | [lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L2052-L2065) | 密封元表自身仅置 bit 0，`mt[1] = fn` 绕过 `zlua_on_table_mutated` 致陈旧 `LIST`/`SZARRAY` IC 持续生效。将守卫改为 `(h->zlua_mt_kind \| (h->zlua_ic_cached & 6)) == 0`（并在 `OP_SETLIST` 末补一次 `zlua_check_table_mutated`）。 |
| <a id="bug-25ae6018b8f7"></a>**R5-A-H3** | Native JIT `OP_GETUPVAL` `ZVEC3` 别名复用到循环临时槽后残留旧 `curLiveMask` 位，Deopt 守卫漏验 `ra.vreg == r` 致写回陈旧值 | [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L690-L715) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1394-L1399) | `IsRegMaterializedForDeopt`/`CheckRegSafeAfterDeopt` 未核验 `ra.vreg == (uint8_t)r`，复用寄存器 Deopt 时 `EmitSpill` 把旧 `vreg[r]` 写进 `base[r]` 造成静默数据损坏或类型错。两处统一补齐 `ra.vreg == (uint8_t)r`。 |
| <a id="bug-c51bff74a803"></a>**R5-A-H4** | `MetadataUtil::GetXLuaBaseLuaReference` 直读 `luaReference` 未验 `disposed`/`_disposedFlag`/`_domainId`，已释放对象回传 Lua 泄露复用的注册表槽 | [MetadataUtil.cpp](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L245-L326) · [ObjectMarshal.cpp](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L43-L67) | `luaReference` 为 `readonly`，`Dispose()` 或域重置后未清零，回传已释放 `LuaTable`/`LuaFunction`/代理会取出他人复用槽或 freelist 整数。缓存 `_disposedFlag`/`disposed`/`_domainId` 偏移并严格校验。 |
| <a id="bug-46306b4c13a0"></a>**R5-A-H5** | `byRefOutParamMask` 排除 `OpaqueValue` `out` 参数，静默丢弃 `i < 64` 的 `[LuaMarshalAs(OpaqueValue)] out T` 返回值 | [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L680-L686) · [MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L269-L340) | `MetaBinding.cpp:681` 以 `marshalType != OpaqueValue` 过滤 `byRefOutParamMask`，导致 `MethodBridge` 跳过推送 `OpaqueValue` `out` 槽。改为 `(isOut \|\| meta->marshalType != LuaMarshalType::OpaqueValue)`。 |
| <a id="bug-f740ad47896d"></a>**R5-A-H6** | `this ref MyStruct` 扩展方法写回误受 `byRefOutParamMask` 门控（bit 0 清零），结构修改静默丢失 | [MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L310-L327) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L680) | 扩展 `this ref` 在 `byRefOutParamMask` 清 bit 0 以免多返回，但 `TryWriteBackByVal` 误复用同一位掩码。写回判断应单独放行 `ctx->isExtension && i == 0 && IsByRefOutputParameter(method, 0)`。 |
| <a id="bug-b9d7890e0f0f"></a>**R5-A-H7** | `InvokeStaticMethodDispatch` 试探冒号去 `self` 命中单方法桶短路（无类型校验）破坏合法点号调用；`InvokeGtapThenFallback` 回退前破坏性 `lua_remove(L, 1)` | [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1029-L1040) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1338-L1363) | `MethodOverloadResolver::Resolve` 对 `methodCount == 1` 直接短路返回 `BestMatch`，致 `MyClass.Bar(MyClass, "hi")` 错走 1 参 `Bar(int)` 报错；`InvokeGtapThenFallback` 提前移除了第 1 参。需用 `IsApplicable` 核验并优先保留合法点号重载。 |
| <a id="bug-7c396b09b774"></a>**R5-A-H8** | `5.3.3.patch` 遗漏 `lgc.c` `sweepstep` `GCestimate` 修复（`zlua_ud_freelist` 致 Debug 断言中止 / Release 无符号下溢永久停摆自动 GC） | [5.3.3.patch](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L84-L100) | `5.3.3.patch` 改了 `freeobj` 却未同步 `ZLuaVM/lgc.cpp:1071-1073` 的 `sweepstep` `oldtotal` 增量更新，每次回收小 userdata 均下漂 `GCestimate`。补齐该 `sweepstep` hunk。 |
| <a id="bug-6e6ee038ebf2"></a>**R5-A-H9 ✅** | `XLuaInterfaceProxyCodegen` 对 5 类合法接口生成不可编译 C#（嵌套泛型、多参索引器、指针/`Span`/`ref` 返回、混合交错+多维数组、`_res`/`value` 碰撞与超 511 字符类名） | [XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) | 任一命中即导致整个 `XLuaInterfaceProxies.g.cs` 编译失败。已重构 `FormatTypeName`（逐层分配泛型实参与外向内收集数组秩），在 `CanGenerateProxy` 过滤指针/`ByRefLike`/`ref` 返回/多参索引器，规避局部名碰撞并截断加哈希。**专项复核 ✅ 已修复**：显式接口实现的属性/事件/方法/命名空间标识符现统一执行 C# 关键字转义（`@class`/`@event`/`@object` 等），同时保留原始 Lua 键名，已在 Unity Roslyn 与真实 Unity 2022.3.62f2 IL2CPP Release Player 实测通过。 |
| <a id="bug-3983cd0feed5"></a>**R5-A-H10** | AOT 缓存接口代理热路径违背多项 xLua 语义（值类型 `nil` 返回抛错、`byte[]` 推成 userdata、无默认构造 POCO 抛错、泄露原始 `LuaScriptException`、缺桥未回退及 Editor 下遮蔽 Mono 代理） | [XLuaInterfaceProxyRegistry.cs](Runtime/Common/XLuaCompat/XLuaInterfaceProxyRegistry.cs#L141-L169) · [XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs#L417-L601) | 改为支持 `allowNilValueReturn: true` 的委托获取与缺桥回退 `CallMethod`，`CanUseCachedDelegate` 对齐 `FastDelegateEligibility<T>` 排除 `byte[]`/`object`/`decimal`/`Nullable<T>` 及不合资格返回类型，统一包装 `XLua.LuaException`，改用 `SubsystemRegistration` 且 `#if !UNITY_EDITOR` 防遮蔽 Mono。 |
| <a id="bug-0686386b538c"></a>**R5-A-H11** | 双端接口代理 `AddEvent`/`RemoveEvent` 均按抽象 `System.Delegate` 取表值，Lua 表存 Lua 函数或已订阅 Lua 委托时必崩 | [XLuaInterfaceProxyRegistry.cs](Runtime/Common/XLuaCompat/XLuaInterfaceProxyRegistry.cs#L116-L139) · [LuaTableInterfaceProxy.cs](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L52-L75) | 无法为抽象 `System.Delegate` 创建 Lua 委托桥。将双端 `AddEvent`/`RemoveEvent` 改为泛型 `AddEvent<THandler>` / `RemoveEvent<THandler>` 以具体委托类型取表值。 |
| <a id="bug-838e6cddc4b8"></a>**R5-A-H12** | Mono `PopTypedValue` / `CSharpToLuaBridgeExpressionBuilder` 三重回归：`Nullable<MyStruct>` 抛 `InvalidCastException`、含接口字段结构体失败、`decimal` 截断/溢出；`PopDelegateValue` 绕过 `NilReturnAsDefault` 破坏原生 ZLua 严格语义且 `[UserData]` 值类型 `nil` 返回 NRE | [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1546-L1621) · [CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L548-L699) | `PopTypedValue` 入口先解包 `Nullable<T>`、表转结构体走 `CastToType`、`decimal` 交 `PrimitiveMarshal.PopDecimal`；`CSharpToLuaBridgeExpressionBuilder` 严格按 `target.NilReturnAsDefault` 门控 `nil -> default(T)` 并修复 `UserData` 路径。 |
| <a id="bug-45198072c6a5"></a>**R5-A-H13** | Mono xLua 兼容三项高危缺口：`LuaArgMatcher` 尾部 `out` 占位符反超精确元数重载并丢弃实参；`ConstructorEmitter` 漏改 `GetMaxLuaArity` 致多构造/单构造结构体 `out` 占位失败；`LuaTableInterfaceProxyFactory` 未过滤非 public/`ref` 返回/指针/`ByRefLike` 且 `TableCast` 异常泄漏 `ownedTable` | [LuaArgMatcher.cs](Runtime/Mono/Emit/LuaArgMatcher.cs#L113-L270) · [ConstructorEmitter.cs](Runtime/Mono/Emit/ConstructorEmitter.cs#L607-L611) · [LuaTableInterfaceProxy.cs](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L290-L358) · [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1058-L1067) | 将 `outPlaceholdersUsed == 0` 排在丢弃实参候选之前；`ConstructorEmitter.cs:610` 改用 `GetMaxLuaArity`；`BuildFactory` 补全 public 可见性与非安全类型过滤，并在 `TableCast` 用 `try/catch` 释放 `ownedTable`。 |

#### R5-A-Medium（7 项）

- <a id="bug-0ef7dd4a8106"></a>**R5-A-M1**：[zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L1261) — `zlua_writeback_zvec_from_slot` 缺少 `rttype(dst) == origZvecTt`（及栈上界）校验，setter 重入改写变量后被写回覆写。
- <a id="bug-78a24bebd5d4"></a>**R5-A-M2**：[lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L656-L677) · [lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L915-L927) — 密封后对 `mt.__index`/`mt.__newindex` 执行 `rawset`/热修复仅递增 `shape_ver`/`epoch` 未反密封，内联 `ZVEC2`/`ZVEC3` 字段访问仍直通绕过热修函数。
- <a id="bug-36c6fb92d920"></a>**R5-A-M3**：[zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L184-L197) — Apple Silicon 多 `lua_State` 共存时 `DestroyCodePool` 未调用 `DrainPendingFrees(pool)`，永久泄漏共享 4 MiB `MAP_JIT` 池块直至全进程所有状态关闭。
- <a id="bug-979a008fa468"></a>**R5-A-M4**：[MethodOverloadResolver.cpp](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L63-L76) · [StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L605-L620) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L353-L442) · [MetaBinding.cs](Runtime/Mono/Mt/MetaBinding.cs#L1053-L1203) — IL2CPP `ref`/`in` 与按值 `T` 同分致 `M(T)`+`M(in T)` 报 `ambiguous`，`StructMarshal::PopValue` / `Lua2CSMarshalUnityVector*` 未解包 `XLua.RawObject`；Mono `[LuaCallCSharp]` 扩展方法与同名实例方法并存报 `ambiguous`。
- <a id="bug-42aa9cc3ce0a"></a>**R5-A-M5**：[XLuaFunction.cs](Runtime/Common/XLuaCompat/XLuaFunction.cs#L521-L589) · [ObjectMarshal.cs](Runtime/Mono/Marshaling/ObjectMarshal.cs#L29-L70) · [LuaTableInterfaceProxy.cs](Runtime/Mono/Lvm/LuaTableInterfaceProxy.cs#L394-L426) — `HasNestedCollectionMember` 漏检 `T[]`、`Nullable<T>` 及嵌套抽象/无参构造缺失类；Mono `ObjectMarshal.Push` 未解包 `IXLuaTableProxy`/`ILuaTableBackedProxy`（`object[]` 泄露代理类名）；Mono 代理硬编码 `"Item"` 忽略 `[IndexerName]`。
- <a id="bug-9efcd4ff6bb1"></a>**R5-A-M6**：[StrippedAotAssemblyDir.cs](Editor/Utils/StrippedAotAssemblyDir.cs#L113-L232) — `MirrorDirectoryVerified` Phase 3 逐文件 `File.Move` 非原子，中途失败残留残缺 DLL 会污染禁用 HybridCLR 时的 `LocalCache`，应改用目录级原子交换。
- <a id="bug-94423dcc954f"></a>**R5-A-M7**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua#L612-L703) · [MetadataUtil.cpp](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L398) · [PrimitiveMarshal.cpp](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp#L81-L234) — `xlua.util.state` 改用 `debug.getmetatable` 防 `__metatable` 保护误报；`ClearXLuaTypeLookupCache` 同步重置 `s_xluaExtensionClassesInited`；Lua 表与接口形参的匹配见[联合复审第 7 项](#native-table-interface)；`Decimal.ToDouble` 直调前补 `ClassInit`。

---

### Part B：ZLua 原生核心问题清单（13 项）

#### R5-B-Critical（3 项）

1. <a id="bug-1ead749ec198"></a>**R5-B-C1 · IL2CPP `TryMaterializeDefaultParam` 对 `in string` / `in object` 默认参数按值类型 `ZLuaObjectUnbox` 拷贝载荷作指针（调用即 SEGFAULT）**
   - **位置**：[MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L374-L411) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L1406-L1413) · [MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L74-L91)
   - **根因**：所有 `byref` 参数均有 `passByValue == false`，`TryMaterializeDefaultParam` 仅判 `if (meta->passByValue)`，导致 `in string s = "hello"` 被当作值类型 `ZLuaObjectUnbox` 把字符串长度与前两字符拷贝进非托管内存当作 `Il2CppString*` 传给 C#，一解引用即段错误。
   - **修复建议**：将 `byref` 引用类型默认值（`meta->type->byref && IsReferenceType(&typeKlass->byval_arg)`）存入 GC 扎根的 `defaultObjectSlots`，并在 `FillDefaultParam` 写入栈槽 `Il2CppObject*` 后传递其地址。

2. <a id="bug-f3f4a9920983"></a>**R5-B-C2 · Mono Pre-5.3 `LuaDll.lua_tointeger` / `lua_try_tointeger` 在 LuaJIT / 32 位 5.1 下截断 >32 位整数，且对 `NaN`/`Inf`/`1e20` 产生 C 浮点转整型 UB 垃圾值**
   - **位置**：[LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs#L842-L886) · [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs#L914-L935)
   - **根因**：`lua_isinteger` 在 Pre-5.3 对 `[-2^63, 2^63)` 整浮点返回 `1`，但 `lua_tointeger` 走原生 P/Invoke（LuaJIT 64 位仍用 32 位 `lj_num2int`）静默截断 `5000000000`；`lua_try_tointeger` 在 Lua 5.1/5.2/LuaJIT 均未过滤 `NaN`/`Inf`/越界/小数即返回 `true`，绕过后续范围检查。
   - **修复建议**：对齐 IL2CPP `LuaCompatible.h:93-109`，在 `ZLUA_MONO_LUA_PRE53` 统一通过 `lua_tonumber` 校验有限性、范围 `[-2^63, 2^63)` 与 `Math.Truncate(n) == n` 后再转 `(long)n`。

3. <a id="bug-ebd466432627"></a>**R5-B-C3 · Mono `ObjectRegistry.s_freeCacheKeys` LIFO 栈引发确定性 ABA：单次 `Push` 内复用的 `cacheKey` 被陈旧 `__gc` 误逐出存活对象并二次释放键**
   - **位置**：[ObjectRegistry.cs](Runtime/Mono/Marshaling/ObjectRegistry.cs#L217-L236) · [ObjectRegistry.cs](Runtime/Mono/Marshaling/ObjectRegistry.cs#L461-L598)
   - **根因**：弱值表清空后但 `U1.__gc` 尚未执行时再次 `Push(obj)`：`InvalidateCacheEntry` 把 `K` 压入 LIFO 栈 `s_freeCacheKeys`，紧接着 `AddToObjectCache` 立刻弹出同一 `K` 赋给新存活对象 `U2`；随后 `U1.__gc` 比对 `currentCacheKey == K` 命中，错误逐出 `U2` 并二次归还 `K`，破坏对象引用同一性与弱表槽唯一性。
   - **修复建议**：为每个缓存条目绑定单调递增不复用的 `long CacheToken`（或同时校验 `SlotIndex`），`RemoveFromObjectCache` 与 `InvalidateCacheEntry` 按 `Token`/`SlotIndex` 判定归属。

#### R5-B-High（6 项）

| 编号 | 问题摘要 | 关键位置 | 根因与修复建议 |
| :--- | :--- | :--- | :--- |
| <a id="bug-298ce6c73101"></a>**R5-B-H1** | IL2CPP `HasSameMethodSignature` 绑定 `staticMethods` 时也剥离扩展方法第 0 参，静默删除静态扩展类重载（如 `Enumerable.Sum`） | [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1840-L1902) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L2034) | 静态调用需保留第 0 参类型区分，剥离后同尾参扩展重载被误判重复而丢弃。为 `AddToMethodGroup`/`HasSameMethodSignature` 增加 `bool stripExtensionThis`（`staticMethods` 传 `false`）。 |
| <a id="bug-052a103cd95f"></a>**R5-B-H2** | IL2CPP `DelegateBridge::PopDelegateByRefOut` 误检 `stackSlots <= 1`（`out` 恒为 `0`），首槽为 `nil` 时清空整个 `UnpackedValues` `out` 结构体；且 `CreateByRefParamMeta` 对 `out` 设 `requireWrite = false` | [DelegateBridge.cpp](ZLua~/zlua-runtime/bridge/DelegateBridge.cpp#L131-L149) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L1408-L1413) | 改为 `OutPushSlotCount(paramMeta) <= 1`；在 `CompositeMarshal` 校验 `property->set != nullptr`（或对委托 `out` 开启 `requireWrite`）。 |
| <a id="bug-555da63f4129"></a>**R5-B-H3** | Mono `CSharpToLuaBridgeExpressionBuilder` `long`/`ulong`/整数委托快路径绕过 `PrimitiveMarshal`（Pre-5.3 截断 `long.MaxValue`/装箱 `Int64` 变 `0`；Lua 5.3+ 浮点 `3.7` 转 `Func<int>` 静默返回 `0`） | [CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L436-L444) · [CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L578-L629) | `BuildDefaultPush` 改走 `PrimitiveMarshal.PushInt64`/`PushUInt64`，`BuildPopAtIndex` 改走 `PrimitiveMarshal.Pop*`（按 `NilReturnAsDefault` 处理 `nil`）。 |
| <a id="bug-66d44ebfcdee"></a>**R5-B-H4** | Mono `LuaArgMatcher` 对装箱 `bool`/`Enum` 给出 20 分精确匹配，但 `PrimitiveMarshal.PopBool` 与 `TryReadBoxedOrRawNumeric` 拒收导致运行时抛错 | [LuaArgMatcher.cs](Runtime/Mono/Emit/LuaArgMatcher.cs#L423-L458) · [PrimitiveMarshal.cs](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L51-L90) · [PrimitiveMarshal.cs](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L161-L174) | `PopBool` 补齐直接装箱 `bool` userdata 拆箱；为 `Enum` 形参补齐装箱/包装同类型枚举拆箱。 |
| <a id="bug-ce18f5d52a87"></a>**R5-B-H5** | Mono `PrimitiveMarshal.PopDecimal` 边界校验用严格 `<`/`>`，`±2^96`（含 `PushDecimal(decimal.MaxValue)` 舍入值）漏判抛未捕获 `OverflowException` | [PrimitiveMarshal.cs](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L366-L391) | 两处 `<`/`>` 改为 `<=`/`>=`。 |
| <a id="bug-9e49c749a99b"></a>**R5-B-H6** | Mono `DefaultParameterUtil.BuildCachedDefaults` 未做类型归一：`Nullable<Enum>` 默认值（装箱 `int`）在重载/ByVal 路径抛 `InvalidCastException`/`ArgumentException`，`MyStruct = default`（`null`）在 ByVal `InterpretedMethodInvoker` 路径 `unbox.any` 抛 NRE | [DefaultParameterUtil.cs](Runtime/Mono/Emit/DefaultParameterUtil.cs#L150-L167) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs#L583-L588) · [MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs#L786-L914) | 在 `BuildCachedDefaults` 统一对非可空值类型 `null` 生成 `Activator.CreateInstance`，对枚举/数值不匹配类型预先 `Enum.ToObject`/`Convert.ChangeType` 归一。 **结构体默认值子项在固定交付版通过独验，待最终快照回归。** 五版 Mono 可选参数专项各 30/30，退出 0。[分项独验](CODEX-REIVEW/2026-12-11-停审收尾-汇合测试.md)  修复前， 五版 Mono 在预编译 C# 10 含显式无参构造器的业务结构体上，把省略的 `= default` 填为 91；静态方法、类构造器、带 out 的方法及 ByVal 结构体实例方法（`MethodEmitter.cs:827`，另 `BuildPointerCore:945` 同源）均复现；同一 `CSharp10Stamp.dll` 在 Win64 IL2CPP Release Player（Lua 5.5.0）四条路径及直接 C#、原版 xLua 均得 0。[agy 双端实测](CODEX-REIVEW/2026-12-11-agy审核-可选参数.md) 修改3 自测：绑定时按 CLR 零初始化取得装箱默认值，ByVal 和指针入口复用同一缓存。五版 Mono 的静态方法、类构造器、out 方法、ByVal 和带指针方法均得到零初始化值；显式构造仍为 91。与 R5-B-M2 共用的专项 24/30→30/30，修后退出 0。原生 Lua 5.5.0 Player 对照四条原路径通过。[接手快照、补丁及逐项结果](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip) |

#### R5-B-Medium（4 项）

- <a id="bug-27a0d35cc8d2"></a>**R5-B-M1**：[DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L314-L353) — IL2CPP `FullGenericSharingReflectionInvoke` 仍对全部 `byref` 推送 `OpaqueValue` 并忽略多返回 `ref`/`out` 写回，与 `DelegateBridgeCodgen.cs` 不一致。
- <a id="bug-40fd73694271"></a>**R5-B-M2**：[MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs#L1019-L1143) — 静态重载冒号去 `self` 未计入 `paramsOverflowCore`（`>16` 参误剥首参），且 `AnyMethodAcceptsTypeTableFirst` 跨元数全局判断致冒号/点号误分发。 **冒号重载子项在固定交付版通过独验，待最终快照回归。** 五版 Mono 可选参数专项各 30/30，退出 0。[分项独验](CODEX-REIVEW/2026-12-11-停审收尾-汇合测试.md)  修复前， 虽改为桶级 `acceptsTypeTableAtArity[rawCount]`，仍未校验桶内 `object` 首参候选能否匹配其余实参：`ColonOpt(object, string="def")` 与 `ColonOpt(int, string="def", bool=true)` 并存时，`OrderService:ColonOpt(42)` 在五版 Mono 均报 `no matching overload`，点号与 2/3 参冒号正常，Win64 IL2CPP Release Player（Lua 5.5.0）返回预期 `int:42:def:True`。[agy 双端实测](CODEX-REIVEW/2026-12-11-agy审核-可选参数.md) 修改3 自测：对收到的完整实参评分，若类型表不是适用签名的实参，再按冒号调用评分。五版 Mono 的 `OrderService:ColonOpt(42)` 均得 `int:42:def:True`；显式类型表配字符串、默认尾参、错误输入和 17 参 `params` 对照通过。接手快照完整可选参数夹具每版 144/152→150/152，修后仅 agy-可选-02 两项失败。Lua 5.5.0 Win64 Player 的原冒号用例通过。[补丁与实测](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip)
- <a id="bug-32560123fc75"></a>**R5-B-M3**：[DynamicBridgeFactory.cs](Runtime/Mono/DelegateImpl/DynamicBridgeFactory.cs#L249-L362) — 缺少 `lua_checkstack(L, nArgs + nRet + 4)`，且多返回 `ref`/`out` 写回硬编码 `LuaMarshalType.Default` 丢弃参数级 `[LuaMarshalAs]`。
- <a id="bug-a0c6e77419e6"></a>**R5-B-M4**：[StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs#L280-L333) · [ByValInstanceOps.cs](Runtime/Mono/Emit/ByValInstanceOps.cs#L264-L273) — `PopFromLuaTable` 无保护 `lua_getfield`（`__index` `error` 跨反向 P/Invoke `longjmp` 崩溃）及循环表无限递归；`ByValInstanceOps.CreateBlittableInvoker` 对 `ref`/`out` 指针参数发射非法 `stelem.ref`。

---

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

1. <a id="bug-701279736f5c"></a>**R4-A-C1 ✅ · `MethodBridge::DefaultInvokeLuaMethod<true>` 对所有 `out` 参数误按 `void**` 解引用（IL2CPP 下段错误 / 堆破坏）**
   - **位置**：[MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L91-L130) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L1330-L1354) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L729-L743)
   - **根因**：`CreateOutParamMeta` 保留 `paramMeta->type = byrefType`（`byref == 1`）、`size = sizeof(T)`、`stackSlots = 0`，但 `MethodBridge::DefaultInvokeLuaMethod<true>` 为 `out` 参数分配 `alloca(paramMeta->size)` 存放直接值 `T`，随后调用 `PushLuaMethodResultSlot` 误因 `meta->type->byref` 执行 `void* referredAddr = *(void**)storage;` 解引用值本身（并绕过 `out` 结构体的 `[LuaMarshalAs(Table/UnpackedValues)]`）。
   - **已落地修复**：拆分独立 `PushLuaOutParamSlot` 供 `out` 参数使用，直接按值调用 `paramMeta->cs2luaWriter`（若为 `OpaqueValue` 则剥离 `byref` 后按值 `TypedMarshal::PushByType`），仅保留 `PushLuaMethodResultSlot` 的 `*(void**)storage` 用于 `byref` 返回值。

2. <a id="bug-01cb81dab776"></a>**R4-A-C2 ✅ · `zlua_jit_exec_or_compile_loop` 在 `consecDeopts >= 16` 时无活跃嵌套保护即 `delete meta`（递归 JIT 循环堆 UAF / Double-Free）**
   - **位置**：[zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L2194-L2229)
   - **根因**：`hasExternalCalls == true` 的 JIT 循环经回调递归重入同一 `Proto*` 时，外层帧仍持有局部变量 `meta`。若内层命中 `++meta->consecDeopts >= 16u`，未检查 `G(L)->zlua_in_jit_loop == 0` 即释放 `meta`，外层返回后造成 UAF / 二次 `delete`。
   - **已落地修复**：在进入 `JitLoopExecGuard` 前缓存 `hasExt` 与 `entryFn`；返回后校验 `p->zlua_jit_code == meta`；命中 `consecDeopts >= 16u` 时仅当 `G(L)->zlua_in_jit_loop == 0` 才回收代码并 `delete meta`，否则仅标记 `p->zlua_jit_state = ZLUA_JIT_STATE_FAILED` 延迟至外层退出或 `Proto` 销毁时释放。

3. <a id="bug-2e36b50464f2"></a>**R4-A-C3 ✅ · `TypeRegistryArray::CreateTypeTable` 密封后写 `__len` 触发自动反密封，致全部 `T[]` 丧失 FastMT kind 3 / 数组 IC / JIT 数组快路径**
   - **位置**：[TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L331-L348) · [TypeRegistryCommon.h](ZLua~/zlua-runtime/mt/TypeRegistryCommon.h#L48-L49) · [TypeRegistryCommon.cpp](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L655-L675)
   - **根因**：`AttachArrayInstanceMetatable` 先以 `kind = 3` 密封元表，随后 `CreateTypeTable` 又写入 `__len` 立刻触发 `zlua_unseal_mt_table` 清空 `zlua_mt_kind`/`zlua_index`/`zlua_newindex`；同时带索引器或数组类型在 `AttachFastInstanceIndexTables` 中先以 `kind = 1` 密封、再写 `rawseti(1/2)` 反密封、最后重封，无谓递增 `zlua_ic_epoch`。
   - **已落地修复**：将 `arrayLen` 参数传入 `AttachArrayInstanceMetatable` 并在密封前写入 `__len`；为 `AttachFastInstanceIndexTables` 增加 `bool sealNow = true` 参数，索引器与一维数组元表全部先写完 `rawseti(1/2)` 后统一仅密封一次。

4. <a id="bug-423e900a65a7"></a>**R4-A-C4 ✅ · `SZARRAY_*`、`OBJ_FIELD_*`、`ZLUA_IC_CALL_INST_OBJ_R4` IC 与 JIT 缺失运行期 `obj->klass` / `arg0->klass` 校验（换元表类型混淆 / 任意堆读写）**
   - **位置**：[zlua_ic.h](ZLua~/zlua-vm/zlua_ic.h#L70-L89) · [FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1914-L2320) · [lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L97-L120) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L713-L865)
   - **根因**：`SZARRAY_*` 与 `OBJ_FIELD_*` 在 `FastMetatable.cpp` 填充时未写入 `ptrF`，`ZLUA_IC_CALL_INST_OBJ_R4` 未记录/校验 `arg0->klass`，且 JIT `EmitFieldGetFromObj`/`EmitFieldSetOnObj` 与数组读写未发射 `RequireObjKlass` 守卫，`debug.setmetatable` 换元表可绕过类型检查直接读写任意对象或调用不匹配的原生函数。
   - **已落地修复**：为 `ZLuaICSlot` 新增 `const void* ptrG` 保存 `arg0->klass`；在 `FastMetatable.cpp` 为全部 `SZARRAY_*`、`OBJ_FIELD_*`（含 `ZVEC`/`BLIT`）校验属主并写入 `ptrF`，为 `CALL_INST_OBJ_R4` 校验 `arg0->klass` 赋值兼容性并写入 `ptrG`；在 `lvm.cpp` 解释器 IC 与 `zlua_jit.cpp` JIT（含上值提升路径）全部补齐 `RequireObjKlass` 精确校验。

#### R4-A-High（8 项 ✅）

| 编号 | 问题摘要 | 关键位置 | 根因与已落地修复 |
| :--- | :--- | :--- | :--- |
| <a id="bug-9f1632538af4"></a>**R4-A-H1 ✅** | `zlua_vm_call_indexer_set` 快路径在 `zlua_fast_leave_frame` 前写回闭合/C 上值 `ZVEC` 静默丢失 | [zlua_fastmt.cpp](ZLua~/zlua-vm/zlua_fastmt.cpp#L1474-L1511) | 写回时 `L->ci` 仍指向合成哨兵 C 帧（`!isLua(L->ci)`），致闭合上值/C 上值分支失效。已改为先在离开帧前拷贝出变更后的浮点分量，执行 `zlua_fast_leave_frame` 恢复真实调用者 `L->ci` 后再执行写回。 |
| <a id="bug-e61a30edf584"></a>**R4-A-H2 ✅** | `zlua_rt_populate_get_ic`/`set_ic` 无 `Protect` 直调 `TryGetOrRegisterInlineVecTag` 触发 `.cctor`/扩栈致 `base` 悬垂 | [FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1998-L2145) | 冷填充回调运行在 `luaV_execute` 无栈重载区间，调用可分配/可跑静态构造的注册接口会令解释器 `base` 失效。已改为只读无分配 `StructMarshal::TryGetCachedInlineVecTag`。 |
| <a id="bug-636d5de928d2"></a>**R4-A-H3 ✅** | `LuaException::CallLuaError` 无 `lua_checkstack(L, 1)` 压栈抛错 + >2048B 报错 `std::string` 跨 longjmp 泄漏 | [LuaException.cpp](ZLua~/zlua-runtime/utils/LuaException.cpp#L94-L132) | 在 `L->top == L->ci->top` 的 Lua 帧直接压栈抛错可能越界，且超长错误消息在 `std::string` 析构前调用 `lua_pushlstring` 存在 OOM longjmp 泄漏。已改为截断拷贝至栈缓冲、确保 `std::string` 完全析构后再 `lua_checkstack(L, 1)` 并 `lua_pushlstring` + `lua_error`。 |
| <a id="bug-30cb05dd16c2"></a>**R4-A-H4 ✅** | `StructMarshal` 与 `CompositeMarshal` 将含托管引用大结构体暂存至 Boehm GC 不可见的 C++ 原生堆 + 指针属性 ABI 漏判 `IsPointerType` | [StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L376-L520) · [CompositeMarshal.cpp](ZLua~/zlua-runtime/marshal/CompositeMarshal.cpp#L133-L208) | `std::vector` 位于 `::operator new` 原生堆不被 Boehm GC 扫描，期间触发 GC 可回收唯一托管引用；且属性 setter 漏判 `MetadataUtil::IsPointerType`。已改用 128B 线程栈缓冲 + 含托管引用超长结构体改用 `Object::New` 托管堆根暂存，并补齐 `IsPointerType` 传参判断。 |
| <a id="bug-2d786f4ab5e3"></a>**R4-A-H5 ✅** | PUC-Rio Lua 5.3 补丁 `5.3.3.patch` 未同步 V3 安全修复（残缺清零、哨兵帧 `nil`、缺 `L->nny`、OOM 无保护分配） | [5.3.3.patch](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L215-L226) | 同步 `ZLua~/zlua-vm/` 修复：freelist 复用 userdata 全量 `memset(..., 0, s)`；`zlua_fast_enter_frame`/`leave_frame` 与 `zlua_vm_try_fast_call` 写入 `zlua_fast_frame_sentinel` 并维护 `L->nny` 禁止跨 C++ 栈 yield；`zlua_fast_pcall_prim` 溢出改推预分配 `G(L)->memerrmsg`。 |
| <a id="bug-6b02845afedd"></a>**R4-A-H6 ✅** | IL2CPP 委托桥（`DelegateBridgeCodgen.cs`）与 FGS 反射调用为展开参数分两次校验致 Lua 栈空间不足 | [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L497-L530) · [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L298-L315) | 原逻辑先按参数个数校验并压入 `errfunc`/`func`，再仅按额外槽数二次校验，多参数 `UnpackedValues` 展开时总需求可超帧边界。已改为压栈前先汇总全部参数实际 `stackSlots` 一次性执行 `zlua_fast_prepare_call(..., _totalPushSlots + 4)` / `lua_checkstack(L, _totalPushSlots + 6)`。 |
| <a id="bug-d24dab0e494a"></a>**R4-A-H7 ✅** | Lua 5.1 装箱 `Int64`/`UInt64` 及精确装箱基元在 Mono/IL2CPP 重载决议中错选 `object` 重载 | [LuaArgMatcher.cs](Runtime/Mono/Emit/LuaArgMatcher.cs#L399-L515) · [MethodOverloadResolver.cpp](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L91-L165) | Lua 5.1 为保精度将超过 `±2^53` 的 64 位整数装箱为 `ByObj` userdata，而重载评分仅对 `LUA_TNUMBER` 匹配数值形参，导致 `Pick(long)`/`Pick(object)` 错选 `object`。已在 Mono 与 IL2CPP 重载评分中优先按 `Identity` 匹配视图类型一致的精确装箱数值/布尔/枚举，并保持 `zlua.cast(..., object)` 命中 `object`。 |
| <a id="bug-669b8a106108"></a>**R4-A-H8 ✅** | HybridCLR 镜像吞掉旧 DLL 删除异常且空源目录误复用旧缓存，导致新旧混合或陈旧 DLL 流入代码生成 | [StrippedAotAssemblyDir.cs](Editor/Utils/StrippedAotAssemblyDir.cs#L27-L235) · [PrebuildCommand.cs](Editor/Commands/PrebuildCommand.cs#L61-L76) | `File.Delete` 异常被忽略且空源目录仍回落检查旧目标目录。已重构为临时目录分阶段复制 + 严格清单校验 + 任何旧 DLL 无法删除（如文件锁）立即失败回报错；HybridCLR 启用时禁止静默复用本地旧缓存，并新增 `StrippedAotAssemblySource` 供 `PrebuildCommand` 显式区分镜像与本地缓存。 |

#### R4-A-Medium（7 项 ✅）

- <a id="bug-a2df306f86f3"></a>**R4-A-M1 ✅**：[lvm.cpp](ZLua~/zlua-vm/lvm.cpp#L555-L640) — 在 `zlua_ic_populate_get_cold`、`zlua_ic_populate_set_cold` 与 `OP_CALL` 缓存 `Table*` 元表（`ptrA`/`ptrD`/`ptrE`）时全部置位 `mt->zlua_ic_cached |= 1`，确保元表 GC 释放时 `luaH_free` 必然递增 `zlua_ic_epoch`。
- <a id="bug-104b701ff4e6"></a>**R4-A-M2 ✅**：[XLuaFunction.cs](Runtime/Common/XLuaCompat/XLuaFunction.cs#L338-L580) · [IXLuaCompatRuntime.cs](Runtime/Common/IXLuaCompatRuntime.cs#L99) · [LuaMethod.cs](Runtime/Il2Cpp/LuaMethod.cs#L34-L38) · [MarshalDefs.h](ZLua~/zlua-runtime/marshal/MarshalDefs.h#L364-L371) · [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L338-L470) · [XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) · [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) · [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L470-L615) · [CSharpToLuaBridgeExpressionBuilder.cs](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L470-L650) — 为 `XLua.LuaFunction.Func<T>()`/`Cast<T>()` 增加 `allowNilValueReturn` 标志（IL2CPP 复用 `LuaMethod::flags` 并在 `_status < 0` 冷路径及通用路径处理 `nil -> default(T)`，**保持 `_status == LUA_OK` 热路径 0 ns 零额外指令**；Mono 在 `BuildPopReturn` 补齐非可空值类型 `nil -> default(T)`）；同时在 `FastDelegateEligibility<T>` 递归检查嵌套集合成员（带环检测）并排除接口/抽象类/无公有无参构造类，原生 `ZLua` 委托维持严格语义不变。**增量复核 ✅ 已补齐修复**：Mono `XLuaCompatRuntimeMono.LoadString` 与 IL2CPP `LuaIl2CppAppDomain_LoadStringInternal` 委托分支均已改为以 `allowNilValueReturn: true` 创建委托，双端（Mono Lua 5.5/5.3/5.1 与真实 IL2CPP Player）实测 `LoadString<Func<int>>("return nil")()` 均返回 `0`。
- <a id="bug-b347849bb2af"></a>**R4-A-M3 ✅**：[XLuaCompatLib.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L97-L108) · [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1619-L1662) — （1）`XLuaImportGenericType` 补齐拒绝 `void` / `is_byref_like` / 开放泛型定义实参；（2）`fastStructCtorSig` 改用已构建的 `uniqueCtorMethod` / `ctorGroups->smallArgCountMethodGroups[arity]` 确认目标参数个数下仅存在唯一全 `float` 构造器，避免绕过含可选默认参数或 `params` 的重载。
- <a id="bug-71e9f56bde19"></a>**R4-A-M4 ✅**：[zlua_jit.h](ZLua~/zlua-vm/jit/zlua_jit.h#L55) · [lfunc.cpp](ZLua~/zlua-vm/lfunc.cpp#L120-L125) · [zlua_jit_ir.h](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L40-L60) · [zlua_jit.cpp](ZLua~/zlua-vm/jit/zlua_jit.cpp#L60-L435) — `zlua_jit_free_proto` 传入 `lua_State* L` 并在 `CodePool` 实现块级分配记录、最佳适配空闲块列表、空闲 slab 重置、`zlua_in_jit_loop > 0` 延迟释放队列以及 Apple Silicon `MAP_JIT` 同构复用；热更新反复加载释放 15,000+ 函数仍稳定命中 JIT 不再耗尽 4 MiB 代码池。
- <a id="bug-1b0ae6400dc2"></a>**R4-A-M5 ✅**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua#L22-L38) — Lua 5.1 `pairs` 兼容层在 `debug.getmetatable` 可用时始终直接读取真实元表，消除表类型 `__metatable` 保护标记上的伪 `__pairs` 干扰。
- <a id="bug-633cf7c7f58d"></a>**R4-A-M6 ✅**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua#L339-L438) · [BuiltinScripts.inc](ZLua~/zlua-runtime/generated/BuiltinScripts.inc) — `__zlua_xlua_enumerable_pairs` 区分字典（`IDictionary` / `IDictionary<,>` / `IReadOnlyDictionary<,>`）与序列（如 `List<KeyValuePair<string,int>>`），序列按 `(idx, current)` 迭代且字典路径额外防范 `kvKey == nil`，避免首项空键将泛型 `for` 提前终止，并同步字节级重生成 `BuiltinScripts.inc`。
- <a id="bug-ce6471bf5acc"></a>**R4-A-M7 ✅**：[StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L50-L145) · [DelegateBridgeCodgen.cs](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L255-L265) — 内联向量白名单改为从权威程序集（`UnityEngine.CoreModule`/`UnityEngine`、`System.Numerics*`/`mscorlib`/`System.Private.CoreLib`/`netstandard`、`Unity.Mathematics`）解析并缓存 `Il2CppClass*` 指针做严格身份比对（并在 `ShutdownState` 清理），`DelegateBridgeCodgen.cs` 同步校验程序集名，杜绝其他程序集同名结构体被误内联。

---

### Part B：ZLua 原生核心问题清单（7 项，全部已修复 ✅）

#### R4-B-Critical（2 项 ✅）

1. <a id="bug-6688f32e5cee"></a>**R4-B-C1 ✅ · `TypeRegistryArray.cpp` `ArrayInstanceLen` 与 `GetArrayThis` 缺失运行期 `IL2CPP_CLASS_IS_ARRAY(obj->klass)` 校验（Release 构建任意内存读写）**
   - **位置**：[TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L46-L59) · [TypeRegistryArray.cpp](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L254-L262)
   - **根因**：`ArrayInstanceLen` 仅依赖 Release 编为空的 `IL2CPP_ASSERT`，`GetArrayThis` 直接强转 `(Il2CppArray*)`，向 `arr.get`/`arr.set`/`__len` 传入非数组托管对象会越界解释对象字段。
   - **已落地修复**：在 `ArrayInstanceLen` 与 `GetArrayThis` 均加入运行期 `obj == nullptr || !IL2CPP_CLASS_IS_ARRAY(obj->klass)` 检查并抛出 `LuaException`。

2. <a id="bug-24340238ba4d"></a>**R4-B-C2 ✅ · IL2CPP `InstanceTarget.cpp` 与 Mono `StructMarshal.cs`/`InstanceTarget.cs` 对外部短 full userdata 缺失或倒置长度校验（堆越界读）**
   - **位置**：[InstanceTarget.cpp](ZLua~/zlua-runtime/mt/InstanceTarget.cpp#L42-L160) · [StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs#L76-L95) · [InstanceTarget.cs](Runtime/Mono/Mt/InstanceTarget.cs#L47-L80)
   - **根因**：IL2CPP `InstanceTarget.cpp` 先读魔数字段再比较 `len >= sizeof(...)`；Mono `StructMarshal.GetByValHeader` 与 `InstanceTarget.PeekKind` 未调用 `LuaDll.lua_rawlen` 校验即解引用头与 `TypeHandle`。
   - **已落地修复**：IL2CPP 将 `len >= sizeof(...)` 统一前置至 `header->IsByVal()`/`IsByObj()` 之前；Mono 在解引用前先校验 `LuaDll.lua_rawlen(L, index)` 不小于对应头部尺寸。

#### R4-B-High（3 项 ✅）

| 编号 | 问题摘要 | 关键位置 | 根因与已落地修复 |
| :--- | :--- | :--- | :--- |
| <a id="bug-4216cce07e28"></a>**R4-B-H1 ✅** | IL2CPP `DelegateMarshal::Push` 与 Mono `DynamicBridgeFactory.TryGetLuaMethod` 误将多播委托解包为单个 `LuaMethod`，丢失其余订阅者 | [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L401-L430) · [DynamicBridgeFactory.cs](Runtime/Mono/DelegateImpl/DynamicBridgeFactory.cs#L72-L88) | 多播委托的 `Target` 指向末尾订阅者，仅判断 `Target is LuaMethod` 会丢弃前置订阅者。已改为仅当单播（IL2CPP：`delegates == nullptr \|\| max_length <= 1`；Mono：`GetInvocationList().Length <= 1`）时才解包为 `LuaMethod`。 第四轮补证：五版 Mono 与 Lua 5.5 Win64 IL2CPP 上，C# 直接调用和回传 Lua 调用都依次执行 a、b 并返回末项 14，原项维持通过。[多播回归](CODEX-REIVEW/2026-12-11-四轮审核2-委托桥.md) |
| <a id="bug-4441a253eaca"></a>**R4-B-H2 ✅** | IL2CPP 与 Mono 委托创建失败触发 `LuaMethod` 终结器双重 `luaL_unref`（另附 Mono `GetFunction` 句柄泄漏） | [DelegateMarshal.cpp](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L440-L470) · [LuaMethod.cs](Runtime/Mono/Lvm/LuaMethod.cs#L52-L75) · [LuaDelegateBinder.cs](Runtime/Mono/DelegateImpl/LuaDelegateBinder.cs#L30-L65) · [LuaMonoAppDomain.cs](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L250-L266) | IL2CPP 改为构造前先置 `target->disposed = 1`，待 `ConstructDelegate`/`ConstructClosedDelegate` 成功后才置 `0`；Mono 为 `LuaMethod` 新增 `SuppressUnrefOnInitFailure()` 在 `CreateDelegate` 异常路径解除终结器，并在 `LuaMonoAppDomain.GetFunction` 失败路径补齐 `luaL_unref(ownedRef)`。 |
| <a id="bug-eb41beca3a0f"></a>**R4-B-H3 ✅** | Mono `LuaEnv.GetOrCreateModuleFunctionRef` 无保护 `lua_getfield` + Pre-5.3 `LuaDll.lua_isinteger` 将 `±Inf`/`1e30` 误判为整数 | [LuaEnv.cs](Runtime/Mono/Lvm/LuaEnv.cs#L240-L335) · [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs#L914-L936) | （1）无元表模块改走 `lua_rawget`，有元表模块改经受 `lua_pcall` + `EnterManagedPcall` 保护的辅助闭包读取并转为 `LuaScriptException`；（2）Pre-5.3 `LuaDll.lua_isinteger` 补齐 `IsNaN`/`IsInfinity`、`[-2^63, 2^63)` 范围及 `Math.Truncate(n) == n` 校验。 |

#### R4-B-Medium（2 项 ✅）

- <a id="bug-5cafc1d7ccf1"></a>**R4-B-M1 ✅**：[MethodBridge.cpp](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L190-L245) — `DefaultInvokeLuaMethod<true/false>` 推送返回值与全部 `out` 参数前汇总总推送槽数并调用 `lua_checkstack(L, totalPushSlots + 2)`，溢出时安全抛出 `LuaException`。
- <a id="bug-623ed5418ca0"></a>**R4-B-M2 ✅**：[StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L510-L530) · [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L330-L435) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs#L168-L176) — （1）IL2CPP `StructMarshal::PopValue` 与 `Lua2CSMarshalUnityVector2/3/4` 补齐对类型匹配的装箱 `ByObj` 结构体拆箱（含托管引用写屏障），与重载决议完全一致；（2）Mono `InterpretedMethodInvoker.CanBind` 显式拒绝 `mi.ReturnType.IsByRef`。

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

1. <a id="bug-3de740a31a59"></a>**R3-A-C1 · 内联 `ZVEC` setter/indexer 回调后读取 `L->top` 之上的死槽（GC UAF / 覆写）+ 闭合上值写回静默丢失**
   - **位置**：[zlua_fastmt.cpp:1114-1215, 1312-1335, 1412-1454](ZLua~/zlua-vm/zlua_fastmt.cpp#L1114-L1215)
   - **根因**：`zlua_vm_call_setter` 与 `zlua_vm_call_indexer_set` 压入内联 `ZVEC` 调用 `luaD_call(L, func, 0)` 后，`luaD_poscall` 已将 `L->top` 回退至 `restorestack(L, funcOff)`，随后读取 `restorestack(L, funcOff) + 1`（`L->top` 之上未锚定死槽）易遭 GC/钩子/缩栈清扫；且仅在 `obj` 位于栈上时写回，闭合上值修改静默丢失。
   - **修复**：新增 `zlua_find_zvec_target`（识别栈槽、Lua 闭包开/闭上值、C 闭包上值）、`zlua_prebox_zvec_at_slot`（在 `luaD_call` 前把 `ZVEC` 预装箱至严格位于 `func` 之下的锚定槽 `baseSlot+0`）与 `zlua_writeback_zvec_from_slot`（调用返回后按目标模式安全写回），覆盖 `zlua_vm_call_setter` 与 `zlua_vm_call_indexer_set`（含快速索引器路径）。

2. <a id="bug-efc3e0d142bf"></a>**R3-A-C2 · 伪造 0 字节 userdata 堆越界读 + IC/JIT 漏验 `IsByObj()` 魔数 + 复用过期 `ZLuaICSlot` 残留旧 `ptrF`**
   - **位置**：[zlua_fastmt.cpp:1066-1111](ZLua~/zlua-vm/zlua_fastmt.cpp#L1066-L1111) · [lvm.cpp:44-67, 253-354, 476-633](ZLua~/zlua-vm/lvm.cpp#L44-L67) · [zlua_jit.cpp:544-565](ZLua~/zlua-vm/jit/zlua_jit.cpp#L544-L565) · [zlua_jit_x64.cpp:436-455](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L436-L455) · [zlua_jit_arm64.cpp:525-545](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L525-L545) · [FastMetatable.cpp:1854, 2040, 2124](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1854) · [LuaEnv.cpp:209-219](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L209-L219)
   - **根因**：`zlua_vm_call_getter/setter` 与 `zlua_vm_array_get/set` 未校验 `u->len` 与 header 魔数即传给 `zlua_fast_*`；`zlua_ic_try_*` 及 JIT 守卫未验证 `{1/2, 'Z', 'L'}` 魔数；`zlua_rt_populate_*_ic` 复用过期 `ZLuaICSlot` 未清零旧字段。
   - **修复**：新增 `zlua_validated_udata_ptr` / `zlua_validated_byobj_ptr` / `zlua_ic_is_byobj` / `zlua_ic_is_byval` 严格校验长度与 `{1/2, 'Z', 'L'}` 魔数；在 x64（`and ecx, 0x00FFFFFF; cmp ecx, 0x004C5A01`）与 ARM64（`UBFM W10, W10, #0, #23`）JIT `GuardAndLoadObjFromTv` 中同步补齐魔数+长度守卫；在 `LuaEnv.cpp` 增加 5 项 `static_assert` 锁定二进制布局；全部 IC 填充入口先执行 `memset(ic, 0, sizeof(*ic))` / `*outSlot = {}`。

3. <a id="bug-cc30298279b8"></a>**R3-A-C3 · JIT `CommitCode` 整页 `RX↔RW` 翻转遇 C# 重入编译致 DEP/NX 崩溃 + macOS Apple Silicon 全局 `MAP_JIT` 池无锁数据竞争**
   - **位置**：[zlua_jit.cpp:74-185, 1945-1960, 2005-2025](ZLua~/zlua-vm/jit/zlua_jit.cpp#L74-L185)
   - **根因**：Windows / Linux / Android / macOS Intel 上 `CommitCode` 将活跃代码页翻回 `RW` 写入再翻回 `RX`，当外层 JIT 循环重入 Lua 触发新编译时翻页导致活跃帧 DEP/NX 崩溃；macOS Apple Silicon 全局 `g_macosJitArena*` 静态变量无互斥保护。
   - **修复**：为 macOS Apple Silicon `g_macosJitArena*` 增设 `pthread_mutex_t g_macosJitMutex` 与 RAII `MacosJitLock`；在非 Apple Silicon 目标上，当 `G(L)->zlua_in_jit_loop > 0` 时延迟循环及 DirectC 编译，杜绝在活跃 JIT 调用栈存在期间对可执行页做 `RX→RW` 翻转。

4. <a id="bug-569533f79230"></a>**R3-A-C4 · 循环中段 Deopt 读取未物化 `RS_IMM_*` 临时寄存器（读出 `nil`/旧值）+ `OP_MOVE` `originPc` 覆盖绕过预调用回写校验**
   - **位置**：[zlua_jit.cpp:690-775, 1020-1068, 1233-1388, 1650-1695](ZLua~/zlua-vm/jit/zlua_jit.cpp#L690-L775)
   - **根因**：`OP_GETTABLE`/`OP_SETTABLE`/`OP_SETTABUP` 在同指令 Deopt 时漏检 `key`/`val` 是否为未物化临时寄存器；`OP_MOVE` 覆写目标 `originPc` 为自身 `pc`，绕过 `OP_CALL` 预调用重放校验；且预调用重放区间 `[restartPc..pc-1]` 若覆写预重启活跃寄存器或依赖未物化临时值会读到旧值。
   - **修复**：新增 `IsRegMaterializedForDeopt(rk)` 覆盖所有可能同指令 Deopt 的 `OP_GETTABUP`/`OP_GETTABLE`/`OP_SETTABUP`/`OP_SETTABLE` 操作数；`OP_MOVE` 拷贝未物化源时保留 `src.originPc`；新增逐 PC `pcMinUnmatDep`/`pcPreLiveMask`/`pcWriteMask` 跟踪，在 `OP_CALL` 预调用重放不安全时拒绝编译回退解释器。

#### R3-A-High（8 项）

| 编号 | 问题摘要 | 关键位置 | 修复说明 |
| :--- | :--- | :--- | :--- |
| <a id="bug-afaab47c9ecf"></a>**R3-A-H1** | 密封元表 / IC / JIT 失效多处旁路（直接改元表不解封、`OP_CALL` 漏检元表、`OP_SELF`/静态方法覆盖已有键漏失效、JIT 缺运行期 `shape_ver` 守卫） | [zlua_fastmt.cpp:250-285](ZLua~/zlua-vm/zlua_fastmt.cpp#L250-L285) · [lapi.cpp:855-915](ZLua~/zlua-vm/lapi.cpp#L855-L915) · [lvm.h:43-58](ZLua~/zlua-vm/lvm.h#L43-L58) · [lvm.cpp:268-370, 550-586, 2245-2285](ZLua~/zlua-vm/lvm.cpp#L268-L370) · [zlua_jit_ir.h:113](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L113) · [zlua_jit.cpp:595-610, 1203-1281, 1425-1445](ZLua~/zlua-vm/jit/zlua_jit.cpp#L595-L610) · [zlua_jit_x64.cpp:542-555](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L542-L555) · [zlua_jit_arm64.cpp:635-652](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L635-L652) · [TypeRegistryCommon.cpp:470-495](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L470-L495) | 新增 `zlua_on_table_mutated`/`zlua_check_table_mutated` 接入 `luaV_fastset`/`luaV_finishset`/`lua_rawset*`/`zlua_fast_tbl_set_*`：写入密封元表自动反密封（清 `zlua_vtypes[i].flags` + 递增 `zlua_ic_epoch`）；`zlua_mt_seal_kind` 将 `__index`/`__newindex` 标记 `zlua_ic_cached \|= 6`（任何后封写入同步递增 `zlua_shape_ver` 与 `zlua_ic_epoch`）；`OP_CALL` 绑定 `h->metatable` 并设 `mt->zlua_ic_cached \|= 4`；委托元表 `__call`/`__add`/`__sub` 移至密封之前；JIT 新增 `GuardKind::JG_TABLE_SHAPE`（x64 + ARM64 双端实现），覆盖 `STATIC_FIELD`/`STATIC_METHOD`/`OP_SELF`。 |
| <a id="bug-66302f4c53aa"></a>**R3-A-H2** | Unity 6000.5.0+ 硬编译失败：4 处直调 `il2cpp::vm::Object::Unbox` 未走 `ZLuaObjectUnbox` | [PrimitiveMarshal.cpp:52, 102](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp#L52) · [XLuaCompatLib.cpp:792, 794](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L792) | 4 处全部替换为 `ZLuaObjectUnbox(...)`，兼容 Unity 2022.3 / 6000.0 / 6000.5+。 |
| <a id="bug-45a8ffbb9912"></a>**R3-A-H3** | `zlua_fastmt.cpp` 4 个 VM 回调辅助缺少 `luaD_checkstack` | [zlua_fastmt.cpp:1267, 1313, 1337, 1362, 1396, 1417, 1463](ZLua~/zlua-vm/zlua_fastmt.cpp#L1267) | 为 `zlua_vm_call_getter`（`+2`）、`setter`（`+3`/`+4`）、`indexer_get`（`+3`）、`indexer_set`（`+4`/`+5`）全部补齐 `luaD_checkstack` 及锚定槽，避免压栈越界与跨 GC 悬垂。 |
| <a id="bug-a023b1513d7e"></a>**R3-A-H4** | `zlua_box_zvec_to_udata` 对伪索引（`lua_upvalueindex`）误用 `savestack/restorestack` 且缺 GC 写屏障 | [zlua_fastmt.cpp:186-222](ZLua~/zlua-vm/zlua_fastmt.cpp#L186-L222) | 判定 `onStack = (o >= L->stack && o < L->stack_last)`：非栈上伪索引跳过 `savestack`/`restorestack` 直接写回，并在 `luaC_checkGC(L)` 前对 `clCvalue(L->ci->func)` 发射 `luaC_objbarrier`。 |
| <a id="bug-0783d10e0db8"></a>**R3-A-H5** | 8 个快速表写入函数与 `lua_setlocal` 在 JIT 循环内未递增 `zlua_ic_epoch` + `zlua_fast_intern_shortstr` 无 `pcall` 保护 | [zlua_fastmt.cpp:470-759](ZLua~/zlua-vm/zlua_fastmt.cpp#L470-L759) · [ldebug.cpp:195-212](ZLua~/zlua-vm/ldebug.cpp#L195-L212) | 全部 8 个 `zlua_fast_tbl_set_*(_ts)` 统一经 `zlua_fast_tbl_post_write` 触发 `zlua_on_table_mutated` 并在 `zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`lua_setlocal` 在 `zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`zlua_fast_intern_shortstr` 经 `luaD_rawrunprotected` 保护并在失败时恢复 `L->top` 返回 `NULL`。 |
| <a id="bug-69ea8449b382"></a>**R3-A-H6** | 双后端 `FunctionCall` 超 ~18 参数缺 `lua_checkstack` + `TableTryGet*` 异常泄漏栈槽 | [XLuaCompatInternalCalls.cpp:816-1117, 1661-1695](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1661-L1695) · [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs) · [XLuaCompatRuntimeMono.cs:378-555, 660-720, 1031-1075](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1031-L1075) | Mono `LuaDll` 补充 `lua_checkstack` P/Invoke；双后端 `FunctionCall` 推参前执行 `lua_checkstack(L, nArgs + 4)`；IL2CPP 全部 5 个 `TableTryGet*ByStringInternal` 与 Mono `TableTryGet*` 统一补齐 `lua_checkstack` 与 `LuaStackGuard` / `try-finally lua_settop`。 |
| <a id="bug-52cb1b3debf9"></a>**R3-A-H7** | `ObjectRegistry::OnReleaseObjectUserData` 每次正常 GC 无条件失效全部 IC 致 4 MiB `CodePool` 耗尽 | [zlua_ic.h:121](ZLua~/zlua-vm/zlua_ic.h#L121) · [zlua_fastmt.cpp:64-68](ZLua~/zlua-vm/zlua_fastmt.cpp#L64-L68) · [ObjectRegistry.cpp:453-456](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L453-L456) | 新增 `zlua_ic_invalidate_if_in_jit(L)`，仅在 `G(L)->zlua_in_jit_loop > 0` 时递增 `zlua_ic_epoch`；`OnReleaseObjectUserData` 改调该函数消除常规 GC 抖动，显式 `ReleaseObject` 保留全量失效。 |
| <a id="bug-2ffe3ce3534c"></a>**R3-A-H8** | `ObjectMarshal::Pop` 三处创建 `XLua` 包装对象无异常回滚致泄漏注册表引用 | [ObjectMarshal.cpp:209-225, 260-278, 330-348](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L209-L225) | 为 `CreateXLuaUserData`、`CreateXLuaFunction`、`CreateXLuaTable` 全部补充 `try/catch` 与 `res == nullptr` 检查，失败时自动 `luaL_unref`。 |

#### R3-A-Medium（4 项）

- <a id="bug-b099794af571"></a>**R3-A-M1（已修复）**：[DelegateBridgeCodgen.cs:505-590](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L505-L590) 在 `!ctx->allDefaultMarshal` 时累加多槽参数 `_extraPushSlots` 并动态执行 `lua_checkstack`，并在 `LuaUtil::PCall` 前当 `_nrets > 1` 时补充 `lua_checkstack(L, _nrets + 2)`。
- <a id="bug-2e04e1c89cd7"></a>**R3-A-M2（已修复）**：[zlua_jit.cpp:1905-1935](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1905-L1935) 用 RAII `JitLoopExecGuard` 托管 `zlua_fast_enter_frame`/`leave_frame` 与 `zlua_in_jit_loop++`/`--`；[FastMetatable.cpp:539, 600, 828-835](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L539) 将全部 3 处 `zlua_fast_leave_frame` 提前至 `LuaException::CallLuaError` 之前。
- <a id="bug-5a1d19f9feb4"></a>**R3-A-M3（已修复）**：
  1. [XLuaEnv.cs:49-85](Runtime/Common/XLuaCompat/XLuaEnv.cs#L49-L85)：构造器增加 `try/catch` 回滚 `s_anyOwnsRuntimeLifecycle` 与已注册的 `_moduleLoaderDelegate`。
  2. [XLuaTable.cs:224-295](Runtime/Common/XLuaCompat/XLuaTable.cs#L224-L295)：为 `ForEach`、`Length`、`GetKeys`、`GetKeys<T>`、`SetMetaTable`、`CastToType` 全部包裹 `WrapLuaException`。
  3. [ObjectRegistry.cs:367-385](Runtime/Mono/Marshaling/ObjectRegistry.cs#L367-L385)：Mono `CastInPlace` 改为先 `AttachObjectMetatable` 再更新缓存与 `ViewType`。
  4. [PrimitiveMarshal.cs:389-400](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L389-L400)：Mono `PopString` 对齐 IL2CPP，支持解包普通 `ByObj` `System.String` userdata。
- <a id="bug-c15dcab12596"></a>**R3-A-M4（已修复）**：[XLuaCompatLib.cpp:880-895](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L880-L895) 与 [xluacompat.lua:575-650](ZLua~/lualib/xluacompat.lua#L575-L650) 新增 `__zlua_xlua_is_fast_getter` 并重写 `xlua.util.state`，直接调用底层函数/getter/setter/indexer 而不再在 C# 调用期间切换 `obj` 元表（已重新生成 `BuiltinScripts.inc`）；[lvm.cpp:352-370](ZLua~/zlua-vm/lvm.cpp#L352-L370) 为 `zlua_ic_try_get` 补齐 `ZLUA_IC_OBJ_METHOD` 命中处理及 `!ttisnil(sv)` 防护。

---

### Part B：ZLua 原生核心问题清单（8 项 — 8 / 8 ✅ 已修复）

#### R3-B-Critical（1 项）

1. <a id="bug-cfd1e32e7dd9"></a>**R3-B-C1 · `StructRegistry::OnReleaseByValUserData` 无异常边界且未校验 userdata，抛 C++ 异常穿透 C Lua 帧致 `std::terminate()`**
   - **位置**：[StructRegistry.cpp:152-164](ZLua~/zlua-runtime/marshal/StructRegistry.cpp#L152-L164)
   - **根因**：`OnReleaseByValUserData` 未设 `ZLUA_TRY_BEGIN/END` 且直接调 `GetByValHeaderUnchecked`，在显式调用 `getmetatable(s).__gc(nil)` 或非 ByVal 值时抛 C++ 异常穿透 C 帧触发 `std::terminate()`。
   - **修复**：改用安全判空的 `StructMarshal::GetByValHeader(L, 1)`（为空直接 `return 0`）并包裹 `ZLUA_TRY_BEGIN()` / `ZLUA_TRY_END(L)`。

#### R3-B-High（3 项）

| 编号 | 模块 | 问题摘要 | 关键位置 | 修复说明 |
| :--- | :---: | :--- | :--- | :--- |
| <a id="bug-6dabbce1ccd7"></a>**R3-B-H1** | IL2CPP | FGS 引用类型属性配置 `LuaMarshalType::OpaqueValue` 传出悬空栈地址 `&ret`（Stack UAR）或抛错 | [PropertyBridgeTemplates.h:326-365](ZLua~/zlua-runtime/bridge/PropertyBridgeTemplates.h#L326-L365) | 在 `PropertyInstanceGetterInvokerRefLike` 与 `PropertyStaticGetterInvokerRefLike` 中增加 `LuaMarshalType::OpaqueValue` 分支，对齐 `PropPushConfiguredReference` 改调 `TypedMarshal::PushByType(L, &ret, ctx->meta->type)`。 |
| <a id="bug-ed93e5a86e83"></a>**R3-B-H2** | Lua 补丁 | 全部 16 份上游 Lua 5.1–5.5 补丁存在 `savedKey` 跨 GC 堆 UAF + `zlua_vm_call_getter/setter` 缺栈检查 | 全部 16 份 `ZLua~/patches/lua/lua-5.*/*.patch` | 全部 16 份补丁（5.1.0/5.1.2、5.2.0–5.2.4、5.3.0–5.3.3、5.4.0–5.4.7、5.5.0）统一将错误路径中的 `key` 锚定在 Lua 栈（跨 `idx_tm` 与 `luaS_newliteral("__zlua_typename")`），并在 `zlua_vm_call_getter`/`setter` 补齐 `luaD_checkstack` 与压栈前副本保存；`5.3.3.patch` 同步加固 `indexer_get/set` 锚定与 `zlua_validated_*_ptr` 校验，全部 22 份补丁通过统一 diff 校验。 |
| <a id="bug-565b247edf75"></a>**R3-B-H3** | Mono | `ObjectRegistry` 7 处 `unsafe` 路径解引用 `(ZLuaObjectUserData*)lua_touserdata` 前未校验 `lua_rawlen` | [ObjectRegistry.cs:273-485](Runtime/Mono/Marshaling/ObjectRegistry.cs#L273-L485) | 全部 7 处 `unsafe` 解引用前统一增加 `(ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData)` 边界校验，经 0 B / 4 B 外部短 full userdata 5 版本实测拦截。 |

#### R3-B-Medium（4 项）

- <a id="bug-437bac9cf823"></a>**R3-B-M1（已修复）**：[LuaEnv.cpp:303-325](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L303-L325) 与 [LuaEnv.cs:306-330](Runtime/Mono/Lvm/LuaEnv.cs#L306-L330) 双端 `ProcessPendingRefReleases` 改为在锁内将待释放列表 `swap`/拷贝至局部缓冲并立即清空成员队列，释放锁后再逐个 `luaL_unref`，消除异常导致的二次 `unref` 与持锁回调风险。
- <a id="bug-44b35205bef8"></a>**R3-B-M2（已修复）**：[LuaUtil.cpp:48-68](ZLua~/zlua-runtime/utils/LuaUtil.cpp#L48-L68) `IsStrictLuaInteger` 改为先校验 `lua_type == LUA_TNUMBER`、再验 `std::isfinite` 及 `[min, max]` 整型边界（杜绝数字字符串误过与 `Inf`/溢出强转 UB）；[ZLuaLib.cpp:276-285, 320-335](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L276-L285) `ZLuaMakeMdArrayType` 在截断 `int` 前校验 64 位 `rankVal` 范围，`ZLuaNewSzArrayBySzArrayType` 严格要求 `byval_arg.type == IL2CPP_TYPE_SZARRAY`。
- <a id="bug-510a9523f7f8"></a>**R3-B-M3（已修复）**：[MethodBridgeCodegen.cs:143-158](Editor/CppCodeGen/MethodBridgeCodegen.cs#L143-L158) 将 `UsesCompositeMarshal || UsesUnsupportedReturnStub` 过滤提前至 `uniqueStubNames.Add(binding.stubName)` 之前，避免跳过的方法压制同签名正常方法的 AOT 桩生成。
- <a id="bug-32f9d8d1744f"></a>**R3-B-M4（已修复）**：[MetadataUtil.cpp:1642-1654](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1642-L1654) `IsByRefLikeClass` 入口直接检查 `if (klass->is_byref_like) return true;`，完整拦截所有自定义 `ref struct`。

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

1. <a id="bug-616eb2caa8f6"></a>**R2-A-C1 · 循环 JIT 在检查容量前越界写入 `vregIsLuaReg[24]`**
   - 位置：[zlua_jit.cpp:639](ZLua~/zlua-vm/jit/zlua_jit.cpp#L639) · [zlua_jit_ir.h:179](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L179)
   - 根因：`LoopBuilder::Build` 在校验 `maxLuaReg <= kMaxVRegs (24)` 前即按 `p->maxstacksize` 写入 `ir->vregIsLuaReg[r]`，局部变量较多的普通 Lua 函数在回退前即栈越界写。
   - 修复：在任何按 `maxLuaReg` 写数组前先校验 `if (p->maxstacksize > kMaxVRegs) return false;`。

2. <a id="bug-7740cfaae73b"></a>**R2-A-C2 · x86-64 `JOP_ADD_ZVEC3` 在 `v = v + v`（`dx == ax == bx`）时误发 `subps` 归零**
   - 位置：[zlua_jit_x64.cpp:760-780](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L760-L780)
   - 根因：同寄存器自加同时跳过 `dx != ax && dx == bx` 与 `dx != bx`，落入 `else` 分支无条件发射 `subps`，计算 `v - v = (0,0,0)`（Win64 与 SysV 均受影响）。
   - 修复：对 `JOP_ADD_ZVEC3` 改为 `if (dx == bx)` 直接 `addps(dx, ax)`，并在 `else` 中显式按 `op.op` 区分 `addps`/`subps`。

3. <a id="bug-521b01d65511"></a>**R2-A-C3 · Win64 `EmitDirectCX64Bytes` 临时寄存器 `R10`/`R11` 覆盖活跃虚拟寄存器 `kMap[5..6]`**
   - 位置：[zlua_jit_x64.cpp:1372-1424](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L1372-L1424)
   - 根因：Win64 将 7 个易失寄存器全数映射到 `kMap[0..6]`（含 `R10`/`R11`），而乘法常量/大立即数/`DC_SUB_I64` 又直接借用 `R11`/`R10`，导致局部值被覆盖（`20 → 18`）及 `r6 = a - r6` 自清零。
   - 修复：Win64 映射收紧为 5 槽 `{ RCX, RDX, RAX, R8, R9 }`（`numRegs <= 5`），永久保留 `R10`/`R11` 为独立暂存寄存器。

4. <a id="bug-640d3cfe04d6"></a>**R2-A-C4 · `OP_MOVE` 循环临时寄存器别名复用及外层局部变量赋值丢失**
   - 位置：[zlua_jit.cpp:722-732, 795-836](ZLua~/zlua-vm/jit/zlua_jit.cpp#L722-L732)
   - 根因：`OP_MOVE` 对循环临时变量直接做 `regs[a] = src` 别名复用而不发拷贝，源变量随后被修改时读到新值（`4950 → 4987`、两变量交换错误）；向 `< forBaseReg` 外层局部变量赋常量/上值也未生成 IR 与更新 `vreg[a]`。
   - 修复：对 `OP_MOVE` 始终发射独立 `JOP_MOVE_*` / 物化立即数指令；对无法物化回外层局部变量的 `RS_CONST_*`/`JV_PTR` 等写操作拒绝编译回退解释器。

5. <a id="bug-2ebd2ebbd0a6"></a>**R2-A-C5 · `JG_REG_F64` 无条件接受整数并强转 `double`，破坏 Lua 5.3 64 位整数类型与精度**
   - 位置：[zlua_jit.cpp:349-362](ZLua~/zlua-vm/jit/zlua_jit.cpp#L349-L362) · [zlua_jit_x64.cpp:547-563](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L547-L563) · [zlua_jit_arm64.cpp:635-653](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L635-L653)
   - 根因：浮点预热后编译的 `JG_REG_F64` 入口接受 `LUA_TNUMINT` 并直接转 `double`，再次传入 `9007199254740993` 连加 10 次从整数 `9007199254741003` 错变成浮点 `9007199254740992`。
   - 修复：`JG_REG_F64` 仅对明确存在浮点运算写入的累加器允许 `INT` 入口强转，或默认严格守卫 `LUA_TNUMFLT`（类型不匹配时回退解释器）。

6. <a id="bug-33d7bb0d1b71"></a>**R2-A-C6 · `HoistUpvalObj`/`upvalTblGuarded` 复用漏验 `expectedMt`/`Table*` + `upvalTblGuarded[64]` 越界读写**
   - 位置：[zlua_jit.cpp:274, 414-420, 822-894](ZLua~/zlua-vm/jit/zlua_jit.cpp#L414-L420)
   - 根因：复用已提升上值槽时未核对新旧 `expectedMt`/`Table*`，且 `OP_GETTABUP` 未检查 `uvIdx < 64 && uvIdx < cl->p->sizeupvalues`，可致托管堆越界写/类型混淆与栈越界。
   - 修复：记录 `upvalObjMt[64]` 与 `upvalTblPtr[64]` 并在复用时严格比对；入口增加 `uvIdx` 边界检查。

7. <a id="bug-4bd499bfc4a1"></a>**R2-A-C7 · `LoopBuilder::Build` 编译期未检 `zlua_shape_ver` 直接解引用已释放 `ic->ptrB`（Heap UAF）**
   - 位置：[zlua_jit.cpp:845-848, 920-923](ZLua~/zlua-vm/jit/zlua_jit.cpp#L845-L848)
   - 根因：Lua 表 `rehash` 释放旧 `Node[]` 仅递增 `zlua_shape_ver`（不递增 `zlua_ic_epoch`），JIT 编译期只检 `epoch` 即解引用 `ic->ptrB`。
   - 修复：解引用 `ic->ptrB` 前严格校验 `ic->ptrA != NULL && ((const Table*)ic->ptrA)->zlua_shape_ver == ic->u32A`（并校验上值表指针一致）。

8. <a id="bug-77af2df0292c"></a>**R2-A-C8 · `deoptRestartPc` 错算与未物化寄存器致 Deopt 调 `nil` 崩溃 / 双重副作用**
   - 位置：[zlua_jit.cpp:393, 722-732, 1029-1034, 1174](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1029-L1034)
   - 根因：外层本地接收者 `originPc == 0` 导致 `OP_SELF`+`OP_CALL` 预调用 Deopt 回跳至 `OP_CALL` 时 `base[a..a+3]` 仍为 `nil`；或回跳跨过已修改累加器/副作用指令造成重复执行；`OP_LOADK`/`OP_MOVE`/`OP_GETUPVAL` 未物化的活临时槽在 Deopt 后为 `nil`。
   - 修复：修正 `originPc` 计算并禁止 `deoptRestartPc` 跨过副作用/已写寄存器；仅当所有跨 Deopt 存活寄存器均可完整回写或由纯重放安全恢复时才允许编译。

9. <a id="bug-8748edfcd926"></a>**R2-A-C9 · JIT 外部 C# 调用缺少 `CallInfo` 栈帧、`catch(...)` 防护与重入 `zlua_ic_epoch` 失效（`std::terminate` / 栈溢出 / 悬空对象 UAF）**
   - 位置：[zlua_jit.cpp:690-698, 1480-1561](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1480-L1561) · [FastMetatable.cpp:1659, 2391-2529](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2391-L2529) · [DelegateMarshal.cpp:90-124](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L90-L124) · [ObjectRegistry.cpp:441-454](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L441-L454)
   - 根因：`UnwrapWeakRefDelegate` 位于 `try/catch` 之外；`zlua_jit_tramp_*` 仅捕 `Il2CppExceptionWrapper&` 漏 `catch(...)`；进入含外调循环未压 `ZLuaFastFrame`/检 `LUA_MINSTACK`；C# 回调重入 Lua 修改上值/表键或释放对象（`OnReleaseObjectUserData`）未递增 `zlua_ic_epoch`。
   - 修复：`UnwrapWeakRefDelegate` 与全部 7 个跳板全量 `try/catch (Il2CppExceptionWrapper&)` + `catch(...)`；在 `global_State` 增 `zlua_in_jit_loop` 计数并在 C# 重入 Lua / `OnReleaseObjectUserData` / userdata `lua_setmetatable` 时递增 `zlua_ic_epoch`；含外调循环在 `zlua_jit_exec_or_compile_loop` 外层压入轻量 `ZLuaFastFrame`。

10. <a id="bug-6ed520e25748"></a>**R2-A-C10 · 虚方法 / 接口 / 事件 / `arg0` / `List<T>` IC 仅守卫 Lua `metatable`（视图类型）而非具体 `Il2CppObject::klass`**
    - 位置：[FastMetatable.cpp:1786-1815, 1899-1902, 2015-2018, 2100-2251](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2100-L2251) · [lvm.cpp:64-169, 284-303, 391-425](ZLua~/zlua-vm/lvm.cpp#L64-L169) · [zlua_jit_x64.cpp:437-448](ZLua~/zlua-vm/jit/zlua_jit_x64.cpp#L437-L448) · [zlua_jit_arm64.cpp:490-503](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L490-L503)
    - 根因：以 `Base`/`IFoo`/`IList`/`System.Object` 视图暴露的不同派生类共享同一 Lua `metatable`，导致虚调用调错子类重写、`arg0` 传错类型或未解包 `RawObject`、`IList` 将非 `List<T>` 对象按 `_items`/`_size` 偏移读写内存。
    - 修复：在 `ZLuaICSlot` 增加精确 `ptrF`（`expectedKlass`），在解释器与 JIT 入口一并校验 `*(void**)obj == expectedKlass`；`List<T>` IC 额外要求 `ud->viewKlass == klass` 并验证 `idx < items->max_length`；`OBJ` 参数 IC 拒绝 `System.Object`/`RawObject` 视图并核验精确 `arg0->klass`。

11. <a id="bug-2a1c66fbb762"></a>**R2-A-C11 · `ZLUA_IC_OBJ_METHOD`/`STATIC_METHOD` 缓存 `mt->zlua_index` 裸 `TValue*` 致 UAF + `OP_CALL` IC 缓存可回收 `CClosure*` 无失效致 ABA 误调**
    - 位置：[FastMetatable.cpp:1864-1871, 1971-1978, 2669-2789](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2669-L2789) · [TypeRegistryCommon.cpp:622-628](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L622-L628) · [lvm.cpp:304-309, 1801-1806, 2130-2144](ZLua~/zlua-vm/lvm.cpp#L2130-L2144) · [lgc.cpp:714-717](ZLua~/zlua-vm/lgc.cpp#L714-L717)
    - 根因：懒解析签名重载或静态嵌套类会 `lua_rawset` 触发 `mt->zlua_index` rehash 释放旧 `Node[]` 而未递增 `zlua_ic_epoch`；`xlua.tofunction` 生成的可回收 `CClosure` 释放后地址复用触发 `OP_CALL` IC 假命中。
    - 修复：`RawSetMethodOnIndexTable`/`RawSetMemberOnTables`/`FastMemberTableIndexMiss` 递增 `zlua_ic_epoch`，同时在方法 IC 中校验 `hvalue(&mt->zlua_index)->zlua_shape_ver`；为 `CClosure` 增加 1 字节 `zlua_ic_cached` 标志，在 `lgc.cpp:freeobj` 释放时递增 `zlua_ic_epoch`。

12. <a id="bug-e73f290c6d7b"></a>**R2-A-C12 · `OP_CALL` IC 填充期间在 Lua 帧无保护创建元表致 `L->stack` 重分配后 `ra`/`args`/`base` 悬空 UAF**
    - 位置：[lvm.cpp:2138-2169](ZLua~/zlua-vm/lvm.cpp#L2138-L2169) · [FastMetatable.cpp:2144-2147, 2238-2248](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2144-L2147)
    - 根因：冷填充期间调用 `GetOrCreateByValMetatableRef`/`EnsureByValMetatableRef` 在无 C `CallInfo` 保护下压栈分配表与触发 GC，可能扩容/缩容释放旧 `L->stack`。
    - 修复：`zlua_rt_populate_call_ic` 严格禁止分配 Lua 栈（改用只读 `TryGetCachedByValMetatableRef`，未就绪时返回 0 留待首次正常调用初始化后再填充），且 `lvm.cpp` 填充后刷新 `base`/`ra`。

13. <a id="bug-7cf80c35c70a"></a>**R2-A-C13 · 64 槽 `TString*` 键缓存双重 UAF（紧急 GC + `__gc` 重入驱逐）与 `Shutdown` 根泄漏**
    - 位置：[zlua_fastmt.cpp:494-509](ZLua~/zlua-vm/zlua_fastmt.cpp#L494-L509) · [XLuaCompatInternalCalls.cpp:734-788](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L734-L788) · [LuaEnv.cpp:224-261](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L224-L261)
    - 根因：`rootTbl` 未预分配数组槽导致 `luaH_setint` 紧急 GC 可清扫未锚定的 `ts`；`luaC_checkGC` 位于写入 `s_tblKeyLuaStrs` 之前，终结器重入覆盖 `rootTbl[slot+1]` 使外层缓存无根 `TString*`；`Shutdown` 未清 `s_tblKeyCsRoots`。
    - 修复：用 `lua_createtable(L, 64, 0)` 预分配数组槽，移除 `zlua_fast_intern_shortstr` 内 `luaC_checkGC`（改为锚定并先提交槽位），在 `LuaEnv::Shutdown()` 中清理全部 64 个托管根。

14. <a id="bug-44bc093965f9"></a>**R2-A-C14 · 内联 `Vec2`/`Vec3` 探测 `ProbeInlineVecFlags` 对 `in Vec3` (`byref`) 运算符崩 SIGSEGV、缺 `Explicit`/`Pack` 校验并在注册期执行用户副作用代码**
    - 位置：[StructMarshal.cpp:60-280](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L60-L280)
    - 根因：未验 `byref == 0`、`IsPublicMethod`、`!EXPLICIT_LAYOUT`、`minimumAlignment == 4 && (packingSize == 0 || packingSize >= 4)`，且对任意用户结构体试探性调用真实构造与运算符。
    - 修复：移除对任意用户结构体的试探性执行，改为严格布局/非-byref/公开方法校验 + 已知纯数学向量白名单（`UnityEngine.Vector2/3`、`System.Numerics.Vector2/3`、`Unity.Mathematics.float2/3`）。

15. <a id="bug-3a73fc8a5756"></a>**R2-A-C15 · `ldo.cpp` 零开销 C++ EH 未用 RAII 恢复 `L->errorJmp` + `lprefix.h` 破坏 macOS/Linux 编译 + `luaconf.h` `loslib_c` 破坏 iOS Lump 编译**
    - 位置：[ldo.cpp:58-64, 139-151, 506-813](ZLua~/zlua-vm/ldo.cpp#L139-L151) · [lprefix.h:14-20](ZLua~/zlua-vm/lprefix.h#L14-L20) · [luaconf.h:804-818](ZLua~/zlua-vm/luaconf.h#L804-L818) · [loslib.cpp:141-150](ZLua~/zlua-vm/loslib.cpp#L141-L150)
    - 根因：非 `lua_longjmp*` C++ 异常穿透 `luaD_rawrunprotected` 留下悬空栈指针 `L->errorJmp`；`lprefix.h` 定义 `_XOPEN_SOURCE 600` 未带 `_DARWIN_C_SOURCE`/`_DEFAULT_SOURCE` 隐藏 `MAP_ANONYMOUS`/`MAP_JIT`/`pthread_jit_write_protect_np`；IL2CPP 字母序 Lump 编译时 `luaconf.h` 守卫锁死致 `loslib.cpp` 直调 iOS 禁用 API `system()`。
    - 修复：`ldo.cpp` 引入 RAII 守卫恢复 `L->errorJmp`/`L->nCcalls`/`L->ci`/`L->errfunc`/`L->nny`；`lprefix.h` 补 `_DARWIN_C_SOURCE`/`_DEFAULT_SOURCE`；在 `loslib.cpp` 直接用 `#if defined(LUA_USE_IOS)` 保护 `os_execute`。

16. <a id="bug-7561cb209425"></a>**R2-A-C16 · `DelegateBridgeCodgen` 与 `MarshalMeta::EnsureInlineVecTagSlow` 忽略 XML `LuaMarshalAs` 规则，在 `UnpackedValues` 返回时截断并破坏 Lua 栈**
    - 位置：[DelegateBridgeCodgen.cs:153-176, 360-528](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L360-L528) · [MarshalMeta.cpp:451-458](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L451-L458)
    - 根因：代码生成仅检查 CLR 特性而忽略 XML `MarshalAs`；`EnsureInlineVecTagSlow` 未检查 `meta->marshalType`，致 `zlua_fast_pcall_prim` 对 `Table`/`UnpackedValues`/`OpaqueValue` 走错封送并在 `c.nresults = 1` 时截断返回值。
    - 修复：`EnsureInlineVecTagSlow` 拒绝非 `Default`/`UserData` 或 `stackSlots != 1`；在 `MethodMarshalCtx` 预计算 `allDefaultMarshal` 门控 `zlua_fast_pcall_prim` 与直推/直弹快路径。

17. <a id="bug-e9064cbc8e0a"></a>**R2-A-C17 · `LuaAppDomain.ActiveDomainId` 跨多 `LuaEnv`/`Reset`/`ShutdownForXLua` `__gc` 重入被毒化 + `Reset` 后 `AddLoader` 失效**
    - 位置：[XLuaBase.cs:24-33, 50-93](Runtime/Common/XLuaCompat/XLuaBase.cs#L24-L33) · [XLuaEnv.cs:48-78, 308-344](Runtime/Common/XLuaCompat/XLuaEnv.cs#L48-L78) · [LuaIl2CppAppDomain.cs:264-268](Runtime/Il2Cpp/LuaIl2CppAppDomain.cs#L264-L268)
    - 根因：`LuaBase` 构造覆盖 `ActiveDomainId`、`OnDomainReset` 仅更新单个 `s_activeEnv` 且未重新挂回 `_moduleLoaderDelegate`（致 `Reset` 后 `AddLoader` 注册模块无法 `require`）、`ShutdownForXLua` 在 `lua_close` 前清零 `ActiveDomainId` 易被 `__gc` 复活、多 `LuaEnv` 销毁撕裂共享 `lua_State` 与加载器链。
    - 修复：移除 `LuaBase` 构造对 `ActiveDomainId` 的写入并改用 `Interlocked.Exchange` 防并发双重释放；`ShutdownForXLua` 在 `finally` 中于 `lua_close` 后清零 `ActiveDomainId`；维护活跃 `LuaEnv` 列表使 `OnDomainReset` 同步刷新全部实例并重挂自定义加载器链、仅最后一个活跃宿主销毁时关闭底层状态。

#### R2-A-High（13 项）

| 编号 | 问题摘要 | 关键位置 | 修复方案 |
| :--- | :--- | :--- | :--- |
| <a id="bug-0f1c868f7ae9"></a>**R2-A-H1** | 切换 `enableNativeJit`/`enableInlineMathStructs` 后 `zlua_vm_config.h` 保持旧值且安装检查不提示重装 | [LocalInstaller.cs:112-150, 482-507](Editor/LocalInstaller.cs#L112-L150) · [InstallFingerprint.cs:11-30](Editor/Utils/InstallFingerprint.cs#L11-L30) · [ZLuaConfWriter.cs:59-118](Editor/Utils/ZLuaConfWriter.cs#L59-L118) | 将两项纳入 `InstallFingerprintData` 并在 `ZLuaConfWriter.WriteOrRefreshLocalFromSettings` 同步刷新 `zlua_vm_config.h`。 |
| <a id="bug-61b4404ee8e7"></a>**R2-A-H2** | 使用 `zluavm-5.3`/`ZLuaVM`/`luajit-2.1.*` 别名导致构建前检查无限报需重装 | [LuaVersionUtil.cs:63-143](Editor/Utils/LuaVersionUtil.cs#L63-L143) · [LocalInstaller.cs:125, 330](Editor/LocalInstaller.cs#L125) · [BatchCommands.cs:42-49](Editor/BatchCommands.cs#L42-L49) | `ResolveConfiguredOrDefault` 与 `BatchCommands` 统一返回规范化的 `parsed.Id`。 |
| <a id="bug-ad9e0ea58491"></a>**R2-A-H3** | macOS Apple Silicon Hardened Runtime 限单一 `MAP_JIT` 区域导致 64 KiB 用满无法扩容；`CommitCode` 失败残留不可执行页 & `JitVec` OOM 越界 | [zlua_jit.cpp:88, 107-214](ZLua~/zlua-vm/jit/zlua_jit.cpp#L107-L214) · [zlua_jit_ir.h:30-45](ZLua~/zlua-vm/jit/zlua_jit_ir.h#L30-L45) | macOS ARM64 进程级单次预留大块 `MAP_JIT` 区域子分配并支持池复用；`JitVec` 校验溢出返回 `bool`；`CommitCode` 失败不留活跃 slab 在 RW 态并用 `new (std::nothrow)`。 |
| <a id="bug-492d6590c0dd"></a>**R2-A-H4** | 数值 `for` 循环外部变量 `i`（`R(forBaseReg + 3)`）赋值被 JIT 忽略（`300 → 3223`） | [zlua_jit.cpp:324-330, 699-701](ZLua~/zlua-vm/jit/zlua_jit.cpp#L699-L701) | 将 `preWriteMask` 拒绝掩码从 `7u << forBaseReg` 扩为 `0xFu << forBaseReg`。 |
| <a id="bug-c5812b2b672e"></a>**R2-A-H5** | 10+ 处 IR 生成直接覆写 `ir->vregType[a]` 致 ARM64 `V8..V15` 高 64 位破坏及 Deopt 槽类型错乱 | [zlua_jit.cpp:594-1291](ZLua~/zlua-vm/jit/zlua_jit.cpp#L594) · [zlua_jit_arm64.cpp:399-476](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L399-L476) | 全部写入改走 `CheckAndSetVRegType`；ARM64 `LoadVec3`/`StoreVec3` 额外门控 `!ir.hasExternalCalls`。 |
| <a id="bug-26f470a3e4c6"></a>**R2-A-H6** | Roslyn 自动属性 `<Prop>k__BackingField` 绕过破坏 `new` 隐藏属性、枚举尺寸不匹配越界写及自定义/织入/`init` setter | [FastMetatable.cpp:181-206](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L181-L206) | 校验 `backing->parent == ctx->ownerKlass`、精确 `FieldType == pklass`、双 accessor 公开且非虚/非 `init`、并验证 `[CompilerGeneratedAttribute]`。 |
| <a id="bug-f93be6dcb10c"></a>**R2-A-H7** | `luaV_finishget`/`luaV_finishset` 仅 hop 0 检查密封元表/内联 `ZVEC`，代理表链式访问污染全局 `setterTable` 并泄漏裸 getter | [lvm.cpp:679-987](ZLua~/zlua-vm/lvm.cpp#L679-L987) | 将密封元表与 `ttis_zvec` 分发移入 `for (loop = 0; loop < MAXTAGLOOP; loop++)` 循环内部。 |
| <a id="bug-cc3dbd55f97f"></a>**R2-A-H8** | `OP_GETTABLE` `needAnchor` (`A == B`) 在 `__index` 协程 `yield` 时每轮泄漏 `+1` 栈槽致栈溢出 | [lvm.cpp:1719-1735, 1447-1450](ZLua~/zlua-vm/lvm.cpp#L1719-L1735) | 在 `luaV_finishOp` 恢复 `L->top = ci->top` 并仅对 IC 候选对象启用 `needAnchor`。 |
| <a id="bug-f69f6a6aabfe"></a>**R2-A-H9** | 静态表 IC 漏设 `h->zlua_ic_cached = 1` 且未验 `shape_ver`；JIT `EnsureLuaRegLoaded` 对小型非 ZLua userdata 堆越界读 | [lvm.cpp:244-254, 497-503](ZLua~/zlua-vm/lvm.cpp#L497-L503) · [zlua_jit.cpp:382-399, 422](ZLua~/zlua-vm/jit/zlua_jit.cpp#L382-L399) | `lvm.cpp:501` 设置 `h->zlua_ic_cached = 1` 并记录校验 `h->zlua_shape_ver`；JIT 校验 `mt->zlua_mt_kind != 0 && u->len >= offset + sizeof(void*)`。 |
| <a id="bug-7cfca08226ff"></a>**R2-A-H10** | `xlua.metatable_operation` 未失效内联 `ZVEC` 快路径；`Udata` uservalue 截断 `ZVEC` `tt_`/`z_`；`zlua_vm_call_setter`/`indexer_set`/`xlua.access` 丢弃 `ZVEC` 写回 | [XLuaCompatLib.cpp:248-258, 547-605](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L547-L605) · [lobject.h:380-414](ZLua~/zlua-vm/lobject.h#L380-L414) · [lvm.cpp:463-530, 687-900](ZLua~/zlua-vm/lvm.cpp#L463-L530) · [zlua_fastmt.cpp:1007-1119](ZLua~/zlua-vm/zlua_fastmt.cpp#L1007-L1119) | 覆写元方法时清除 `vtype.flags` 并递增 `zlua_ic_epoch`、`.x/.y/.z` 门控 `mt->zlua_mt_kind != 0`；拓宽 `Udata::ttuv_` 并增 `user_z_`；setter/indexer 写回原槽，`xlua.access` 写内联 `ZVEC` 明确报错。 |
| <a id="bug-e22eadce34b6"></a>**R2-A-H11** | `ZLUA_FAST_METATABLE == 0` 编译失败；`IsInlineVec3CandidateType` 漏拒 `ExplicitLayout` 致 12B `memcpy` 越界；`Lua2CSMarshalUnityVector2/3/4` 拒收 Lua 表；`xlua.cast` 同类型值类型多余装箱 | [zlua_vm_config.h:5-11](ZLua~/zlua-vm/zlua_vm_config.h#L5-L11) · [DelegateBridgeCodgen.cs:236-259, 363](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L236-L259) · [MarshalMeta.cpp:307-382](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L307-L382) · [XLuaCompatLib.cpp:150-172](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L150-L172) | `!ZLUA_FAST_METATABLE` 时强制关闭 `INLINE_VEC`/`NATIVE_JIT`；`IsInlineVec3CandidateType` 校验布局与偏移；Vector 封送支持 Lua 表回退；`XLuaCast` 同类型直接返回原值。 |
| <a id="bug-a0c31fd6cd73"></a>**R2-A-H12** | `zlua_ud_freelist` 使 `sweepstep` 中 `g->GCestimate` 失步触发 `luaC_fullgc` 断言；`g->zlua_vtypes[i].mt` 未入 `markmt()` | [lgc.cpp:293-297, 722-736, 1059-1066](ZLua~/zlua-vm/lgc.cpp#L1059-L1066) | `sweepstep` 改按 `gettotalbytes(g)` 增量更新 `GCestimate`；`markmt()` 标记全部 `zlua_vtypes[i].mt`。 |
| <a id="bug-3148677c27b9"></a>**R2-A-H13** | Lua 5.1 兼容与集合遍历 4 项问题：有符号 `long` `2^53+1` 往返少 1；受保护元表 `pairs` 调 `rawget` 报错；非零下界 1D 数组 `pairs` 从 0 越界；含 `KeyValuePair` 混合 `ArrayList` 共享 `Object` 元表缓存误取 `.Key` 报错 | [PrimitiveMarshal.cs:217](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L217) · [PrimitiveMarshal.h:149](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.h#L149) · [xluacompat.lua:24-32, 275-317](ZLua~/lualib/xluacompat.lua#L24-L32) | Lua 5.1/5.2/LuaJIT 下对 `|v| > 2^53` 的 `Int64` 装箱保真；`pairs` polyfill 检查 `type(mt) == 'table'`；1D 数组遍历尊重 `GetLowerBound(0)`；`classify_userdata` 按运行时 `u:GetType()` 分类而非共享 `mt`。 |

#### R2-A-Medium（8 项）

- <a id="bug-e6bac7570d2f"></a>**R2-A-M1**：`Proto::zlua_jit_state` 与 DirectC 共享致互相拉黑 + `CodePool` 无容量上限/Deopt 抖动黑名单 + 字节码/常量边界检查（[zlua_jit.cpp:633-688, 1343-1571](ZLua~/zlua-vm/jit/zlua_jit.cpp#L1343-L1571)、[zlua_fastmt.cpp:667-672](ZLua~/zlua-vm/zlua_fastmt.cpp#L667-L672)）。
- <a id="bug-203d6ce5d7cd"></a>**R2-A-M2**：ARM64 `Asm::addImm`/`subImm`/`resolveAddr`/`mov` 潜在将 `SP` 与 `XZR` 混淆编码（[zlua_jit_arm64.cpp:143-150, 180-197, 233-248](ZLua~/zlua-vm/jit/zlua_jit_arm64.cpp#L143-L150)）。
- <a id="bug-d9d252c452f8"></a>**R2-A-M3**：`OP_CALL` 向 `fasttm()` 传 `TM_CALL (23)` 触发断言；`zlua_fast_enter_frame`/`ZLUA_IC_CALL_CTOR_F3` 的 `ci->func` 非函数违背 `lua_getinfo` 断言（[lvm.cpp:188-193, 2156](ZLua~/zlua-vm/lvm.cpp#L2156)、[zlua_fastmt.cpp:242-257](ZLua~/zlua-vm/zlua_fastmt.cpp#L242-L257)）。
- <a id="bug-ce6939c1aeec"></a>**R2-A-M4**：`luaV_finishget` 与 `zlua_vm_call_indexer_*` 在 C 栈持有未锚定 GC 对象跨回调/GC（[lvm.cpp:781-822](ZLua~/zlua-vm/lvm.cpp#L781-L822)、[zlua_fastmt.cpp:1045-1113](ZLua~/zlua-vm/zlua_fastmt.cpp#L1045-L1113)）。
- <a id="bug-10b749b0f7df"></a>**R2-A-M5**：内联 `ZVEC` 含 `NaN` 分量被接受为 Lua 表键，破坏 `pairs()`/`next()`（[ltable.cpp:494-510](ZLua~/zlua-vm/ltable.cpp#L494-L510)）。
- <a id="bug-053ec64ff978"></a>**R2-A-M6**：`xluacompat.lua` `bor2` 负数 `[Flags]` 枚举结果错误；`xlua.util.state` 对内联 `ZVEC` 静默失效（[xluacompat.lua:447-528](ZLua~/lualib/xluacompat.lua#L447-L528)）。
- <a id="bug-ac28f1241af4"></a>**R2-A-M7**：HybridCLR 禁用后 `StrippedAotAssemblyDir.EnsurePopulated` 仍用旧缓存覆盖 ZLua 产物，且源 DLL 被占用拷贝失败仍返回 `true`（[StrippedAotAssemblyDir.cs:59-92](Editor/Utils/StrippedAotAssemblyDir.cs#L59-L92)）。
- <a id="bug-608b21a5a8c3"></a>**R2-A-M8**：`luaH_new` 先调 `setnodevector` 读未初始化 `zlua_shape_ver`（[ltable.cpp:447-452](ZLua~/zlua-vm/ltable.cpp#L447-L452)）、`set*value` 补初始化 `TValue::z_`（[lobject.h:225-316](ZLua~/zlua-vm/lobject.h#L225-L316)）、`zlua_ic_try_get/set` 非对齐读写改 `memcpy`（[lvm.cpp:235-448](ZLua~/zlua-vm/lvm.cpp#L235-L448)）、`zlua_fast_pcall_prim` OOM 改推 `G(L)->memerrmsg`（[zlua_fastmt.cpp:710](ZLua~/zlua-vm/zlua_fastmt.cpp#L710)）、`ZLUA_IC_CALL_CTOR_F3` 限定表 `__call`（[FastMetatable.cpp:2135-2164](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L2135-L2164)）、`loadlib.cpp` 加 `WIN32_LEAN_AND_MEAN`/`NOMINMAX` 并排除 Xbox/UWP 的桌面 API 与 JIT（[loadlib.cpp:150](ZLua~/zlua-vm/loadlib.cpp#L150)、[luaconf.h:50](ZLua~/zlua-vm/luaconf.h#L50)、[zlua_vm_config.h:14](ZLua~/zlua-vm/zlua_vm_config.h#L14)）。

---

### Part B：ZLua 原生核心问题清单（8 项 — 8 / 8 ✅ 已修复）

| 编号 | 严重度 | 问题摘要 | 关键位置 | 修复方案 |
| :--- | :---: | :--- | :--- | :--- |
| <a id="bug-88fe76a8c3ff"></a>**R2-B-C1** | Critical | Lua 5.3.1 补丁多个 hunk 行号与行数格式错误（含新文件 `@@ -0,2 +217,92 @@`），无法应用到 5.3.1 源码 | [5.3.1.patch:9-413](ZLua~/patches/lua/lua-5.3/5.3.1.patch#L9-L413) | 逐 hunk 修正精确旧/新行号与计数（新文件改为 `@@ -0,0 +1,N @@`）并校验标准 unified diff 格式。 |
| <a id="bug-81458d5e8c56"></a>**R2-B-H1** | High | IL2CPP `LuaMethod.Dispose` 非原子竞争致双 `luaL_unref` 破坏注册表空闲链表，且 `GetStateForInvoke` 未检 `disposed` | [LuaMethod.cs:34, 56-64](Runtime/Il2Cpp/LuaMethod.cs#L34) · [MarshalDefs.h:367](ZLua~/zlua-runtime/marshal/MarshalDefs.h#L367) · [LuaEnv.h:60-68](ZLua~/zlua-runtime/lvm/LuaEnv.h#L60-L68) | 改为 `int _disposed` + `Interlocked.Exchange`（同步 `MarshalDefs.h` `int32_t disposed`），在 `GetStateForInvoke` 拒绝已释放句柄。 |
| <a id="bug-181a663a3b1f"></a>**R2-B-H2** | High | `LuaMonoAppDomain.CreateEnv` 异常时缺回滚，将 `_luaEnv` 与 `ActiveDomainId` 锁死在半初始化态 | [LuaMonoAppDomain.cs:71-91](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L71-L91) | 包裹 `try/catch { ShutdownState(); throw; }`。 |
| <a id="bug-3eb33bdabdbb"></a>**R2-B-H3** | High | `TypeRegistry::GetClassFromTypeTable` 调 `lua_getfield` 触发 `__index` 且未验 `LUA_TLIGHTUSERDATA`，致 `xlua.type` 污染命名空间/崩溃 | [TypeRegistry.cpp:154-162](ZLua~/zlua-runtime/mt/TypeRegistry.cpp#L154-L162) | 改用 `lua_rawget` 并严格校验 `lua_type(L, -1) == LUA_TLIGHTUSERDATA`。 |
| <a id="bug-9505d87aaa02"></a>**R2-B-H4** | High | `CommonPaths`、`BuiltinScripts.cs`、`EmmyLuaDebugger.cs` 硬编码 `Packages/com.code-philosophy.zlua`，破坏 UPM Git/Registry/`file:` 安装 | [CommonPaths.cs:48-149](Editor/CommonPaths.cs#L48-L149) · [BuiltinScripts.cs:40-91](Runtime/Mono/Lvm/BuiltinScripts.cs#L40-L91) · [EmmyLuaDebugger.cs:61-65](Runtime/Mono/Lvm/EmmyLuaDebugger.cs#L61-L65) | 通过 `PackageInfo.FindForAssembly` 解析包根目录并保留回退路径。 |
| <a id="bug-c073d5b6c768"></a>**R2-B-M1** | Medium | `TypeRegistryCommon.cpp:953` 向 `Field::StaticSetValue` 传栈地址 `Il2CppObject**` 而非 `Il2CppObject*`（且 `MetaBinding.cpp:1309` 未判 `static_fields` 空指针） | [TypeRegistryCommon.cpp:944-958](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L944-L958) · [MetaBinding.cpp:1304-1310](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1304-L1310) | 引用/指针字段解引用 `*(void**)buf` 再传 `StaticSetValue`；`MetaBinding.cpp` 判空 `static_fields`。 |
| <a id="bug-4bd4206c6985"></a>**R2-B-M2** | Medium | `MethodOverloadResolver` 与 `ArrayMarshal::LooksLikeArrayUserData` 对非 ZLua userdata 抛异常中断重载评分 | [MethodOverloadResolver.cpp:156-333](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L156-L333) · [ArrayMarshal.cpp:324-336](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L324-L336) · [InstanceTarget.cpp:49-72](ZLua~/zlua-runtime/mt/InstanceTarget.cpp#L49-L72) | 新增不抛异常的 `InstanceTarget::TryGetUserDataInfo` 供重载评分与数组探测调用。 |
| <a id="bug-989d0763eb01"></a>**R2-B-M3** | Medium | `MetadataUtil::IsPublicProperty` 恒返 `true` 且 `MetaBinding::RegisterProperties` 暴露 `private set`/`get`/`init`（IL2CPP 与 Mono 分裂） | [MetadataUtil.h:186-196](ZLua~/zlua-runtime/utils/MetadataUtil.h#L186-L196) · [MetaBinding.cpp:1344-1392](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1344-L1392) | 修正 `IsPublicProperty` 并在 `RegisterProperties` 分别按 `includeNonPublic \|\| IsPublicMethod` 校验 `get`/`set`（并过滤 `init`）。 |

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

## Part A：ZXLua 二开修改问题清单（`53c47d0..bbac7fa`，共 51 项）

## A-Critical（14 项 — 内存安全 / 堆破坏 / 进程崩溃 / ABI 损坏）

<a id="bug-3a6e9e53cb30"></a>

### A-C1. Lua 5.3 V3 快路径与 `zlua_fast_prepare_call` 缺少栈空间检查与 `L->ci->top` 维护（重入触发堆越界写）
- **位置**：[5.3.3.patch:584-599](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L584-L599) · [5.3.3.patch:836-844](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L836-L844) · [5.3.3.patch:898-1083](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L898-L1083) · [DelegateBridgeCodgen.cs:357-383](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L357-L383)
- **根因**：
  1. `zlua_fast_prepare_call` 直接写入 `base[0..1]` 并设置 `L->top = base + 2`，**从未检查 `L->stack_last - base` 或更新 `L->ci->top`**；生成桩随后继续推送 N 个参数也未调用 `lua_checkstack`。
  2. 5 个 V3 VM 钩子（`zlua_vm_try_fast_call`、`getter`/`setter`、`indexer_get`/`set`）在调用任意 C# 代码前**未压入 C `CallInfo`**，仍停留在 Lua 字节码帧（`isLua(L->ci) == 1` 且 `L->top == L->ci->top`，剩余余量最少仅 `EXTRA_STACK == 5`）。若 C# 侧重入 Lua（触发 Lua 委托、`LuaTable` 或抛错压栈）超过 5 槽即直接写穿 `L->stack + L->stacksize` 造成堆缓冲区溢出。
  3. `zlua_fast_alloc_blittable` 同样无栈检查即 `L->top++`，且在 [StructMarshal.h:43-47](ZLua~/zlua-runtime/marshal/StructMarshal.h#L43-L47) 初始化 `ByValUserDataHeader` 和负载前先调用了 `luaC_checkGC(L)`。
- **触发场景**：Lua 调用栈接近 `L->stack_last` 时通过 V3 快路径调用 C# 方法/setter，C# 内回调一个 4 参 Lua 委托（`2 + 4 = 6 > EXTRA_STACK`）直接覆写堆内存。
- **修复建议**：`zlua_fast_prepare_call(L, errRef, funcRef, nargs)` 显式执行 `luaD_checkstack(L, nargs + 4)` 并维护 `L->ci->top`；V3 VM 钩子在调用可能重入的 C# 方法前压入轻量 C `CallInfo` 或保证 `LUA_MINSTACK` 栈余量；`zlua_fast_alloc_blittable` 先检栈并初始化 header+payload 后再 `luaC_checkGC`。

<a id="bug-50c245d86cf1"></a>

### A-C2. `FastMetatable` & `MetaBinding` 对装箱值类型虚调用传错 `this` + `InvokeEventAccessor` 崩溃 + 漏检 FGS 桩
- **位置**：[FastMetatable.cpp:401-407](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L401-L407) · [FastMetatable.cpp:637-643](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L637-L643) · [FastMetatable.cpp:855-867](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L855-L867) · [MetaBinding.cpp:119-140](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L119-L140)
- **根因**：
  1. 当引用类型/接口声明的虚方法（如 `System.Object.GetHashCode()`，归入 `InstRef_Void_RetI4`）在装箱结构体（`StructByObj`）上经 `Object::GetVirtualMethod(self, m)` 解析出值类型重写方法时，`m->methodPointer` 期望**解箱负载指针** `(uint8_t*)self + sizeof(Il2CppObject)`（`m->virtualMethodPointer` 才是解箱 thunk），直传 `Il2CppObject* self` 会把 `klass`/`monitor` 当结构体字段读写。
  2. `InvokeEventAccessor` 对 `StructByObj` 事件经 `ctx->resolveThis` 拿到**已解箱指针**，若访问器为虚方法（如接口事件），第 123 行将该解箱指针强转回 `Il2CppObject*` 传给 `Object::GetVirtualMethod` 直接段错误；反之接口视图上的装箱结构体未解箱。
  3. 虚解析后漏检 `m == nullptr || ZLuaIsAnUnresolvedCallStubWasNotFound(m->methodPointer)`，在 Unity 2022.3+/Unity 6 FGS 泛型子类重写虚方法时直调未解析桩崩出 `ExecutionEngineException`。
- **触发场景**：`object o = new MyStruct { Name = "a" };` 在 Lua 中调 `o:GetHashCode()`；装箱 struct 访问接口事件；FGS 泛型子类重写虚方法/属性/索引器。
- **修复建议**：虚解析后统一检测 `m == nullptr || ZLuaRequiresGenericInvoke(m) || m->methodPointer == nullptr || ZLuaIsAnUnresolvedCallStubWasNotFound(m->methodPointer)` 及 FGS 签名；若 `Class::IsValuetype(m->klass)` 则回退或走 `m->virtualMethodPointer` / 解箱 `self`；`InvokeEventAccessor` 分离原始 `Il2CppObject*` 与解箱目标。

<a id="bug-6143f159d48f"></a>

### A-C3. `FastMetatable` & `MetaBinding` 将 `ref T` / `ref readonly T` 返回属性和方法误判为值返回
- **位置**：[FastMetatable.cpp:64-66](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L64-L66) · [FastMetatable.cpp:139-191](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L139-L191) · [MetaBinding.cpp:388-555](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L388-L555)
- **根因**：C# `ref T` 属性/方法返回值的 `type->byref == 1`，`type->type` 仍为原类型且 `marshalType == Default`。`FastMetatable` 与 `PopulateFastCallSig` 未检查 `type->byref`，把返回指针 `T*` 的函数强转为返回 `int32`/`float`/`BlitF3`，导致返回截断地址、垃圾浮点或 `sret` ABI 栈破坏。
- **触发场景**：`public ref int Val => ref _v;`、`public ref float F => ref _f;`、`public ref Vector3 GetPos(Vector3 v)`。
- **修复建议**：在 `PopulateDirectFastInfo` 和 `PopulateFastCallSig` 入口立即拒绝 `type->byref != 0`。

<a id="bug-6d1b8c605c26"></a>

### A-C4. `xlua.access`（IL2CPP）向 `Field::SetValue` / `StaticSetValue` 传入栈指针 `Il2CppObject**` 致堆/GC 破坏 + 写 `const` 字段越界
- **位置**：[XLuaCompatLib.cpp:258-286](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L258-L286)
- **根因**：`Field::SetValue`/`StaticSetValue` 对引用类型和指针类型要求 `value` **本身就是 `Il2CppObject*`**（非 `Il2CppObject**`）。`XLuaAccess` 把 `TypedMarshal::PopByType` 写入 `alloca` 栈缓冲 `buf` 后，直接传 `buf` 给 `StaticSetValue(field, buf)`（269 行）和 `SetValue(obj, field, buf)`（280 行），把**失效 C 栈地址**写进托管字段！此外未拒 `IsStaticLiteralField`（`const` 字段 `offset == -1` 越界写）。
- **触发场景**：`xlua.access(obj, "privateStr", "hello")`、`xlua.access(CS.MyType, "staticList", list)`、`xlua.access(CS.MyType, "ConstVal", 1)`。
- **修复建议**：写静态字段前拒绝 `IsStaticLiteralField`；传参改为 `(IsReferenceType(fieldType) || IsPointerType(fieldType)) ? *(void**)buf : buf`。

<a id="bug-1b90b6d87598"></a>

### A-C5. `StringMarshal::PopFromRawUtf8` 短字符串缓存写 `AllocateFixed` 缺少 GC 写屏障（Incremental GC 下 UAF）
- **位置**：[StringMarshal.cpp:64-66](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L64-L66) · [StringMarshal.cpp:197-203](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L197-L203)
- **根因**：`s_shortStrRoots` 由 `GarbageCollector::AllocateFixed`（`GC_MALLOC_UNCOLLECTABLE`）分配在 GC 堆上，第 199 行裸赋值 `roots[slotIdx] = managed;` 无写屏障。Unity Incremental GC 染黑该块后存入的新生白色 `Il2CppString*` 会被清扫，下次缓存命中返回已释放指针。
- **修复建议**：改用 `il2cpp::gc::WriteBarrier::GenericStore(&roots[slotIdx], managed);`，并在 `ClearScratch` 清零时走写屏障。

<a id="bug-a1c546f88f90"></a>

### A-C6. 生成的委托桥遗漏按值 `OpaqueValue` 参数的 `OpaqueParameterScope` 清理（C++ 栈 UAF）
- **位置**：[DelegateBridgeCodgen.cs:158-168](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L158-L168) · [DelegateBridgeCodgen.cs:252-276](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L252-L276) · [DelegateBridgeCodgen.cs:352-355](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L352-L355) · [LuaMarshalAsValidation.cs:509](Runtime/Mono/Xml/LuaMarshalAsValidation.cs#L509) · [MarshalMeta.cpp:712](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L712)
- **根因**：生成器只在出现 `IsByRef` 或 `TypedReference` 时才发射 `OpaqueParameterScope`，遗漏了按值参数通过特性、类型特性、XML 规则或共享同签名桩生效为 `LuaMarshalType.OpaqueValue` 的情形。调用返回后参数栈地址 `&param` 残留在 `s_opaqueParameterDataStack` 既永久泄漏又导致事后访问悬空栈内存。
- **修复建议**：通用委托回退桩无条件保留 `OpaqueParameterScope`（经 `b207f1d` 优化仅 2 条标量指令），且共享 `stubName` 含非默认 `MarshalAs` 时禁用 `canFastPrimPcall`。

<a id="bug-bb6ad75d8ec6"></a>

### A-C7. 旧 `LuaTable` / `LuaFunction` 缺少 `domainId` 可能释放新状态存活引用 + `g_domainId` 跨线程 Data Race
- **位置**：[XLuaBase.cs:10-57](Runtime/Common/XLuaCompat/XLuaBase.cs#L10-L57) · [IXLuaCompatRuntime.cs:31](Runtime/Common/IXLuaCompatRuntime.cs#L31) · [LuaMonoAppDomain.cs:304-305](Runtime/Mono/Lvm/LuaMonoAppDomain.cs#L304-L305) · [XLuaCompatInternalCalls.cpp:421-434](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L421-L434) · [LuaEnv.cpp:59](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L59)
- **根因**：`LuaBase` 仅保存整数 `luaReference`，未记录创建时的状态身份 `domainId`。`Reset` 或重建 `LuaEnv` 后，新注册表复用同编号；旧对象 `Dispose()` 或 GC 终结时（IL2CPP 还在终结器线程无锁读取非原子 `g_domainId`，产生 C++ 数据竞争并盖上新 `domainId`），最终 `luaL_unref` 释放掉新 `LuaEnv` 正在使用的存活引用。`EnsureNotDisposed()` 也未验证状态身份。
- **修复建议**：在 `IXLuaCompatRuntime` 暴露 `GetDomainId()`，`LuaBase` 构造时捕获 `_domainId`，访问、主动释放和终结路径均传入并在锁内校验 `domainId == g_domainId`。

<a id="bug-dd0ec1d7303c"></a>

### A-C8. `XLuaFunction.Action<T...>` / `Func<T..., TResult>` 快路径在 IL2CPP AOT 缺闭合委托桥接时直接崩溃（无回退）
- **位置**：[XLuaFunction.cs:27-294](Runtime/Common/XLuaCompat/XLuaFunction.cs#L27-L294) · [XLuaFunction.cs:333-369](Runtime/Common/XLuaCompat/XLuaFunction.cs#L333-L369) · [XLuaFunction.cs:397-429](Runtime/Common/XLuaCompat/XLuaFunction.cs#L397-L429) · [DelegateBridgeCodgen.cs:80-109](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L80-L109)
- **根因**：IL2CPP `DelegateBridge::Resolve` 按完整程序集+闭合委托类型精确查表，`DelegateBridgeAnalyzer` 仅对 AOT 程序集内直接存在的闭合 `TypeSpec` 生成桩。业务调用 `fn.Action<MyEntity>(e)` 仅产生方法泛型实参 `MethodSpec`，无闭合 `Action<MyEntity>` 桩；`XLuaFunction` 直接抛出 `"Delegate bridge not found"` 而无 `Runtime.FunctionCall` 回退（Mono Editor 正常、IL2CPP Player 崩溃）。
- **修复建议**：改为 `TryGetOrCreateDelegate<TDelegate>`（对缺失桥接缓存哨兵避免重复查找），缺失时平滑回退 `Runtime.FunctionCall(...)`。

<a id="bug-b584ef623912"></a>

### A-C9. `XLuaFunction` 委托缓存用 `is`（协变/逆变）而非精确类型比较，破坏封送并绕过 `FastDelegateEligibility`
- **位置**：[XLuaFunction.cs:43](Runtime/Common/XLuaCompat/XLuaFunction.cs#L43) · [L74](Runtime/Common/XLuaCompat/XLuaFunction.cs#L74) · [L106](Runtime/Common/XLuaCompat/XLuaFunction.cs#L106) · [L139](Runtime/Common/XLuaCompat/XLuaFunction.cs#L139) · [L173](Runtime/Common/XLuaCompat/XLuaFunction.cs#L173) · [L203](Runtime/Common/XLuaCompat/XLuaFunction.cs#L203) · [L234](Runtime/Common/XLuaCompat/XLuaFunction.cs#L234) · [L266](Runtime/Common/XLuaCompat/XLuaFunction.cs#L266) · [L336](Runtime/Common/XLuaCompat/XLuaFunction.cs#L336)
- **根因**：`(Func<string>) is Func<object>` 为 `true`（绕过 `FastDelegateEligibility<object>.ReturnEligible == false`），`(Action<Array>) is Action<byte[]>` 与 `(Action<Base>) is Action<Derived>` 也为 `true`，导致同函数先后按不同泛型签名调用时命中错误委托桩、破坏返回值/参数封送语义。
- **修复建议**：全部 9 处改为精确类型判断 `_cachedDelegate != null && _cachedDelegate.GetType() == typeof(...)`。

<a id="bug-a16685a082a1"></a>

### A-C10. 表访问及托管回调中未受保护的 Lua C API 调用可终止宿主进程 + `PushTableAndGetFieldByIl2CppString` 空指针崩溃
- **位置**：[XLuaTable.cs:21-136](Runtime/Common/XLuaCompat/XLuaTable.cs#L21-L136) · [XLuaCompatRuntimeMono.cs:189](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L189) · [XLuaCompatInternalCalls.cpp:460](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L460) · [L478-L506](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L478-L506) · [XLuaCompatLib.cs:288](Runtime/Mono/Lvm/XLuaCompatLib.cs#L288) · [L426](Runtime/Mono/Lvm/XLuaCompatLib.cs#L426) · [L857](Runtime/Mono/Lvm/XLuaCompatLib.cs#L857) · [TypeRegistry.cs:73](Runtime/Mono/Mt/TypeRegistry.cs#L73)
- **根因**：
  1. C# 主动调用 `LuaTable.Get`/`Set`/`GetInPath`/`SetInPath` 时，两个后端都在无 `lua_pcall` 保护边界下直调 `lua_gettable`/`lua_settable`/`lua_next`；传入 `null`/`NaN` 键或触发抛错的 `__index`/`__newindex` 元方法会进入 Lua 默认 panic（`abort()` 终止进程），重入时则跨托管/C++ RAII 帧 `longjmp`。
  2. IL2CPP `TableTryGet*ByStringInternal` 对 `key == nullptr` 落入 `PushTableAndGetFieldByIl2CppString`，第 484 行直接 `StringUtils::GetChars(key)` 空指针 SIGSEGV。
  3. Mono `XLuaCompatLib`（`LoadAssembly`/`Access`/`UInt64Parse`）直调原生 `luaL_checkstring` 绕过 `LuaCallbackGate`；`TypeRegistry.GetTypeFromTypeTable` 调 `lua_getfield` 而非 `lua_rawget`。
- **修复建议**：入口拦截 `null`/`NaN` 键；非 raw 表访问在轻量原生受保护调用中执行并转为 `XLua.LuaException`；Mono 回调改用 `lua_type` + `LuaCallbackBoundary.ToLuaError`；`GetTypeFromTypeTable` 改用 `lua_rawget`。

<a id="bug-6a4ddf6352c0"></a>

### A-C11. `xlua.get_generic_method`（IL2CPP）空指针崩溃 + 泛型实参数量/约束未校验致 IL2CPP 膨胀越界读
- **位置**：[MetadataUtil.h:285-288](ZLua~/zlua-runtime/utils/MetadataUtil.h#L285-L288) · [XLuaCompatLib.cpp:406-431](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L406-L431) · [MetadataUtil.cpp:360-393](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L360-L393)
- **根因**：闭合泛型类上的开放泛型方法（如 `List<int>.ConvertAll<TOutput>`）其 `is_inflated == true` 但 `context.method_inst == nullptr`，`GetMethodGenericParameterCount` 无条件解引用致立即 SIGSEGV；`InvokeGenericMethodFactory` 与 `FindTypeAcrossAssemblies` 均未校验泛型参数个数与约束，实参不足时 IL2CPP 膨胀越界读 `type_argv`。
- **修复建议**：`GetMethodGenericParameterCount` 判空 `method_inst` 并回退读 `methodDefinition` 容器；两处严格校验 arity 与约束。

<a id="bug-25dc388f0492"></a>

### A-C12. `ObjectMarshal::Pop` 新增快路径未验 `LUA_TUSERDATA` 直接解引用 `lua_touserdata`（`lightuserdata` 立即 SIGSEGV）
- **位置**：[ObjectMarshal.cpp:130-145](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L130-L145)
- **根因**：`lua_touserdata` 对 `LUA_TLIGHTUSERDATA` 返回非空编码句柄（如 `0x0000000100000000`），新增快路径未检查 `lua_type == LUA_TUSERDATA` 直接解引用 `fastHdr->kind` 立即段错误。
- **修复建议**：解引用前严格验证 `lua_type(L, objIndex) == LUA_TUSERDATA` 及长度/元表标记。

<a id="bug-6a4c8278e4f5"></a>

### A-C13. `SetChunkEnv` / `LuaFunction.SetEnv` 会改写闭包捕获的数据并在 Lua 5.2+ 污染兄弟闭包 `_ENV`（Mono 实测复现）
- **位置**：[XLuaCompatRuntimeMono.cs:1069-1096](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1069-L1096) · [XLuaCompatInternalCalls.cpp:58-85](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L58-L85) · [L1268-L1274](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1268-L1274)
- **根因**：
  1. `envUpIdx` 默认为 `1`；找不到 `_ENV` 时仍写入第 1 个上值，Lua 5.3/5.5 实测只捕获数字 `42` 的闭包调用 `SetEnv` 后返回值被篡改成 `LuaTable`。
  2. Lua 5.2+ `FunctionSetEnvInternal` 直接 `lua_setupvalue` 修改共享上值单元（未用 `lua_upvaluejoin` 独立化），实测两函数共享 `_ENV` 时修改其一会导致另一函数失去原 `_G`。
  3. Lua 5.1/LuaJIT 分支未验 `envTableRef <= 0`，把 `nil` 传入 `lua_setfenv`。
- **修复建议**：校验 `envTableRef > 0`；找不到 `_ENV` 时保留已有捕获值（仅对刚加载且剥离符号的主 chunk 回退到第 1 个空名上值）；对已有闭包通过 `lua_upvaluejoin` 独立重绑 `_ENV`。

<a id="bug-ea1d1c8d7b7f"></a>

### A-C14. IL2CPP 首个 `LuaEnv` 跳过帧泵注册和状态关闭
- **位置**：[2022.3.0.patch:58](ZLua~/patches/libil2cpp/2022.3/2022.3.0.patch#L58) · [LuaAppDomain.cpp:130-133](ZLua~/zlua-runtime/lvm/LuaAppDomain.cpp#L130-L133) · [XLuaEnv.cs:41-51](Runtime/Common/XLuaCompat/XLuaEnv.cs#L41-L51)
- **根因**：IL2CPP 启动补丁在托管代码执行前已在 `libil2cpp/vm/Runtime.cpp` 调用 `zlua::LuaAppDomain::Initialize()` 创建了原生 `lua_State*`，而 `LuaAppDomain::IsInitialized()` 仅检查 `LuaEnv::GetState() != nullptr`（未区分原生预创建与托管宿主 `s_hostInitialized`）。只使用 `new XLua.LuaEnv()` 初始化的 Player 中，首个 `LuaEnv` 会直接走 `else` 复用分支：**跳过 `LuaAppDomain.EnsureFramePump()` 导致终结引用无法自动逐帧回收，并将 `_ownsRuntimeLifecycle` 置 `false` 导致 `Dispose()` 永不关闭状态，重建 `LuaEnv` 仍残留旧全局变量**。
- **修复建议**：分别跟踪原生状态是否存在与托管宿主生命周期所有权，确保首个托管 `LuaEnv` 始终注册帧泵并接管生命周期。

---

## A-High（17 项 — 严重功能失效 / ABI 风险 / 跨端不一致）

| 编号 | 问题摘要 | 关键位置 | 根因与影响 | 修复方向 |
| :--- | :--- | :--- | :--- | :--- |
| <a id="bug-52487d7e84b5"></a>**A-H1** | `ExtractRefSelf` 漏验类型兼容性 + `zlua_ud_freelist` 复用未清零 | [FastMetatable.cpp:797-815](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L797-L815) · [5.3.3.patch:82-98](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L82-L98) | `local f = a.Method; f(b)` 对不兼容对象直接执行导致堆破坏/虚表越界；`zlua_ud_freelist` 未清零使外部短 userdata 残留旧 `klass` 指针触发类型混淆。 | 校验 `uvalue(&a)->len` 与 `IsAssignableFrom`；freelist 回收/分配时清零 header。 |
| <a id="bug-88fe07967490"></a>**A-H2** | `BlitF2/F3/F4` 在 `Explicit` / `Pack < 4` 结构体上 ABI 错乱 | [MetaBinding.cpp:342-368](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L342-L368) · [FastMetatable.cpp:968-986](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L968-L986) | `DetectAllFloatStructCount` 未拒绝 `EXPLICIT_LAYOUT` 和 `packingSize < 4`；在 ARM64/ARMv7-hf/x86-64 SysV 上 IL2CPP 生成 `union`/`pack(1)` 非 HFA，按浮点寄存器传递直接错乱崩溃。 | 拒绝 `EXPLICIT_LAYOUT` 并要求 `minimumAlignment == 4 && (packingSize == 0 \|\| packingSize >= 4)`。 |
| <a id="bug-16237d3a36e2"></a>**A-H3** | `zlua_vm_try_fast_call` 在 `retTag == 5` 路径先 `luaC_checkGC` 后更新 `L->top` | [5.3.3.patch:920-926](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L920-L926) | C 帧多返回值调用时，`luaC_checkGC` 触发的 `__gc` 终结器覆写已填充的 `nil` 槽位。 | 将 `L->top` 更新移至 `luaC_checkGC(L)` 之前。 |
| <a id="bug-b40708afce49"></a>**A-H4** | 4 参结构体构造快路径（`Vector4`/`Color`/`Quaternion`/`Rect`）成为死代码 | [5.3.3.patch:867-875](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L867-L875) · [FastMetatable.cpp:1278-1315](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1278-L1315) | `__call` 前置类型表使 4 参构造 `nargs == 5`，被第 874 行 `if (nargs > 4) return 0;` 永久拦截。 | 放宽至 `nargs <= 5`（至少对 `zlua_fast_call_struct_ctor`）。 |
| <a id="bug-deab2a6d9cc1"></a>**A-H5** | `FastMetatable` `extern "C"` 钩子中 `ExtractStringArg` 位于 `try/catch` 之外 | [FastMetatable.cpp:1162-1185](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1162-L1185) · [L1350-L1398](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L1350-L1398) | `String::NewUtf16` 抛托管异常（如 OOM）逃逸 C Lua 帧致 `std::terminate()`。 | 将 `ExtractStringArg` 移入 `try` 块内。 |
| <a id="bug-6a0b8ef2c07b"></a>**A-H6** | `xlua.release(obj)` 清空 `ud->obj` 但保留元表 -> Release 模式 SIGSEGV | [ObjectRegistry.cpp:368-383](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L368-L383) · [ObjectRegistry.h:38-44](ZLua~/zlua-runtime/marshal/ObjectRegistry.h#L38-L44) | `PopThis` 与 `FastMetatable` 仅有 Debug 断言无运行时判空，释放后任意成员/`tostring`/`#arr` 访问即解引用空指针。 | 在 `PopThis` 与 `FastMetatable` 读取处判空并抛 Lua 错误。 |
| <a id="bug-eb24c5037c12"></a>**A-H7** | `xlua.access`（IL2CPP）与 `xlua.private_accessible`（Mono）多处损坏 | [XLuaCompatLib.cpp:289-361](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L289-L361) · [PropertyEmitter.cs:51-52](Runtime/Mono/Emit/PropertyEmitter.cs#L51-L52) · [MetaBinding.cs:130-312](Runtime/Mono/Mt/MetaBinding.cs#L130-L312) | IL2CPP：`xlua.access` 装箱 struct 属性未解箱、实例属性缺 `null` 校验、读 `Nullable<T>` 堆越界读；Mono：`PropertyEmitter.Write` 硬编码 `nonPublic:false`、`{get; private set;}` 漏掉、私有事件/构造缺失。 | IL2CPP 补解箱/判空/`ret->klass` 与 `PushNullableValue`；Mono 传 `nonPublic:true` 并合并全部非公成员。 |
| <a id="bug-8d63354cca97"></a>**A-H8** | `XLua.RawObject` / `XLua.Cast.*` 在 C#→Lua Push 阶段提前解包 | [XLuaRawObject.cs:5-74](Runtime/Common/XLuaCompat/XLuaRawObject.cs#L5-L74) · [ObjectMarshal.cpp:54-74](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L54-L74) · [ObjectMarshal.cs:42-46](Runtime/Mono/Marshaling/ObjectMarshal.cs#L42-L46) | `CS.XLua.Cast.Float(1.5)` 返回 Lua 时即解包成普通 `number`，传入 C# `object` 或重载时丢失精确装箱类型。 | 移除 Push 解包，改在双后端 Lua→C# `Pop` 与重载解析中解包 `RawObject.Target`。 2026-12-11 补证：Win64 IL2CPP（Lua 5.5.0）与五版 Mono 的 14 个包装输入在 Lua 均为 userdata，调用 C# 的 object 形参和对应数值重载均保留类型和值。A-H8 的入栈场景维持通过；从 Lua 以 object 取回结果的原生差异见 agy-数值-01。[显式数值类型实测](CODEX-REIVEW/2026-12-11-agy审核-显式数值类型.md) |
| <a id="bug-9eb8f127e0ee"></a>**A-H9** | `uint64.*` 精度丢失与强转 UB（**Mono 实测复现**） | [XLuaCompatLib.cs:782-876](Runtime/Mono/Lvm/XLuaCompatLib.cs#L782-L876) · [XLuaCompatLib.cpp:596-677](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L596-L677) · [XLuaCompatInternalCalls.cpp:609-614](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L609-L614) | PUC Lua 5.1 实测 `uint64.tostring(uint64.parse("9007199254740993"))` 丢失最低位变成 `"9007199254740992"`；IL2CPP `ReadUInt64Arg` 将 `double >= 2^63` 经 `int64_t` 强转（UB 致全数坍塌）、`strtoull` 接受 `"-1"`、Mono `PopUInt64` 拒 Lua 5.3+ 负数位模式、`TableTryGetLong` 强转 `NaN`/`Inf` UB。 | 校验 `isfinite` 与边界、拒前导 `'-'`、避免 `int64_t` 中转；Lua 5.1 用精确 64 位表示，Lua 5.3+ 统一 64 位整数位模式往返。 |
| <a id="bug-30ddc756de15"></a>**A-H10** | 向 `List<T>` / `Dictionary<K,V>` 参数传 Lua table 静默构造空集合 | [ObjectMarshal.cpp:250-276](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp#L250-L276) · [ObjectMarshal.cs:219-222](Runtime/Mono/Marshaling/ObjectMarshal.cs#L219-L222) | 两者都有无参构造，落入 `PopulateObjectFromLuaTable` 导致 `obj:TakeList({1,2,3})` 收到 `Count == 0` 空集合。 | 与 `LuaTable.CastToType` 统一走集合元素填充路径。 **第六轮修前补证，派生集合子项。** 五版 Mono 中，普通列表形参计数 3，改为泛型派生列表形参即为 0；Cast、Get、带类型的 Call 及嵌套字段同样丢元素。派生字典和 SortedDictionary 也为空，原版 xLua 保留这批数据。第六轮仅测 Mono，第九轮 Player 见后文。[实测及源码定位](CODEX-REIVEW/2026-12-11-六七轮审核1-集合与协程.md) **第九轮补证，Win64 IL2CPP / Lua 5.4.8 也受影响。** 标准形参 Count 为 3，派生列表形参为 0；Cast、Get、带类型的 Call、派生字典、SortedDictionary 和嵌套字段均重现空集合。C# 直接构造的三个对照均非空。修复前固定副本。 [本轮实测](CODEX-REIVEW/2026-12-11-九十轮审核1-集合与配置原型.md) **派生集合子项已修复，待独立验收。** 五版 Mono 与 Win64 IL2CPP Release / Lua 5.1.5、5.4.8、5.5.0 均通过原集合夹具 16 项。派生列表按序得到 3,5,8，派生字典和 SortedDictionary 均保留两项，嵌套字段计数为 3/2；补测派生字典的 Get、业务形参、非泛型具体子类和重排泛型参数。其他平台、LuaJIT、HybridCLR、较高裁剪级别未测。[收尾夹具、源码及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改1.zip) |
| <a id="bug-fe7e41f77965"></a>**A-H11** | `XLuaFunction` / `XLuaTable` 漏包 `LuaScriptException -> XLua.LuaException` | [XLuaFunction.cs:68-329](Runtime/Common/XLuaCompat/XLuaFunction.cs#L68-L329) · [XLuaTable.cs:48-241](Runtime/Common/XLuaCompat/XLuaTable.cs#L48-L241) | IL2CPP 原生抛基类 `ZLua.LuaScriptException`，`fn.Call()`/`SetInPath` 等在 IL2CPP 下逃逸 `catch (XLua.LuaException)`（与 Editor Mono 不一致）。 | 所有 `XLuaFunction`/`XLuaTable` 边界统一走 `WrapLuaException`（或原生兼容 icall 直抛 `XLua.LuaException`）。 |
| <a id="bug-d5a0130ae821"></a>**A-H12** | `LoadString<MulticastDelegate>` / `Cast<MulticastDelegate>` 致 IL2CPP 原生 SIGSEGV | [XLuaEnv.cs:129](Runtime/Common/XLuaCompat/XLuaEnv.cs#L129) · [XLuaFunction.cs:310](Runtime/Common/XLuaCompat/XLuaFunction.cs#L310) · [MetadataUtil.cpp:941](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L941) | `MulticastDelegate` 通过 `IsSubclassOf(typeof(Delegate))` 检查，IL2CPP `GetDelegateInvoke` 返回 `nullptr` 致空指针解引用。 | 要求 `!typeof(T).IsAbstract && typeof(T).IsSubclassOf(typeof(MulticastDelegate))`，并在 `DelegateBridge::Resolve` 判空。 |
| <a id="bug-425468256a3c"></a>**A-H13** | `ResolveModule` 丢弃 `ref string filepath` 且空 `.lua`/BOM 报未找到；Mono 空串 `DoString("")` 垃圾报错 | [XLuaEnv.cs:311-368](Runtime/Common/XLuaCompat/XLuaEnv.cs#L311-L368) · [LuaDllExtension.cs:47-59](Runtime/Mono/Lvm/LuaDllExtension.cs#L47-L59) · [XLuaCompatRuntimeMono.cs:32-70](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L32-L70) | 调试器断点与堆栈拿不到 loader 改写后的真实路径；`byte[0]` 被后端转 `nil` 报 `module not found`；Mono `DoString("")` 失败不压错误消息。 | Loader 边界传递 `(bytes, resolvedChunkName)`，允许非 null `byte[0]`；Mono `LoadBuffer` 允许 0 字节。 **第四轮补证。** 显式改写 `ref filepath`、空脚本及 ZXLua 的 BOM 对照通过。未改写路径时，`r4.plain` 在原版 Editor 的调试名为 `@r4.plain`，ZXLua 五版 Mono 和真实 Editor 则为 `@r4/plain.lua`。该轮默认名差异待确认，彼时 Player 未测。[第四轮分项实测](CODEX-REIVEW/2026-12-11-四轮审核1-模块加载.md) **本包冻结时，默认调试名子项待产品裁决。** 选择一：保留 ZXLua 的 @r4/plain.lua，按文件路径匹配断点；选择二：跟随原版的 @r4.plain，按加载器收到的模块名匹配。二者可能影响调试器或源映射对名称的匹配。显式改写路径均为 @custom/path.lua，零字节模块均成功。五版 Mono、三版 Win64 Release 和原版复跑；未验证特定调试器。[收尾夹具、源码及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-修改1.zip) **默认调试名子项已修复，待独立验收。** 自定义加载器未改写时得到 @r4.plain，改写时得到 @custom/path.lua；带 @ 或 = 的显式名字原样保留。空脚本、UTF-8 BOM、仅 BOM、Resources 与 StreamingAssets 回退均通过。五版 Mono（Lua 5.1–5.5）及新建 Unity 2022.3.62f2 / Lua 5.5.0 Win64 IL2CPP Release 各通过 133/133，Player 安装、生成、构建、运行均退出 0。原版 xLua 2.1.16 复跑 125 项，与相应原版观察值一致。其他 Player 版本、平台、HybridCLR 未补测。[兼容补充、固定输入及原始日志](CODEX-REIVEW/2026-12-11-停审收尾-兼容补充.zip) |
| <a id="bug-865ca6b13dc8"></a>**A-H14** | 创建 `XLua.LuaEnv` 会覆盖原生模块加载器 + 多 `LuaEnv` 生命周期泄漏及 `Reset` 失效（**Mono 实测复现**） | [XLuaEnv.cs:19-55](Runtime/Common/XLuaCompat/XLuaEnv.cs#L19-L55) · [XLuaEnv.cs:280-309](Runtime/Common/XLuaCompat/XLuaEnv.cs#L280-L309) · [LuaAppDomain.cs:107-119](Runtime/Common/LuaAppDomain.cs#L107-L119) | Mono Lua 5.3 & 5.5 实测：先调 `LuaAppDomain.Initialize(loader)` 再 `new XLua.LuaEnv()` 会覆盖原 loader 致原模块报 `module not found`；`Dispose` 不恢复且永久 pin 已销毁对象；`Reset` 不刷新 `_global`。 | 链式保留原 loader 作为回退并在 `Dispose` 恢复；明确单活跃宿主并在 `Reset` 时失效/刷新句柄。 |
| <a id="bug-a3e2af6c5d59"></a>**A-H15** | `LuaTable.CastToType` IL2CPP 裁剪失效、原始类型静默返回默认值、嵌套表泄漏 ref、区域设置敏感 | [XLuaTable.cs:220-399](Runtime/Common/XLuaCompat/XLuaTable.cs#L220-L399) | `Activator.CreateInstance` 易被裁剪；`tbl.Cast<int>()` 静默返回 `0`；`CoerceValue` 未 `Dispose` 嵌套 `LuaTable`；`Convert.ChangeType` 缺 `InvariantCulture`。 | 拒原始/枚举/`Nullable`/抽象类型；`try/finally` 释放嵌套表；使用 `CultureInfo.InvariantCulture`。 |
| <a id="bug-19dfa6c57b47"></a>**A-H16** | `xluacompat.lua` 核心工具缺陷 + Mono `AddBuiltinLoader` 无 `try/catch` | [xluacompat.lua:148-185](ZLua~/lualib/xluacompat.lua#L148-L185) · [L259-L317](ZLua~/lualib/xluacompat.lua#L259-L317) · [L393-L422](ZLua~/lualib/xluacompat.lua#L393-L422) · [XLuaCompatRuntimeMono.cs:1052-1054](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1052-L1054) | `xlua.util.state` 覆写共享类 `setterTable` 并破坏属性读；`setfenv(0)` 覆盖模块自身 `_ENV`；Lua 5.2+ `coroutine.running()` 主线程判断失效且 `{...}` 截断 `nil` 后回调参数；Mono `initer` 抛错崩 Editor。 | 修复主线程判断与 `table.pack/unpack`、`setfenv`/`getfenv`/`state`；给 `AddBuiltinLoader` 加 `try/catch`。 **第七轮补证。** 五版 Mono 均保留立即和延后回调的 4 个位置、保留输入末尾 nil，主线程调用在业务函数执行前被拒绝；并发协程可逆序完成。此状态仅对应协程子项。[复跑结果](CODEX-REIVEW/2026-12-11-六七轮审核1-集合与协程.md) |
| <a id="bug-f75097caf344"></a>**A-H17** | Mono 与 IL2CPP 行为分裂：重载索引器、泛型构造语法、`__eq` 跨类型/装箱比较崩溃 | [MetaBinding.cs:1014-1038](Runtime/Mono/Mt/MetaBinding.cs#L1014-L1038) · [ConstructorEmitter.cs:33-80](Runtime/Mono/Emit/ConstructorEmitter.cs#L33-L80) · [MemberTableEmitter.cs:254-283](Runtime/Mono/Emit/MemberTableEmitter.cs#L254-L283) · [TypeRegistryCommon.cpp:964-966](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L964-L966) | Mono 丢失除首个外的重载索引器且不支持 `CS.System.Tuple(T1,T2)`；双端直绑 `op_Equality` 致 `vec3 == vec2` 或 `box(v1) == box(v2)` 抛参数异常。 | Mono 补全重载索引器与兄弟泛型构造；`__eq` 类型不匹配返回 `false` 且不覆写 `ByObjInstanceMt.__eq`。 |

---

## A-Medium（14 项）与 A-Low（6 项）

- <a id="bug-791698b8d4bb"></a>**A-M1（Mono 实测复现）**：一次 `LuaTable.Get<int>` 对带 `__index` 元方法的表触发两次 `__index`（[XLuaTable.cs:24-78](Runtime/Common/XLuaCompat/XLuaTable.cs#L24-L78) 快路径返回 `bool` 混淆 `nil` 与类型不匹配，回退路径重复查表；应改三态返回值保留首次结果）。
- <a id="bug-3100372b5d0c"></a>**A-M2**：`LuaTable.ForEach<TKey, TValue>` 未按 `TValue` 过滤（[XLuaTable.cs:152-173](Runtime/Common/XLuaCompat/XLuaTable.cs#L152-L173)），且 IL2CPP `TableGetKeysInternal`/`TableGetEntriesInternal`（[XLuaCompatInternalCalls.cpp:1129-1203](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1129-L1203)）在值转换抛异常时永久泄漏剩余注册表引用（加 RAII 守卫并同步过滤键值类型）。
- <a id="bug-021c53d222d7"></a>**A-M3**：`LuaFunction.Func<TResult>` 快路径未排除 `decimal` 与含嵌套集合 POCO，且 `nil`/无返回值在 Mono/xLua 返回 `0` 但在 IL2CPP 快委托抛类型错（[XLuaFunction.cs:170-294](Runtime/Common/XLuaCompat/XLuaFunction.cs#L170-L294)）。
- <a id="bug-011f82f23b52"></a>**A-M4**：`DoString`/`LoadString`/`SetEnv`/`SetMetaTable` 未校验传入的 `LuaTable` 是否已 `Dispose`（[XLuaEnv.cs:103](Runtime/Common/XLuaCompat/XLuaEnv.cs#L103)、[XLuaFunction.cs:329](Runtime/Common/XLuaCompat/XLuaFunction.cs#L329)、[XLuaTable.cs:217](Runtime/Common/XLuaCompat/XLuaTable.cs#L217)）。
- <a id="bug-2a107cbb371e"></a>**A-M5**：`xlua.load_assembly` 误清空用户通过 `LuaEnv.Alias` 注册的别名（[XLuaCompatLib.cpp:114-125](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L114-L125)、[MetadataUtil.cpp:252-265](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L252-L265)），且 `CS.*` 永久负缓存使后续 `load_assembly`/`Alias` 失效（[xluacompat.lua:21-36](ZLua~/lualib/xluacompat.lua#L21-L36)）。**12 月 11 日复核 ✅ 已补齐修复**：`ZLua~/lualib/xluacompat.lua` 的 `__zlua_xlua_clear_ns_cache(alias_path)` 现除清理未解析占位符外，亦按点分路径精确清除 `CS` 根表上该别名先前已解析的缓存条目；`XLuaEnv.Alias` 直接传入 `alias` 调用并已同步重生成 `BuiltinScripts.inc`。Mono（Lua 5.5/5.3/5.1）与真实 Unity 2022.3.62f2 IL2CPP Release Player 均已实测顶层别名与点分别名从 `string` 改绑到 `int` 后 `CS.<alias>` 立即生效。[XLuaEnv.Alias](Runtime/Common/XLuaCompat/XLuaEnv.cs) · [Lua 侧缓存失效](ZLua~/lualib/xluacompat.lua) · [原生嵌入](ZLua~/zlua-runtime/generated/BuiltinScripts.inc)
- <a id="bug-34eb0888cf4a"></a>**A-M6**：`xlua.tofunction` 每次调用后未 `luaL_unref` 永久泄漏一个 `LUA_REGISTRYINDEX` 引用（[XLuaCompatLib.cpp:529-549](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L529-L549)）。
- <a id="bug-ce9a658e6596"></a>**A-M7**：`xlua.setmetatable`/`xlua.metatable_operation` 在 `ZLUA_FAST_METATABLE == 1` 下直接 `lua_rawset` 未刷新/反密封 VM 缓存导致覆盖 `__index`/`__newindex` 静默失效，且对 `Nullable<T>` 返回 `nil` 元表崩溃（[XLuaCompatLib.cpp:483-527](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L483-L527)、[5.3.3.patch:299-478](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L299-L478)）。
- <a id="bug-914c78eba494"></a>**A-M8**：`ObjectRegistry::CastInPlace` 多视图缓存误驱逐、异常撕裂及 `Nullable<T>` 剥离 `__gc` 永久泄漏 GC Root；Mono `xlua.cast(byVal, T)` 意外装箱（[ObjectRegistry.cpp:342-366](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L342-L366)、[ObjectRegistry.cs:303-314](Runtime/Mono/Marshaling/ObjectRegistry.cs#L303-L314)、[XLuaCompatLib.cs:333-347](Runtime/Mono/Lvm/XLuaCompatLib.cs#L333-L347)）。
- <a id="bug-8a660431ca00"></a>**A-M9**：IL2CPP `MetaBinding::EnablePrivateAccessible` 跳过已有公开构造/同名公开方法的私有重载（[MetaBinding.cpp:2025-2060](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L2025-L2060)）。
- <a id="bug-a0690205609c"></a>**A-M10**：1-arg O(1) 重载分发忽略 `marshalType != Default`（[MetaBinding.cpp:1414-1493](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1414-L1493)）。
- <a id="bug-f8d7cfbf8fd0"></a>**A-M11**：`zlua_fast_tbl_get/set_*` 对 41..127B ASCII key 每次分配未回收 `LUA_TLNGSTR` 且无 `luaC_checkGC`，写路径漏调 `invalidateTMcache`（[5.3.3.patch:609-737](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L609-L737)、[XLuaCompatInternalCalls.cpp:532-855](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L532-L855)）。
- <a id="bug-cd5870c7fd9a"></a>**A-M12（Mono 实测复现）**：Lua 5.1 无法用 `pairs` 遍历 C# 数组/可枚举对象（报错 `table expected, got userdata`，缺 `__pairs` polyfill）、Mono 缺 ByVal `pairs` 且 `shouldUnbox` 锁死首元素（[TypeRegistryCommon.cs:294](Runtime/Mono/Mt/TypeRegistryCommon.cs#L294)、[xluacompat.lua:202-254](ZLua~/lualib/xluacompat.lua#L202-L254)）；同时 `GetInPath`/`SetInPath` 拒 userdata 中间节点且 Mono 用 ANSI `lua_pushstring` 破坏 UTF-8 路径（[XLuaCompatRuntimeMono.cs:685-730](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L685-L730)）。 **第十三轮补证，路径子项在本次工作树实测通过。** UTF-8 键及经过 C# 对象的点分路径读写均通过，五版 Mono 和 Lua 5.5.0 Win64 IL2CPP Release 各 29/29。原版 xLua 2.1.16 反射构建支持取回/替换路径末端的 C# 对象，由路径继续进入其属性或字段时有 5 项差异。原版及五版 Mono 的 7 个直接访问对照均通过。此结论限于路径子项。[逐例实测](CODEX-REIVEW/2026-12-11-codex代码审核2-订单路径.md)
- <a id="bug-13e6f3f36d5c"></a>**A-M13**：Mono 兼容细节缺口：事件静态冒号/ByVal 丢回写/继承静态事件（[MemberTableEmitter.cs:183-221](Runtime/Mono/Emit/MemberTableEmitter.cs#L183-L221)）、`FunctionCall` 对 `typeof(void)` 错位（[XLuaCompatRuntimeMono.cs:892](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L892)）、`ObjectMarshal` 拒绝 `UserData` 转 `LuaBase`（[ObjectMarshal.cs:94](Runtime/Mono/Marshaling/ObjectMarshal.cs#L94)）、`typeof("...")` 忽略别名/嵌套类、非 ZLua userdata 在 `PopUntypedValue` 抛异常。 2026-12-11 第三轮按原编号重开 `void` 首项。返回 13、29 并传 `[void,int,int]` 时，五版 Mono 均得到 `[null,29,null]`；修复后应与原版一致得到 `[13,29]`。 **void 首项验收通过**。五版 Mono、Win64 IL2CPP Release 5.1/5.4/5.5、原版 xLua 2.1.16 的 [void,int,int] 均得 13、29，ZXLua 双 out 委托次序通过。其余 A-M13 子项沿用原记录，其他平台和 5.2/5.3 Player 未测。[修复自测](CODEX-REIVEW/2026-12-11-三轮XLua修复.zip) 独立复验在五版 Mono 和三版 Win64 Player 各通过 34 个原断言、4 组相邻用例及 7 个新增断言。混合返回类型及双 out 的两组值均按顺序，类型数组保持原值；验收限 void 首项。 [三轮独立验收](CODEX-REIVEW/2026-12-11-三轮XLua独立验收.md)・[独立证据](CODEX-REIVEW/2026-12-11-三轮XLua独立验收证据.zip) **第八轮补证。** 由派生类型订阅继承的静态事件，基类发出订单 6，再从基类退订，派生类发出订单 7；五版 Mono 与原版 xLua 2.1.16 都仅收到 6。重复订阅、跨发布者、回调中退订及另外的事件对照也符合预期，十项逐一核对；此轮未测 Player、静态冒号或值类型回写。[第八轮事件实测](CODEX-REIVEW/2026-12-11-八轮审核1-事件订阅.md)。
- <a id="bug-2031d4e2853c"></a>**A-M14（Mono 实测复现）**：Lua 5.5 下 `GcPause` / `GcStepmul` 调参静默失效（设置 `144` 后读回 `200`）。两个后端均使用旧 `collectgarbage("setpause")` / `"setstepmul"` 选项并在失败时返回固定 `200`，未适配 Lua 5.5 的 `collectgarbage("param", "pause"/"stepmul", data)` 接口（[XLuaCompatRuntimeMono.cs:1005-1022](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs#L1005-L1022)、[XLuaCompatInternalCalls.cpp:1327-1337](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp#L1327-L1337)）。
- <a id="bug-8876e4aa96b0"></a>**A-L1**：[XLuaBase.cs:59-88](Runtime/Common/XLuaCompat/XLuaBase.cs#L59-L88) `Equals`/`GetHashCode` 在 `Dispose` 后违反自反性与哈希不变性（破坏 `HashSet`/`Dictionary` 移除）。 **第十四轮补证。** 五版 Mono 与 Lua 5.1.5 Win64 IL2CPP 中，表句柄释放后自比较仍为真、哈希不变，原 HashSet 可删除该键；八个相邻的别名、表与函数身份用例也通过。原版 v2.1.16 反射构建的释放后哈希发生变化。 [本轮实测](CODEX-REIVEW/2026-12-11-十三至十五轮审核1-集合与数值读取.md)。
- <a id="bug-051c5d7a3c36"></a>**A-L2**：[XLuaTable.cs:470-565](Runtime/Common/XLuaCompat/XLuaTable.cs#L470-L565) `XLuaCompatFastHooks` 过度 `public` 可变字段且与 `TypedAccess` 静态构造存在时序耦合（应改 `internal`）。
- <a id="bug-3ecc74433399"></a>**A-L3**：[XLuaSignatureLoader.cs:8-52](Runtime/Common/XLuaCompat/XLuaSignatureLoader.cs#L8-L52) 缺空检查、硬编码 128 字节签名长度（拒 2048-bit RSA）、未实现 `IDisposable`。
- <a id="bug-1a6efe5c02d8"></a>**A-L4**：[XLuaAttributes.cs:95-98](Runtime/Common/XLuaCompat/XLuaAttributes.cs#L95-L98) `HotfixDelegateAttribute` 为 `internal`，独立 `.asmdef` 下用户代码引用报 `CS0122`（应改 `public`）。
- <a id="bug-2d35f14c80d8"></a>**A-L5**：[XLuaCompatLib.cpp:469-475](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L469-L475) `xlua.get_generic_method` 每次向永久 `LuaMetadataAlloc` 泄漏内存；[StructMarshal.cpp:113-222](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L113-L222) 覆写 `readonly` 字段并重复调用覆盖虚 setter。
- <a id="bug-bdde7252f775"></a>**A-L6**：[5.3.3.patch:85-97](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L85-L97) V3 blittable `Udata` 跳过 `luaC_checkfinalizer` 且紧急 GC 不排空 `zlua_ud_freelist`。

---

## Part B：ZLua 原生核心问题清单（上游 `focus-creative-games/zlua` `53c47d0`，共 58 项）

## B-Critical（19 项 — IL2CPP 运行时 / Mono 运行时 / Lua VM 补丁 / Editor CodeGen）

<a id="bug-890613152cac"></a>

### B-C1. Full Generic Sharing (FGS) 全线 ABI 错乱（属性/方法/虚调用/事件/构造桩）
- **位置**：[PropertyBridge.cpp:804-805](ZLua~/zlua-runtime/bridge/PropertyBridge.cpp#L804-L805) · [PropertyBridgeTemplates.h:336,355](ZLua~/zlua-runtime/bridge/PropertyBridgeTemplates.h#L336) · [MethodBridge.cpp:255-266](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L255-L266) · [MethodBridge.h:51-52](ZLua~/zlua-runtime/bridge/MethodBridge.h#L51-L52) · [MethodBridgeCodegen.cs:246-278](Editor/CppCodeGen/MethodBridgeCodegen.cs#L246-L278) · [PropertyBridgdeCodegen.cs:196-259](Editor/CppCodeGen/PropertyBridgdeCodegen.cs#L196-L259)
- **根因**：`PropertyBridge.cpp:804-805` 硬编码 `getterHasFullGenericSharing = false; setterHasFullGenericSharing = false;` 使 ~150 行 FGS 分发器成为死代码；即便开启，`PropertyBridgeTemplates.h:336,355` 对引用类型属性传 `{&value}` 而非 `{value}` 给 `invoker_method`（写入栈地址）；`MethodBridge` / `FastMetatable` / `MetaBinding` / CodeGen 均未检测 `HasFullGenericSharingSignature`。
- **修复建议**：所有直接/快路径/生成桩前检测 `HasFullGenericSharingSignature` 并路由至 `invoker_method`；修正 `PropertyBridgeTemplates.h` 引用参数为 `{value}`。

<a id="bug-53a4aa0901a4"></a>

### B-C2. Lua 5.1–5.5 全版本 VM 补丁 `StkId`（`val`/`key`/`obj`）Use-After-Free
- **位置**：[5.5.0.patch:128-164](ZLua~/patches/lua/lua-5.5/5.5.0.patch#L128-L164) · [5.4.7.patch:173-183](ZLua~/patches/lua/lua-5.4/5.4.7.patch#L173-L183) · [5.3.3.patch:344-408](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L344-L408) · [5.2.4.patch:180-235](ZLua~/patches/lua/lua-5.2/5.2.4.patch#L180-L235) · [5.1.2.patch:208-365](ZLua~/patches/lua/lua-5.1/5.1.2.patch#L208-L365)
- **根因**：Lua 5.5 调 `zlua_vm_call_getter` 后直接解引用未恢复 `val`；Lua 5.1–5.5 `luaV_finishget` 调 `idx_tm` 后读取未恢复 `val` 和 `key`（`L->stack` 重分配即悬垂）；Lua 5.1 `zlua_vm_call_getter/setter` 先 `luaD_checkstack` 再拷贝栈上 `obj`/`val`。
- **修复建议**：调用前 `savestack`/`restorestack` 恢复 `val` 并值拷贝 `key`；Lua 5.1 先拷入 `EXTRA_STACK` 再 `luaD_checkstack(L, 0)`。

<a id="bug-c64bfdf1d6bb"></a>

### B-C3. C++ UB：`longjmp`（`lua_error`/`luaL_error`）逃逸出活跃 `catch (Il2CppExceptionWrapper&)` 及 RAII 析构器
- **位置**：[LuaException.h:38-47](ZLua~/zlua-runtime/utils/LuaException.h#L38-L47) · [LuaException.cpp:94-111](ZLua~/zlua-runtime/utils/LuaException.cpp#L94-L111) · [FastMetatable.cpp:432-436](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L432-L436) · [LuaEnv.cpp:107-133](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L107-L133) · [TypeRegistryArray.cpp:64-287](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L64-L287) · [TypeRegistryCommon.cpp:107-760](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L107-L760) · [AssemblyRegistry.cpp:54-99](ZLua~/zlua-runtime/mt/AssemblyRegistry.cpp#L54-L99) · [XLuaCompatLib.cpp:117-668](ZLua~/zlua-runtime/lvm/XLuaCompatLib.cpp#L117-L668)
- **根因**：Lua 按纯 C 编译（`longjmp`），在 `catch` 内直接 `lua_error` 在 Itanium ABI（iOS/Android/macOS/Linux/WebGL）跳过 `__cxa_end_catch()` 破坏 EH 异常链；在 `ZLUA_TRY_BEGIN()` 内调 `luaL_error`/`luaL_check*`/`lua_call` 跳过 `~StructPayloadCallScope` 与 `std::string`/`std::vector` 析构，持续泄漏 `StructRegistry::g_callDepth` 阻塞 `ByValPayloadPool` 回收。
- **修复建议**：`catch` 内仅捕获 `Il2CppException*`，离开 `try/catch` 及所有 RAII 作用域后再调用 `lua_error`；`ZLUA_TRY_BEGIN()` 内禁止直调 `luaL_error`/`luaL_check*`/`lua_call`。

<a id="bug-37a07ff3b63b"></a>

### B-C4. 多个 `lua_CFunction` 入口缺少异常边界，C++/IL2CPP 异常穿透 C Lua VM 帧致 `std::terminate()`
- **位置**：[TypeRegistryCommon.cpp:764,865,908](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L764) · [TypeRegistryArray.cpp:237,249](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L237) · [LuaEnv.cpp:107](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L107)
- **修复建议**：全部套用安全异常捕获边界（配合 `B-C3` 修复）。

<a id="bug-1f78ebe9ff2d"></a>

### B-C5. `ref` / `OpaqueValue` 返回值的 C++ 栈 UAF 与永久泄漏
- **位置**：[MethodBridge.cpp:167-195](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L167-L195) · [OpaqueValueMarshal.cpp:82-86](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L82-L86) · [MarshalMeta.cpp:712-715](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L712-L715)
- **根因**：`DefaultInvokeLuaMethod` 把 `alloca` 栈缓冲 `ret` 地址直接登记进 `s_opaqueParameterDataStack` 且无 `OpaqueParameterScope` 清理，返回后悬垂并永久泄漏（对 `ref T` 还误存 `&ptr_on_stack`）。

<a id="bug-37c07fc7740d"></a>

### B-C6. 尾部孤立 UTF-16 高代理项触发 `utf8::unchecked::utf16to8` 堆越界读/崩溃
- **位置**：[StringMarshal.cpp:170](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L170)
- **根因**：C# 字符串末尾为单个未配对高代理项（如 `"\uD800"`）时，`utf8::unchecked::utf16to8` 越过 `end` 无限读堆直至崩溃/OOM。

<a id="bug-458482fd4200"></a>

### B-C7. 双后端对 `lightuserdata` / 外部 userdata / 错误 `this` 未校验致空指针或野指针 SIGSEGV
- **位置**：[ObjectRegistry.cpp:334-335](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L334-L335) · [StructMarshal.h:71-72](ZLua~/zlua-runtime/marshal/StructMarshal.h#L71-L72) · [InstanceTarget.h:44-93](ZLua~/zlua-runtime/mt/InstanceTarget.h#L44-L93) · [ZLuaLib.cpp:75-82](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L75-L82) · [ObjectRegistry.cs:231-335](Runtime/Mono/Marshaling/ObjectRegistry.cs#L231-L335) · [StructMarshal.cs:72-81](Runtime/Mono/Marshaling/StructMarshal.cs#L72-L81)
- **根因**：`lua_touserdata`/`lua_isuserdata` 对 `lightuserdata` 均放行；未校验外部 C 库 userdata（如 `io.stdout`）元表/魔数/长度；`PopThis` 在 `arr.get(0)` / 点调用漏 `self` 时解引用 `null`，且未验 `self->klass` 兼容性。

<a id="bug-cb4fe2e3b54f"></a>

### B-C8. 双后端弱值表（`__mode = "v"`）混用 `luaL_ref`/`luaL_unref` 致 Freelist 环路损坏与存活对象误驱逐
- **位置**：[ObjectRegistry.cpp:179-398](ZLua~/zlua-runtime/marshal/ObjectRegistry.cpp#L179-L398) · [ObjectRegistry.cs:164-170](Runtime/Mono/Marshaling/ObjectRegistry.cs#L164-L170) · [L418-L463](Runtime/Mono/Marshaling/ObjectRegistry.cs#L418-L463)
- **根因**：弱值被 GC 清除后 `luaL_ref` 复用旧槽位，旧 userdata `__gc` 随后按 `(obj, viewKlass)` 无条件删表并二次 `luaL_unref` 制造 freelist 环路并驱逐新存活 userdata；IL2CPP `Push` 还在 `AttachObjectMetatable` 前先注册 `s_objectSlots`，异常时永久泄漏 GC Root。

<a id="bug-c97b7e5de39e"></a>

### B-C9. HybridCLR `ZLuaEnsureInvokable` 整段被注释，未初始化热更解释器方法调用崩溃
- **位置**：[HybridCLRCompatible.h:101-140](ZLua~/zlua-runtime/HybridCLRCompatible.h#L101-L140) · [MethodBridge.h:51-52](ZLua~/zlua-runtime/bridge/MethodBridge.h#L51-L52)
- **根因**：`hybridclr::InitAndGetInterpreterDirectlyCallMethodPointer(method)` 被注释，`ZLuaRequiresGenericInvoke` 未初始化时返回 `false`，直接调用未初始化解释器指针或热更虚重写方法崩溃。

<a id="bug-79cf78daf4ec"></a>

### B-C10. `DelegateMarshal` 硬编码 `sizeof(MethodInfo)+24` 堆越界读 + FGS 委托 `Resolve`/`out`/`UnpackedValues` 损坏
- **位置**：[DelegateMarshal.cpp:53-60](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L53-L60) · [L255-L336](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L255-L336) · [DelegateBridgeCodgen.cs:367-400](Editor/CppCodeGen/DelegateBridgeCodgen.cs#L367-L400)
- **根因**：盲拷 `+24` 跨 Unity 版本越界读；FGS 反射委托仍强行调 `DelegateBridge::Resolve` 抛错；`out string` 错解 `T**` 崩；`UnpackedValues` 错算 `PCall` 槽数。

<a id="bug-5d3728dd4e6d"></a>

### B-C11. `OpaqueValueMarshal` 协变 `ref` 破坏类型安全、值类型按位 reinterpret 为 `Il2CppObject*` 及缺 GC 写屏障
- **位置**：[OpaqueValueMarshal.cpp:88-229](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L88-L229)

<a id="bug-679eb3e204c9"></a>

### B-C12. `MetaBinding::RegisterGenericMethodGroup` 派生泛型方法遮蔽基类字段/属性时破坏 Tagged Union
- **位置**：[MetaBinding.cpp:948-960](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L948-L960) · [L1609-L1614](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1609-L1614)

<a id="bug-99a48feb1748"></a>

### B-C13. 元数据越界读：`ReadDeclaredMarshalTypeFromToken` 误调 `il2cpp::vm::Method::GetParameterToken(method, -1)`
- **位置**：[MetadataUtil.cpp:1425,1497](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1425)
- **根因**：应调封装函数 `MetadataUtil::GetParameterToken`，却误调原生 `il2cpp::vm::Method::GetParameterToken(method, -1)`，在每个非 void 方法绑定时越界读前一方法参数 token 或数组前内存。

<a id="bug-a98e741422c3"></a>

### B-C14. Editor CppCodeGen 三处致命生成缺陷
- **位置**：[CodegenCommon.cs:353-356](Editor/CppCodeGen/CodegenCommon.cs#L353-L356)（所有 `byref`/`OpaqueValue` 参数硬编码栈索引 `-1`） · [CodegenCommon.cs:207,222-225](Editor/CppCodeGen/CodegenCommon.cs#L207)（委托返回绑 `ByVal` `nil` 元表致 `__call`/`__gc` 失效并永久漏 GC Root） · [PropertyBridgdeCodegen.cs:56-69](Editor/CppCodeGen/PropertyBridgdeCodegen.cs#L56-L69)（`dnlib` `Parameters.Count` 含 `this` 致跳过全部实例属性，应改 `MethodSig.Params.Count`）

<a id="bug-8ca4e5f076bb"></a>

### B-C15. [Mono 核心] `ByValInstanceOps` & `PointerMethodInvoker` 生成非法 IL `unbox.any T`（`Nullable<T>` 崩溃）
- **位置**：[ByValInstanceOps.cs:186-210](Runtime/Mono/Emit/ByValInstanceOps.cs#L186-L210) · [PointerMethodInvoker.cs:122-150](Runtime/Mono/Emit/PointerMethodInvoker.cs#L122-L150)

<a id="bug-236769228e65"></a>

### B-C16. [Mono 核心] `LuaEnv.Dispose()` 在 `lua_close()` 前销毁 `ClosurePin` & `~LuaEnv()` 终结器线程抛异常
- **位置**：[LuaEnv.cs:356-424](Runtime/Mono/Lvm/LuaEnv.cs#L356-L424) · [ClosurePin.cs:96-115](Runtime/Mono/Lvm/ClosurePin.cs#L96-L115)

<a id="bug-808961a7408b"></a>

### B-C17. [Mono 核心] `StructOpaqueScope.EncodeHandle` 32,767 次调用后触发 LuaJIT 47-bit Panic 且 32 位溢出
- **位置**：[StructOpaqueScope.cs:34,69-91](Runtime/Mono/Marshaling/StructOpaqueScope.cs#L34)

<a id="bug-d60169875d39"></a>

### B-C18. [Mono 核心] `AssemblyRegistry` 托管回调直调 `LuaDll.luaL_checkstring` 跨托管帧 `longjmp`
- **位置**：[AssemblyRegistry.cs:78,124](Runtime/Mono/Mt/AssemblyRegistry.cs#L78)

<a id="bug-1d4c22f9528f"></a>

### B-C19. [Mono 核心] 默认配置（未设 `ZLUA_LUA_*` 宏）无法创建 `LuaEnv`（Mono 实测复现）
- **位置**：[LuaDllName.cs:48](Runtime/Mono/Lvm/LuaDllName.cs#L48) · [LuaDll.cs:58](Runtime/Mono/Lvm/LuaDll.cs#L58) · [LuaConsts.cs](Runtime/Mono/Lvm/LuaConsts.cs) · [EmmyLuaDebugger.cs](Runtime/Mono/Lvm/EmmyLuaDebugger.cs)
- **根因**：新工程未设置 `ZLUA_LUA_*` 版本宏时，`LuaDllName` 的 `#else` 默认加载 `lua55.dll`，而 `LuaDll`、`LuaConsts`、`EmmyLuaDebugger` 的 `#else` 分别落入非 5.5（导入 `luaL_openlibs`）/ 5.3–5.4 / 5.3。随包 `lua55.dll` 仅导出 `luaL_openselectedlibs`，首次执行 `new XLua.LuaEnv()` 即抛出 `EntryPointNotFoundException`。
- **修复建议**：所有 Mono 文件共用同一套默认版本判定宏。

---

## B-High（19 项 — IL2CPP 运行时 / Mono 运行时 / Editor & 构建链）

| 编号 | 模块 | 问题摘要 | 关键位置 | 修复要点 |
| :--- | :---: | :--- | :--- | :--- |
| <a id="bug-aec25cd69664"></a>**B-H1** | 双后端 | Lua 5.3+ `zlua_to_int64`/`PrimitiveMarshal` 把非整浮点(`1.5`)/`Inf`/`NaN` 静默变 `0` + 浮点强转 UB + `LuaCompatible.h:152` 误劫持 `luaL_tolstring` | [LuaCompatible.h:75-152](ZLua~/zlua-runtime/LuaCompatible.h#L75-L152) · [PrimitiveMarshal.h:67-222](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.h#L67-L222) · [PrimitiveMarshal.cs:52-162](Runtime/Mono/Marshaling/PrimitiveMarshal.cs#L52-L162) | 改用 `lua_tointegerx` + `isfinite`/边界检查；`luaL_tolstring` polyfill 仅限 `< 502 \|\| LUAJIT`。 |
| <a id="bug-16b00720ccb3"></a>**B-H2** | IL2CPP | 多处缺少/延迟 GC 写屏障（Incremental GC 下 UAF） | [MetaBinding.cpp:668](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L668) · [ArrayMarshal.cpp:146-345](ZLua~/zlua-runtime/marshal/ArrayMarshal.cpp#L146-L345) · [StructMarshal.cpp:122-159](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L122-L159) · [OpaqueValueMarshal.cpp:215-229](ZLua~/zlua-runtime/marshal/OpaqueValueMarshal.cpp#L215-L229) | 每次引用写入立即调用 `SetWriteBarrier`/`GenericStore`。 |
| <a id="bug-f9aca38c5ab4"></a>**B-H3** | IL2CPP | 继承静态成员跳过基类 `.cctor` + `FieldBridge` 对 `[ThreadStatic]` (`offset == -1`) 越界读写 | [FieldBridge.cpp:29-33](ZLua~/zlua-runtime/bridge/FieldBridge.cpp#L29-L33) · [MetaBinding.cpp:1260-1266](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1260-L1266) · [FastMetatable.cpp:373-387](ZLua~/zlua-runtime/mt/FastMetatable.cpp#L373-L387) | 对 `field->parent` 执行 `Runtime::ClassInit`；`THREAD_STATIC_FIELD_OFFSET` 走 `Field::StaticGetValue/SetValue`。 |
| <a id="bug-e94219dea8b9"></a>**B-H4** | 双后端 | 多维数组缺逐维越界检查可读写错误元素 + 非零下界一维数组 (`T[*]`) 错判/转换崩溃 | [TypeRegistryArray.cpp:71-100](ZLua~/zlua-runtime/mt/TypeRegistryArray.cpp#L71-L100) · [ZLuaLib.cpp:271,396](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L271) · [TypeRegistryCommon.cpp:1068](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L1068) · [ArrayMarshal.cs:130-327](Runtime/Mono/Marshaling/ArrayMarshal.cs#L130-L327) | 展平前逐维校验下界与长度（如 `2×3` 数组中 `(0,3)` 不得映射为 `(1,0)`）；1D 有界数组用 `GetBoundedArrayClass` 且不进 `SZARRAY` 快路径；Mono 不把 `T[*]` 强转 `T[]`。 **有界一维数组导出子项已修复，待独立验收。** 本轮由协调人按保留 Mono 现有调用的原则确定：双端均按 T[*] 实际下界顺序导出为从 1 编号的 Lua 序列，矩形多维数组仍按原约定拒绝。 正常货位下界 4、长度 3 时，五版 Mono 的 zlua.to_table 返回 {12,14,16}，Lua 5.5.0 Win64 IL2CPP 报需要 szarray。两端均正确读取边界，并拒绝对此数组调用 to_bytes。[数组实测](CODEX-REIVEW/2026-12-11-agy代码审核-业务数组导出.md) **正常创建与双向读写补证通过。** 五版 Mono 和 Lua 5.5.0 Win64 IL2CPP 均能创建下界 4 的整型一维货位，再用实际货位读写；二维正、零、负原点的所有合法格子也均按预期读回。[货位实测](CODEX-REIVEW/2026-12-11-agy代码审核-货位数组创建.md) 修改3 复跑：下界 4、上界 6 的合法货位双端均可读取。`to_table(szarray)` 的参数名限定 szarray，数组指南仅示例 `T[]`；对 `T[*]` 的处理尚缺明文。修前记录保留上述差异，现行约定是两端均导出 Lua 序列 `12,14,16`。[对照记录](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip) 修改2补充自测：公开 to_table 接受秩为 1 的有界数组。五版 Mono 与新建 Win64 IL2CPP Lua 5.5.0 Release（两次）数组各 25/25。货位 4 至 6 均得 Lua 键 1 至 3 对应 12、14、16；负下界、独立副本、空有界数组、含 nil 的引用元素和结构体均通过。普通向量正常，矩形数组拒绝 to_table，有界与矩形数组拒绝 to_bytes。安装、生成、构建及两次 Player 均退出 0；安装目录两份原生源码与交付哈希一致。未测其他原生 Lua 版本、平台及 HybridCLR。[补充包、固定源码及逐项日志](CODEX-REIVEW/2026-12-11-停审收尾-有界数组及默认参数补充.zip)。 |
| <a id="bug-bebc58037a52"></a>**B-H5** | 双后端 | `Nullable<T>` 缺陷：`PushByType` 漏解包、默认参数 4B 堆越界读、构造损坏、Mono 委托 `nil` 变 `0` | [TypedMarshal.cpp:110-128](ZLua~/zlua-runtime/marshal/TypedMarshal.cpp#L110-L128) · [MetaBinding.cpp:332-337](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L332-L337) · [TypeRegistryValueType.cpp:260-261](ZLua~/zlua-runtime/mt/TypeRegistryValueType.cpp#L260-L261) · [CSharpToLuaBridgeExpressionBuilder.cs:515-619](Runtime/Mono/DelegateImpl/CSharpToLuaBridgeExpressionBuilder.cs#L515-L619) | 补全 `klass->nullabletype`、按字段偏移构造默认 `Nullable<T>`、Mono 返回先查 `lua_isnil`。 |
| <a id="bug-e4bd343f8585"></a>**B-H6** | 双后端 | 泛型方法膨胀与约束错误（`zlua.inflate` 对 struct 传 `isByVal=false`、`IL2CPP_TYPE_VAR` 错索引、32 参栈溢出） | [MetaBinding.cpp:1945](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1945) · [MetadataUtil.cpp:1663-1751](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1663-L1751) · [ZLuaLib.cpp:223-234](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L223-L234) · [MetaBinding.cs:950](Runtime/Mono/Mt/MetaBinding.cs#L950) | 区分 ByVal/ByObj 膨胀；修正 `class_inst`/约束膨胀/`new()` 拒抽象类；`ZLuaMakeGenericType` 改动态缓冲。 |
| <a id="bug-51100f690f53"></a>**B-H7** | IL2CPP | 直调 `GlobalMetadata::GetCustomAttributeTypeToken` 绕过 `MetadataCache`（破坏 HybridCLR 热更 `[LuaMarshalAs]`） | [MetadataUtil.cpp:1783](ZLua~/zlua-runtime/utils/MetadataUtil.cpp#L1783) · [MarshalMeta.cpp:461,502](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L461) | 统一改调 `il2cpp::vm::MetadataCache::GetCustomAttributeTypeToken`。 |
| <a id="bug-2dc32e1b7674"></a>**B-H8** | CodeGen | `MarshalMetaUtil` 从声明类而非参数类型读 `[LuaMarshalAs]` + 生成桩忽略 XML `MarshalAs` | [MarshalMetaUtil.cs:203-209](Editor/CppCodeGen/MarshalMetaUtil.cs#L203-L209) · [MethodBridge.cpp:223-240](ZLua~/zlua-runtime/bridge/MethodBridge.cpp#L223-L240) | 检查 `paramDef.Type` 的 `TypeDef`，并在 `HasNonDefaultMarshalAs` 查 `MarshalAsXmlTable`。 |
| <a id="bug-c27ab19f7845"></a>**B-H9** | CodeGen | 指针签名 `IntPtr`/`UIntPtr` 不一致编译失败 + 空 struct / `Explicit` 布局生成 C++ ABI 错配 | [MethodBridgeCodegen.cs:78,173](Editor/CppCodeGen/MethodBridgeCodegen.cs#L78) · [MetaUtil.cs:126,385](Editor/Utils/MetaUtil.cs#L126) · [ForwardDeclareStructsCodeGen.cs:173-215](Editor/CppCodeGen/ForwardDeclareStructsCodeGen.cs#L173-L215) | 统一指针签名；空 struct 补 1 字节占位匹配 IL2CPP；Explicit 布局按精确 pack 生成。 |
| <a id="bug-7085026091b5"></a>**B-H10** | CodeGen | `ToCStringLiteral` 非 ASCII `\x` 编译错/吞十六进制字符 + `BuiltinScriptsCodegen` 逼近 MSVC C2026（16380B 上限） | [CompositeSpecializedCodegen.cs:596-600](Editor/CppCodeGen/CompositeSpecializedCodegen.cs#L596-L600) · [BuiltinScriptsCodegen.cs:36](Editor/CppCodeGen/BuiltinScriptsCodegen.cs#L36) | UTF-8 编码输出 3 位八进制转义；内置脚本改为 `unsigned char[]` 字节数组。 **专项用例已修复。** Alias、MarshalAs、Extension 生成器现共用 `CodeWriter.ToCStringLiteral`。重新编译该实现，输入 `中A` 得到 `"\344\270\255A"`，MSVC C++17 语法编译及逐字节静态断言均通过。[统一转义](Editor/CppCodeGen/CodeWriter.cs#L69) |
| <a id="bug-02b4a8e4626d"></a>**B-H11** | Editor | HybridCLR 裁剪 DLL 永不刷新、旧 DLL 不清理、`HybridCLRIntegration.Enabled` 忽略禁用设置、`MarkAsInstalled` 丢指纹 | [StrippedAotAssemblyDir.cs:54-57](Editor/Utils/StrippedAotAssemblyDir.cs#L54-L57) · [CopyStrippedAOTAssembliesHook.cs:79-86](Editor/MonoHooks/CopyStrippedAOTAssembliesHook.cs#L79-L86) · [HybridCLRIntegration.cs:109](Editor/Utils/HybridCLRIntegration.cs#L109) · [LocalInstaller.cs:171-182](Editor/LocalInstaller.cs#L171-L182) | 重建前先清理再镜像；`Enabled` 结合 `IsHybridCLREnabledInSettings()`；写入完整指纹。 |
| <a id="bug-3a7330ca84e3"></a>**B-H12** | Editor | `PatchApplier` / `LuaSourceCache` 进程管道死锁 + 全局 `%TEMP%` 竞态 + 非原子下载坏缓存 | [PatchApplier.cs:88-113](Editor/Utils/PatchApplier.cs#L88-L113) · [LuaSourceCache.cs:212-294](Editor/Utils/LuaSourceCache.cs#L212-L294) | 并发排空 stdout/stderr；`Guid` 临时文件并 `finally` 删除；先下 `.tmp` 再原子移动。 |
| <a id="bug-49dddbb4af3c"></a>**B-H13** | 跨平台 | iOS `luaconf.h` 全局 `#define system(s)` 污染 C++ + `AssemblyRegistry.cpp:30` 缺 `extern "C"` 毁 Lua 5.1/JIT + macOS `NEW_IL2CPP_PATH` 误指 `iOSSupport` | [LocalInstaller.cs:73-84](Editor/LocalInstaller.cs#L73-L84) · [5.3.3.patch:270](ZLua~/patches/lua/lua-5.3/5.3.3.patch#L270) · [AssemblyRegistry.cpp:30](ZLua~/zlua-runtime/mt/AssemblyRegistry.cpp#L30) | `system` 宏仅限 `#if defined(loslib_c)`；删 `AssemblyRegistry.cpp:30` 冗余 include；按真实平台解析 `il2cpp`。 |
| <a id="bug-a604ca3e17a1"></a>**B-H14** | Mono | `LuaDll.cs` / `LuaDllExtension.cs` 默认 `CharSet.Ansi` 在 Windows 破坏中文等 UTF-8 字符串 | [LuaDll.cs](Runtime/Mono/Lvm/LuaDll.cs) · [LuaDllExtension.cs](Runtime/Mono/Lvm/LuaDllExtension.cs) | 显式以 UTF-8 字节缓冲/封送替代 `CharSet.Ansi` 字符串 P/Invoke。 |
| <a id="bug-2b7cac904ada"></a>**B-H15** | Mono | Blittable 结构体实例方法 `out` 参数崩溃；泛型/AutoLayout struct `StructureToPtr` 崩溃；`GetDataPointer` 返回未固定内部指针 | [ByValInstanceOps.cs:65-193](Runtime/Mono/Emit/ByValInstanceOps.cs#L65-L193) · [StructMarshal.cs:91-364](Runtime/Mono/Marshaling/StructMarshal.cs#L91-L364) | 补 `out` 回写、改用 `UnsafeUtility`/IL 拷贝替代 `StructureToPtr`、消除悬空非固定 `IntPtr`。 |
| <a id="bug-6822468f170b"></a>**B-H16** | Mono | `MetaBinding` 未遍历接口继承链（`IList<T>`/`IDictionary<K,V>` 缺失 `.Count`/`:Add`/`:Clear`） | [MetaBinding.cs:678-1012](Runtime/Mono/Mt/MetaBinding.cs#L678-L1012) | `type.IsInterface` 时递归遍历 `type.GetInterfaces()`。 |
| <a id="bug-38b4e71e6be2"></a>**B-H17** | Mono | `NestedLuaCallPendingError` 在属性/构造/委托/事件/`ZLuaLib` 未检查，错误污染后续无关调用 | [PropertyEmitter.cs](Runtime/Mono/Emit/PropertyEmitter.cs) · [ConstructorEmitter.cs](Runtime/Mono/Emit/ConstructorEmitter.cs) | 在全部回调出口统一消费 `NestedLuaCallPendingError`。 |
| <a id="bug-33405633f846"></a>**B-H18** | Mono | 值类型 `= default` 可选参数抛 `ArgumentException`；`DelegateInvokerCache` 缺 `ref`/`out`/`params`/默认参数；`ClosurePin.TryGetMethodTag` 未验证 lightuserdata 即 `GCHandle.FromIntPtr` | [TypedBridgeEmit.cs:91-102](Runtime/Mono/Emit/TypedBridgeEmit.cs#L91-L102) · [DelegateInvokerCache.cs:64-160](Runtime/Mono/Mt/DelegateInvokerCache.cs#L64-L160) · [ClosurePin.cs:117-158](Runtime/Mono/Lvm/ClosurePin.cs#L117-L158) | 值类型默认参数用 `Expression.Default(type)`；补委托参数支持；验证 tag 归属后再 `FromIntPtr`。 |
| <a id="bug-01e2c2baf2cc"></a>**B-H19** | Mono | 指针方法/字段/属性与 ByVal 可选参数发射崩溃 | [MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs) · [InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs) · [FieldEmitter.cs](Runtime/Mono/Emit/FieldEmitter.cs) · [PropertyEmitter.cs](Runtime/Mono/Emit/PropertyEmitter.cs) | 补齐指针成员反射/IL 分支及 ByVal 默认参数回填逻辑。 |

---

## B-Medium（12 项）与 B-Low（8 项）

- <a id="bug-d5f74b2f29ca"></a>**B-M1**：Lua 5.1 [5.1.2.patch:254](ZLua~/patches/lua/lua-5.1/5.1.2.patch#L254) `luaV_settable` 误用 `luaH_set` 污染密封静态类型表（应改只读 `luaH_get`）。
- <a id="bug-11f0c0a9acce"></a>**B-M2**：IL2CPP [TypeRegistryCommon.cpp:600-1050](ZLua~/zlua-runtime/mt/TypeRegistryCommon.cpp#L600-L1050) 访问 `MulticastDelegate`/开放泛型委托崩溃，且 `DelegateInstanceCall` 不支持默认参数/`params`。
- <a id="bug-f7650ec16110"></a>**B-M3**：IL2CPP [MethodOverloadResolver.cpp:44-68](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp#L44-L68) 对非 opaque 实参误匹配 `byref` 重载导致抢占有效重载。
- <a id="bug-f3cab7610f62"></a>**B-M4**：IL2CPP 循环/递归内 `alloca` 栈溢出风险 & `ZLuaBox` 未拒 `Span<T>`/`void`/开放泛型（[StructMarshal.cpp:140](ZLua~/zlua-runtime/marshal/StructMarshal.cpp#L140)、[CompositeMarshal.cpp:135](ZLua~/zlua-runtime/marshal/CompositeMarshal.cpp#L135)、[ZLuaLib.cpp:98](ZLua~/zlua-runtime/lvm/ZLuaLib.cpp#L98)）。
- <a id="bug-de08c5d404d0"></a>**B-M5**：IL2CPP 多处资源泄漏与空指针：[DelegateMarshal.cpp:387](ZLua~/zlua-runtime/marshal/DelegateMarshal.cpp#L387) & [LuaInternalCalls.cpp:97](ZLua~/zlua-runtime/lvm/LuaInternalCalls.cpp#L97) 异常泄漏注册表 ref；[MetaBinding.cpp:1008](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1008) 关机漏释放 `zlua_strdup`；[LuaEnv.cpp:166-178](ZLua~/zlua-runtime/lvm/LuaEnv.cpp#L166-L178) 初始化失败半残；[LuaGlobalRefs.cpp:106-114](ZLua~/zlua-runtime/lvm/LuaGlobalRefs.cpp#L106-L114) 无保护 `lua_getfield`；[StringMarshal.cpp:239](ZLua~/zlua-runtime/marshal/StringMarshal.cpp#L239) 未判空 `obj`。
- <a id="bug-855da0e846e9"></a>**B-M6**：IL2CPP `FastMetatable` 允许从 Lua 写入 C# `readonly` / `static readonly` 字段（[MetaBinding.cpp:1268-1291](ZLua~/zlua-runtime/mt/MetaBinding.cpp#L1268-L1291) 未检 `FIELD_ATTRIBUTE_INIT_ONLY`）。
- <a id="bug-be642946b723"></a>**B-M7**：Editor Xcode 处理器（[AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs:44-68](Editor/BuildProcessors/AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs#L44-L68)）硬编码 `Unity-iPhone.xcodeproj` 且两版处理器均静默跳过 `visionOS`。
- <a id="bug-28a88e560ddf"></a>**B-M8**：CodeGen [AotMethodAnalyzer.cs:210-213](Editor/CppCodeGen/AotMethodAnalyzer.cs#L210-L213) 并行访问非线程安全 `dnlib`，且 [NameUtil.cs:139](Editor/Utils/NameUtil.cs#L139) / [MarshalMetaUtil.cs:161](Editor/CppCodeGen/MarshalMetaUtil.cs#L161) 跨次保留静态缓存。
- <a id="bug-dc291a2fd1ac"></a>**B-M9**：[CheckGenerateAll.cs:32-48](Editor/BuildProcessors/CheckGenerateAll.cs#L32-L48) 漏检 `AliasBindings`；[DirectoryUtil.cs:49-93](Editor/Utils/DirectoryUtil.cs#L49-L93) `RemoveDir` 吞删错且缺 Windows `MAX_PATH` 处理。
- <a id="bug-db8c332e4907"></a>**B-M10**：[CopyStrippedAOTAssembliesHook.cs:58-79](Editor/MonoHooks/CopyStrippedAOTAssembliesHook.cs#L58-L79) & [GetIl2CppFolderHook.cs:56-58](Editor/MonoHooks/GetIl2CppFolderHook.cs#L56-L58) 静态构造缺空校验且硬用 `activeBuildTarget`。
- <a id="bug-d4d198639e57"></a>**B-M11**：[Mono 核心] `CSharpToLuaBridgeExpressionBuilder` 忽略 `ActualTypeUserData`、`ParameterInfo` 强转 `MemberInfo` 抛异常、`Nullable<T>` byref 崩；`ZLuaLib`（`ZLuaToBytes`/`ZLuaNewSzArray*`/`ZLuaBox`）边界缺陷；静态 `const`/`enum` 挂在 `typeTable` 可被 Lua 覆写。 **布尔及字符数组字节导出在固定交付版通过独验，待最终快照回归。** 五版 Mono 均按约定拒绝这两类数组；数组套件其余差异见 B-H4。[分项独验](CODEX-REIVEW/2026-12-11-停审收尾-汇合测试.md)  修复前， 五版 Mono 对标记 true、false、true 和字符 A、中导出 010001、41002D4E；Win64 IL2CPP Lua 5.5.0 拒绝两类元素，与包内两处说明一致。Mono 的 IsToBytesElementType 放行所有基元。[数组实测](CODEX-REIVEW/2026-12-11-agy代码审核-业务数组导出.md) 修改3 按包内数组和库指南统一拒绝 `bool[]`、`char[]` 字节导出。五版 Mono 两项均由导出字节改为报元素类型错误，原数组夹具各 16/19→18/19，余 1 项为 B-H4。重跑 Win64 Lua 5.5.0 IL2CPP Release Player 19/19，退出 0。[补丁与实测](CODEX-REIVEW/2026-12-11-停审收尾-修改3.zip)
- <a id="bug-ca947c83ae73"></a>**B-M12**：[Mono 核心] `DelegateMarshal` 死 `WeakReference` 与 ref 泄漏；`LuaCallbackBoundary.ToLuaError` 归零嵌套深度；`LuaCallbackGate` `dlsym(RTLD_DEFAULT)` 在 Linux/macOS `RTLD_LOCAL` 失败；`LuaArgMatcher` 对多维数组/浮点匹配宽松；`LuaMethod.Dispose` 非原子竞态。
- <a id="bug-3f699ae73b0c"></a><a id="bug-07cc91c09363"></a><a id="bug-fe9cc31a14dd"></a><a id="bug-5e212e0aeb9f"></a><a id="bug-8eeeac916dc7"></a><a id="bug-b19cd7dd71e6"></a><a id="bug-d2802c61a7fb"></a><a id="bug-ed8cc2353964"></a>**B-L1 ~ B-L8**：[LocalInstaller.cs:891-933](Editor/LocalInstaller.cs#L891-L933) 全局正则误替换 `#define ZLUA_FAST_METATABLE`；[MsvcStdextWorkaround.cs:35-48](Editor/BuildProcessors/MsvcStdextWorkaround.cs#L35-L48) 污染全局 `_CL_` 且不还原；[LinkXmlProcess.cs:44](Editor/BuildProcessors/LinkXmlProcess.cs#L44) 忽略 `target`；[LuaVersionUtil.cs:161](Editor/Utils/LuaVersionUtil.cs#L161) / [UnityVersion.cs:40](Editor/Utils/UnityVersion.cs#L40) 解析脆弱；Mono `BytesMarshal` `lua_pushlstring(L, NULL, 0)` UB、`globals.lua` 可变 `debug.traceback`、`zlualib.lua` 缺 `zlua.signature`、32 位 `lua_Integer` P/Invoke ABI。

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


---

## 2026-12-11 工作区全量对抗复审与修复落地（含 `CODEX-REIVEW/` 因果链核对）

对照 `CODEX-REIVEW/` 全部 31 份历史审修报告及已确立的业务约定（`九轮-索引-01`、`十轮-原型-01`、`agy-可选-02`、`A-H13`/`四轮-加载-01/02`、`B-H4`/`B-M11`、`三轮-XLua-01`），对工作区 102 个改动文件完成 5 路深度复审，并在实机验证中额外捕获 3 处隐蔽缺陷，最终共修复并验证 **20 组（28 项子缺陷，含 3 项 P0、9 组 P1、7 组 P2、1 组 P3）**，全部保留既有修复与产品约定零回退。

### 核心缺陷与因果链明细

- <a id="bug-r6-01"></a>**工作区复审-01（P0 · IL2CPP）**：`四轮-委托-01` 拆分 `CreateByRefParamMeta` 后，`[LuaMarshalAs(OpaqueValue)] ref/in` 分支返回 `CreateByRefOpaqueMeta(byrefType)` 但漏写 `opaqueMeta->marshalType = LuaMarshalType::OpaqueValue`，导致 `DelegateBridge` 按默认 byref 传值指针而非指针槽地址（`zlua.get_opaquevalue` 解引用崩）并在返回时向 `int` 槽写 8 字节越界。已在 [MarshalMeta.cpp](ZLua~/zlua-runtime/marshal/MarshalMeta.cpp#L1414-L1419) 显式赋值 `opaqueMeta->marshalType = LuaMarshalType::OpaqueValue`，并通过 Win64 IL2CPP Release Player `Il2CppR6Host.RunOpaqueRef` 真机实测。
- <a id="bug-r6-02"></a>**工作区复审-02（P0 · Mono）**：`十轮-原型-01` 与 `四轮-委托-01` 加固表转换时，[CompositeMarshal.cs](Runtime/Mono/Marshaling/CompositeMarshal.cs) 与 [CompositeSpecialized.cs](Runtime/Mono/Marshaling/CompositeSpecialized.cs) 的 `Table` 弹出仍裸调 `LuaDll.lua_getfield`，在 C#→Lua 委托返回（无 Lua `pcall` 帧）遇到抛错 `__index` 时直接触发 `lua_panic`/`abort()`。已统一改为 `CompositeMarshal.ProtectedGetField`（无元表走 `lua_rawget` 零开销，有元表走 `ProtectedGetTable` + `savedTop` 回滚 + `lua_checkstack`），4 版 Mono `T29` 实测通过。
- <a id="bug-r6-03"></a>**工作区复审-03（P0 · IL2CPP CodeGen，真机捕获）**：[CompositeSpecializedCodegen.cs](Editor/CppCodeGen/CompositeSpecializedCodegen.cs#L415-L448) 生成的 `CompositeSpecializedBindings.cpp` 在 `LuaMarshalType::Table` 弹出路径仍发射裸 `lua_getfield`，在 Win64 IL2CPP Release Player 实测 `Il2CppR6TablePtDel` 返回抛错 `__index` 表时复现 `0xC0000409`（`lua_panic`/`abort()`）。已改为发射 `lua_absindex` + `lua_checkstack(L, 6)` + `LuaStackGuard` + `LuaUtil::ProtectedGetField`，重编真机后干净抛出托管 `XLua.LuaException` 并退出 0。
- <a id="bug-r6-04"></a>**工作区复审-04（P1 · IL2CPP）**：`联合复审 5` 加入数值重载范围筛选后，[MethodOverloadResolver.cpp](ZLua~/zlua-runtime/marshal/MethodOverloadResolver.cpp) 在 Lua 5.3+ 下拒绝了 `lua_Integer < 0` 对应 `IL2CPP_TYPE_U8` 的无符号高位整数（`UInt64.MaxValue` / `uint64.parse` 误落 `string`/`object` 重载），且缺少 32 位 `IntPtr`/`UIntPtr` 边界检查。已允许 `IL2CPP_TYPE_U8`（及 64 位 `IL2CPP_TYPE_U`）接收负位模式整数并通过 `GetIntegerTieBreaker` 对 `< 0` 降权保证 `-1` 仍优先命中 `long`，Win64 IL2CPP 真机通过。
- <a id="bug-r6-05"></a>**工作区复审-05（P1 · IL2CPP）**：[FastMetatable.cpp](ZLua~/zlua-runtime/mt/FastMetatable.cpp) `RefObjFieldString` 在 `catch` 块内直接调用 `LuaException::CallLuaError` / `luaL_error`，违反 `B-C3` 禁止 `longjmp` 逃逸活跃 `catch` 的硬约束。已改为先在 `catch` 内捕获异常对象/消息并在退出 `try/catch` 后统一触发 Lua 错误。
- <a id="bug-r6-06"></a>**工作区复审-06（P1 · Lua 5.3 补丁）**：[5.3.3.patch](ZLua~/patches/lua/lua-5.3/5.3.3.patch) 的 `zlua_vm_call_getter` 漏同步 `zlua_fastmt.cpp` 的 `R5-A-C3` 修复（`wasLuaCi` / `savedCiTop` 保护）。已同步补齐并验证 `git apply` 到干净 Lua 5.3.3 源码与 MSVC `/W3` C 编译 0 错误。
- <a id="bug-r6-07"></a>**工作区复审-07（P1 · IL2CPP 栈与循环防护）**：[LuaUtil.h](ZLua~/zlua-runtime/utils/LuaUtil.h) / [LuaUtil.cpp](ZLua~/zlua-runtime/utils/LuaUtil.cpp) 新增共享 `LuaUtil::ProtectedGetField`；[StructMarshal.cpp](ZLua~/zlua-runtime/marshal/StructMarshal.cpp) 与 [CompositeMarshal.cpp](ZLua~/zlua-runtime/marshal/CompositeMarshal.cpp) 统一接入 `ProtectedGetField`、`lua_checkstack(L, 6)` 及线程局部 `ActiveTablePopGuard`（`lua_topointer` 判环 + 最大深度 32，同时严格保留 `十轮-原型-01` POCO 仅 `lua_rawget` 自有字段约定）；[XLuaCompatInternalCalls.cpp](ZLua~/zlua-runtime/lvm/XLuaCompatInternalCalls.cpp) 全部入口补 `lua_checkstack(L, 12)`。
- <a id="bug-r6-08"></a>**工作区复审-08（P1 · Mono XML 热重载）**：`六轮-重载-01` 仅按 registry 隔离了部分缓存，[DefaultParameterUtil.cs](Runtime/Mono/Emit/DefaultParameterUtil.cs)、[LuaArgMatchCandidate.cs](Runtime/Mono/Emit/LuaArgMatchCandidate.cs) 与 [DynamicBridgeFactory.cs](Runtime/Mono/DelegateImpl/DynamicBridgeFactory.cs) 仍使用全局静态缓存导致热重载 `UnpackedValues(2)` → `Table(1)` 时沿用旧参数元数与委托桥。已统一改为 `ConditionalWeakTable<LuaMarshalAsXmlRegistry, ...>` + `NoRegistry` 回退，4 版 Mono `T31` 实测通过。
- <a id="bug-r6-09"></a>**工作区复审-09（P1 · Mono 栈平衡与回调安全）**：[StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs) `SafeGetTableField`、[ArrayMarshal.cs](Runtime/Mono/Marshaling/ArrayMarshal.cs) `PopFromTable` 与 [XLuaCompatRuntimeMono.cs](Runtime/Mono/Lvm/XLuaCompatRuntimeMono.cs) `TryPopValue` 在异常路径补齐 `savedTop` 回滚/栈清理及 `lua_checkstack(L, 12)`；`BuiltinPinGc` 补 `[MonoLuaCallback]`、`try/catch`、`lua_type`/`lua_rawlen` 校验、`__metatable = false` 及跨 `lua_State` 引用复位（`T29`/`T32` 通过）。
- <a id="bug-r6-10"></a>**工作区复审-10（P1 · Mono 封送通道）**：[BridgeMarshaling.cs](Runtime/Mono/Emit/BridgeMarshaling.cs) 移除对原始 `[LuaMarshalAs]` 的一刀切排除；[InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs) 补齐 `Bytes`/`UserData`/`ActualTypeUserData` 返回回退与 `lua_checkstack`；[DelegateInvokerCache.cs](Runtime/Mono/Mt/DelegateInvokerCache.cs) 反射调用路径改经 `CompositeMarshal` 与解析后的 `LuaMarshalBinding` 封送（`T31` 通过）。
- <a id="bug-r6-11"></a>**工作区复审-11（P1 · `pairs()` 与接口签名查找）**：`首轮 07` 与 `R4` 引入的 `obj['GetEnumerator()']` / `iterator['MoveNext()']` 在双端 [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp) / [MetaBinding.cs](Runtime/Mono/Mt/MetaBinding.cs) 未沿继承接口链查找（导致 `IList<T>`/`IEnumerable<T>` 退化）；[xluacompat.lua](ZLua~/lualib/xluacompat.lua) 未校验 `type(...) == 'function'`（含 `"GetEnumerator()"` 键的字典崩），且 `IDictionary<string,T>` 接口的 `obj:GetType()` 会先命中字符串索引器抛 `KeyNotFoundException` 致 `is_dictionary=false`、值类型显式枚举器提升为 `IEnumerator` 后 `Current` 退化为 `System.Object`。已全线修复并同步重生成 [BuiltinScripts.inc](ZLua~/zlua-runtime/generated/BuiltinScripts.inc)，在 4 版 Mono（`T30`）与 Win64 IL2CPP 真机通过。
- <a id="bug-r6-12"></a>**工作区复审-12（P1 · AOT 接口代理生成）**：[XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) 存在三处缺陷：（1）缓存委托未排除 `IntPtr`，导致 `三轮-XLua-01` 失效；（2）实参沿用原名且未限定 `this.`/`base.`/`global::System.Type`，参数名为 `CallMethod`/`_d_0`/`Type` 时编译失败；（3）dnlib 元数据路径直接对 `GenericInstSig` 调用 `TryGetTypeDefOrRef()` 返回 `null`（漏判泛型基类 `List<int>` 派生集合与嵌套不可缓存返回成员）。已引入 `TryGetDefinitionRef`、排除 `IntPtr`、全面改用 `__zlua_p{i}` 与全限定调用，经反射+dnlib 双路径 Roslyn C# 9.0 及 Win64 IL2CPP 真机（`IR6Il2CppProxy`）实测通过。
- <a id="bug-r6-13"></a>**工作区复审-13（P2 · 派生集合 `A-H10`）**：[XLuaFunction.cs](Runtime/Common/XLuaCompat/XLuaFunction.cs) `FastDelegateEligibility.IsCollectionType` 委托给 `LuaTable.GetCollectionContract`；[XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) 反射与元数据双路径同步识别派生 `IList<>`/`IDictionary<,>`；IL2CPP [ObjectMarshal.cpp](ZLua~/zlua-runtime/marshal/ObjectMarshal.cpp) `IsGenericListOrDictionaryClass` 补齐公有无参构造器校验。
- <a id="bug-r6-14"></a>**工作区复审-14（P2 · `XLuaTable` 转换边界与循环深度）**：[XLuaTable.cs](Runtime/Common/XLuaCompat/XLuaTable.cs) 将 `convertTables` 精确收窄至 1D 数组及 `reader.CanProxyInterface(valueType)`（在 [LuaMonoAppDomain.cs](Runtime/Mono/Lvm/LuaMonoAppDomain.cs) / [LuaIl2CppAppDomain.cs](Runtime/Il2Cpp/LuaIl2CppAppDomain.cs) 实现），并在 `CastToType` 增加线程局部深度上限 32（防循环表栈溢出）。同时顺带使官方 xLua IL2CPP UT 的 `testGetTableToList_Step_13_1_int`/`string` 全部转绿（253 → **255 / 273**）。
- <a id="bug-r6-15"></a>**工作区复审-15（P2 · `params` 静态点号调用与默认参数）**：双端 [MetaBinding.cpp](ZLua~/zlua-runtime/mt/MetaBinding.cpp)、[MethodEmitter.cs](Runtime/Mono/Emit/MethodEmitter.cs)、[InterpretedMethodInvoker.cs](Runtime/Mono/Emit/InterpretedMethodInvoker.cs) 在判断静态首参是否接受类型表时解包 `params` 数组元素类型，并消除 Mono 静态重载二次剥离；IL2CPP `TryMaterializeDefaultParam` 补齐 `Class::Init(klass->element_class)` 与 `data != nullptr && !isExplicitNull` 防护。
- <a id="bug-r6-16"></a>**工作区复审-16（P2 · Mono 细节）**：[StructMarshal.cs](Runtime/Mono/Marshaling/StructMarshal.cs) `PopValue<T>` 补 `XLua.RawObject` 解包；[ObjectMarshal.cs](Runtime/Mono/Marshaling/ObjectMarshal.cs) 2 参 `Push` 规范化装箱 `Int64`/`UInt64`；[MetaBinding.cs](Runtime/Mono/Mt/MetaBinding.cs) `GetInheritanceDistance` 精确计算多层接口继承距离（`T32` 通过）。
- <a id="bug-r6-17"></a>**工作区复审-17（P2 · 适配器命名空间边界）**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua) 导出 `__zlua_xlua_is_ns_table` 供 [adaptor.lua](ZLua~/adaptors/adaptor.lua) 区分 `CS` 根/命名空间占位表与已解析类型表，阻止非 `CS` 根下的 `CS.*` 引用被静默覆盖（`T33` 通过）。
- <a id="bug-r6-18"></a>**工作区复审-18（P2 · AOT 代理可访问性与泛型基类）**：[XLuaInterfaceProxyCodegen.cs](Editor/CppCodeGen/XLuaInterfaceProxyCodegen.cs) 拒绝含非公有抽象方法或非公有属性访问器（如 `{ internal get; set; }`）的 C# 8/9 接口、按基类层级更新 `curSig`/`curGa`、并用正则替换 `"autoReferenced": false` 字符串子串检查。
- <a id="bug-r6-19"></a>**工作区复审-19（P2 · `link.xml` 指纹）**：[CheckGenerateAll.cs](Editor/BuildProcessors/CheckGenerateAll.cs) `GetLinkXmlFingerprint` 改为跳过 `.`/`~` 隐藏目录段并扫描 `PackageInfo.GetAllRegisteredPackages()` 注册包下的 `link.xml`。
- <a id="bug-r6-20"></a>**工作区复审-20（P3 · 收尾细节）**：[xluacompat.lua](ZLua~/lualib/xluacompat.lua) `__zlua_xlua_clear_ns_cache` 改为先失效已缓存路径再清理占位表（支持已缓存局部命名空间表上的点分隔 `Alias` 重绑）；[AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs](Editor/BuildProcessors/AddLil2cppSourceCodeToXcodeproj2022OrNewer.cs) 去重正则加 `+` 量词支持 ≥3 次连续重复；[PrimitiveMarshal.cpp](ZLua~/zlua-runtime/marshal/PrimitiveMarshal.cpp) `PushCachedBoxedInteger` 补 `lua_checkstack(L, 8)`。

### 本轮修改后全量实测证据（全部在最后一次改码后复跑通过）

| 验证项 | 覆盖范围 | 结果 |
| --- | --- | --- |
| IL2CPP C++ 编译矩阵 | 94 / 94 翻译单元（FastMT=1 × 47 + FastMT=0 × 47，含同步后的 `BuiltinScripts.inc`） | **0 错误，0 警告** |
| Unity 4 C# 程序集 | `ZLua.Common` / `ZLua.Il2Cpp` / `ZLua.Mono` / `ZLua.Editor` | **0 错误** |
| Lua 5.3.3 补丁实测 | `git apply` 到干净 Lua 5.3.3 + MSVC `/W3` 编译 `zlua_fastmt.c`/`lvm.c`/`lstate.c`/`ldo.c` | **应用干净，C 编译 Exit 0** |
| Mono 5 版本兼容性矩阵 | `XLuaCompatTestRunner`（DEFAULT / Lua 5.5 / 5.4 / 5.3 / 5.1，含 `十轮-原型-01` 约定更新） | **26/26 × 5 = 130/130 PASS** |
| Mono 4 版本深度对抗套件 | `R5CSharpTests` T1–T33（Lua 5.5 / 5.4 / 5.3 / 5.1，含 T29–T33 全部本轮回归用例） | **33/33 × 4 = 132/132 PASS** |
| Editor CodeGen & Roslyn | `EditorR5CodegenTest`（14 项）+ 反射与 dnlib 元数据双产物 Roslyn C# 9.0 编译 | **14/14 PASS，双路编译 0 错 0 警** |
| 真实 Unity 2022.3.62f2 IL2CPP Release Player | Stage 1 `PrepareAndInstall` → Stage 2 `GenerateAndBuild` → Stage 3 `XLuaOfficialUT_IL2CPP.exe` 真机运行 | **Exit 0/0/0；官方 xLua UT 255/273（+2 项转绿）；`IL2CPP_R6_AUDIT_ALL_CHECKS_PASSED` 及全部历史 IL2CPP 专项检查通过** |
