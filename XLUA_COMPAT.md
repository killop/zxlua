# xLua 兼容层使用与迁移指南（ZLua 二次开发版）

本仓库基于 [ZLua](https://github.com/focus-creative-games/zlua) 进行二次开发，在完整保留 ZLua 原生 API 与性能优势的基础上，内置了 **Editor (Mono) + Player (Il2Cpp) 双端完整的 xLua 兼容层**，使已有 xLua 项目的 Lua 代码与 C# 业务代码可以近乎零改动迁移到 ZLua。

---

## 快速迁移步骤

1. **移除旧 xLua 目录**：从 Unity 工程中移除原有的 `Assets/XLua`（以及 `Assets/Plugins` 中的旧 `xlua` 原生库与自动生成的 `XLua/Gen` 代码）。
2. **安装本包**：将本目录以 Local Package（`Packages/com.code-philosophy.zlua`）方式引入 Unity 工程。
3. **保留已有业务代码**：
   - C# 侧的 `using XLua;`、`new LuaEnv()`、`LuaTable`、`LuaFunction`、`[LuaCallCSharp]`、`[CSharpCallLua]`、`[GCOptimize]`、`[BlackList]` 等代码**无需删除或重写**。
   - Lua 侧的 `CS.UnityEngine.GameObject`、`typeof(...)`、`cast(...)`、`xlua.*`、`uint64.*`、`require 'xlua.util'`、运算符、事件、委托、数组/字典索引器、`pairs(list/dict/arr)` 等代码**直接运行**。
4. **发布 Il2Cpp 构建**：按 ZLua 标准流程执行 `ZLua -> Install` / `Generate`（桥接代码生成会自动嵌入 `xluacompat.lua` 并编译 Il2Cpp C++ 兼容层）。

---

## 兼容性清单

### 1. Lua 侧兼容（`ZLua~/lualib/xluacompat.lua` + Mono / Il2Cpp 原生支持）

| 功能 | 示例 | Mono | Il2Cpp |
|------|------|------|--------|
| 动态 `CS.*` 命名空间与全局类型 | `CS.UnityEngine.GameObject('P')`、`CS.GlobalType`、`require 'CS'` | ✅ | ✅ |
| 嵌套类型 / 嵌套枚举 / 继承静态成员 | `CS.Outer.Inner`、`CS.UnityEngine.GameObject.Destroy(go)` | ✅ | ✅ |
| 泛型类型构造 | `CS.System.Collections.Generic.List(CS.System.Int32)()`、`CS.System.Action(CS.System.Int32)`、`List`1(T)`、`xlua.import_generic_type` | ✅ | ✅ |
| `typeof` 与 `UnderlyingSystemType` | `typeof(CS.UnityEngine.GameObject)`、`CS.UnityEngine.GameObject.UnderlyingSystemType` | ✅ | ✅ |
| 运算符重载与 `tostring` | `+ - * / % -a == < <=`、位运算（Lua 5.3+）、`tostring(vec3)` | ✅ | ✅ |
| 值类型默认构造与表自动转换 | `CS.UnityEngine.Vector3()`、`TakeStruct({ x = 1, y = 2 })`、`xlua.structclone`、struct 自动装箱传 `object` | ✅ | ✅ |
| POCO 类表自动转换 | `TakeConfig({ Name = 'Bob', Level = 10 })` | ✅ | ✅ |
| 数组 / 索引器 / `byte[]` 字符串互通 | `arr[0]`、`arr[0] = v`、`#arr`、`list[0]`、`dict['k'] = v`、`pairs(arr/list/dict)`、`byte[] <-> string` | ✅ | ✅ |
| 枚举与 `__CastFrom` | `MyEnum.A`、`MyEnum.__CastFrom(1)`、`MyEnum.__CastFrom('A')` | ✅ | ✅ |
| 委托与事件 | `CS.System.Action(fn)`、`d1 + d2`、`d1 - fn`、`obj:OnHit('+', fn)` / `('-', fn)`、静态事件 | ✅ | ✅ |
| 类型视图转换 `cast` | `cast(obj, typeof(IInterface))`（同时原地切换视图并返回对象） | ✅ | ✅ |
| 私有成员与反射工具 | `xlua.private_accessible`、`xlua.access`、`xlua.get_generic_method`、`xlua.metatable_operation`、`xlua.tofunction`、`xlua.release`、`xlua.type`、`xlua.load_assembly` | ✅ | ✅ |
| `uint64.*` 工具 | `uint64.parse`、`tostring`、`compare`、`divide`、`remainder` | ✅ | ✅ |
| Lua 5.1 兼容 & `xlua.util` | `setfenv`/`getfenv`（Lua 5.2+ polyfill）、`base(obj)`、`require 'xlua.util'`（`async_to_sync`、`coroutine_call`、`cs_generator`、`bind`、`state`、`createdelegate`、`loadpackage`） | ✅ | ✅ |

### 2. C# 侧兼容（`Runtime/Common/XLuaCompat/`）

| 类型 / 成员 | 说明 | Mono | Il2Cpp |
|-------------|------|------|--------|
| `XLua.LuaEnv` | `Global`、`DoString`（支持 `byte[]`/`string`/UTF-8 BOM/自定义 `env`）、`LoadString<T>`、`NewTable`、`AddLoader`（含 `Resources` / `StreamingAssets` 回退）、`AddBuildin`、`Alias`、`Tick`/`GC`、`FullGc`/`StopGc`/`RestartGc`/`GcStep`/`GcPause`/`GcStepmul`/`Memroy`/`Memory`、`Dispose` | ✅ | ✅ |
| `XLua.LuaTable` | `Get`/`Set`/`ContainsKey`/`GetInPath`/`SetInPath`/`ForEach`/`GetKeys`/`Length`/`SetMetaTable`/`Cast<T>`（支持 `Dictionary<,>`、`List<>`、一维数组、POCO class/struct） | ✅ | ✅ |
| `XLua.LuaFunction` | `Action`（0–4 参）、`Func`（0–3 参）、`Call`、`Cast<TDelegate>`、`SetEnv` | ✅ | ✅ |
| `XLua.LuaBase` / `LuaUserData` / `LuaException` | 支持 `LuaTable`/`LuaFunction`/`LuaUserData` 与 C# 方法参数/返回值双向传递 | ✅ | ✅ |
| `XLua.RawObject` / `XLua.Cast.*` | `Any<T>`、`Byte`/`SByte`/`Char`/`Int16`/`UInt16`/`Int32`/`UInt32`/`Int64`/`UInt64`/`Float` 自动解包推送 | ✅ | ✅ |
| `XLua.SignatureLoader` | 兼容 RSA+SHA1 签名校验 Loader | ✅ | ✅ |
| `XLua.*Attribute` & 枚举 | `[LuaCallCSharp]`、`[CSharpCallLua]`、`[BlackList]`、`[GCOptimize]`、`[ReflectionUse]`、`[DoNotGen]`、`[AdditionalProperties]`、`[Hotfix]`、`[HotfixDelegate]`、`[MonoPInvokeCallback]`、`LuaTypes`、`LuaGCOptions`、`LuaThreadStatus`、`LuaDLL.lua_CSFunction` | ✅ | ✅ |

---

## 注意事项与差异

1. **`xlua.hotfix`（C# 方法热补丁）**：ZLua 不包含 xLua 的 IL 注入热补丁机制，调用 `xlua.hotfix` 会抛出明确提示；如需 C# 热更新，建议配合 ZLua 原生支持的 **HybridCLR**。
2. **与原生 ZLua API 共存**：可以同时使用 `XLua.LuaEnv` 和 ZLua 原生 API（`LuaAppDomain.GetFunction<T>`、`CSharp['Asm']['Type']`、`zlua.*`），二者共享同一个底层 Lua 状态机；热路径可逐步改写为 ZLua 原生写法以获得极限性能。
3. **单一 LuaEnv 实例**：ZLua 底层采用单 `LuaAppDomain` 架构，`new XLua.LuaEnv()` 复用/管理当前主线程的 ZLua 状态机，请在 Unity 主线程调用并避免并发创建多个独立的 `LuaEnv`。
4. **Il2Cpp 裁剪（Managed Stripping）**：`ZLua~/link.xml` 已保留 `ZLua.Common`、`ZLua.Il2Cpp`、`System.Collections.IEnumerable`、`System.Delegate`、`System.WeakReference`；业务侧动态反射访问的类型如被 Unity 裁剪，请按常规方式加入项目 `link.xml`。
