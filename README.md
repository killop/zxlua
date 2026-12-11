# ZXLua (ZLua + xLua Compat + ZLuaVM)

ZXLua 基于 [ZLua](https://github.com/focus-creative-games/zlua) 二次开发，是一个针对 Il2Cpp 极致优化的现代、简洁、易用的 Unity Lua 脚本方案，提供完整的 **xLua 双端兼容层** 与内置独立 C++ 虚拟机 **`ZLuaVM`**（含字节码 IC、16 字节非 GC 内联 `Vec2`/`Vec3` 及嵌入式 W^X Native JIT）。

- **性能基准（最新实测）**：[BENCHMARK.md](BENCHMARK.md)（Unity 2022.3.62f2 IL2CPP Release 四端 40 项实测：vs 满配 GenWrap xLua / 原版 ZLua v1.2.0，**40/40 全项 0.0 B GC**，纯 AOT **5.02× / 2.50×**、Native JIT **19.78× / 11.27×**；1000 实体 `Vector3` 帧更新达 **55.8× (AOT) / 729× (JIT)**）
- **xLua 兼容层迁移指南**：[XLUA_COMPAT.md](XLUA_COMPAT.md)（支持 `CS.*`、`typeof`、`cast`、`xlua.*`、`uint64.*`、`xlua.util`、运算符/事件/索引器，以及 C# `XLua.LuaEnv`/`LuaTable`/`LuaFunction`/特性，覆盖 Editor Mono 与 Player Il2Cpp）
- **二次开发与极限性能优化变更日志**：[CHANGELOG.md](CHANGELOG.md)
- **全量代码审核报告**：[CODE_REVIEW.md](CODE_REVIEW.md)
- 上游文档：[doc.zlua.cn](https://doc.zlua.cn) · Demo：[zlua-demo](https://github.com/focus-creative-games/zlua-demo) · 选型长文：[为什么选择 ZLua](https://doc.zlua.cn/docs/concepts/why-zlua)

---

## 为什么选择 ZLua

相对 xLua / toLua / SLua，ZLua 的核心优点是：

| | |
|--|--|
| **更易用** | 设计更现代；极度简单；**零配置**（无需 per-type C# Wrap 白名单） |
| **更完备** | 标准和完备的 C#↔Lua 交互，几乎覆盖全部常用 C# 特性 |
| **更高效** | Unity 2022.3.62f2 IL2CPP Release 四端 40 项实测（**40/40 全项 0.0 B GC**）：相对满配 GenWrap xLua，`ZLuaVM` 纯 AOT（iOS/WebGL/主机）综合 **5.02×**（Lua→C# **5.81×**），Native JIT（PC/macOS/Android）综合 **19.78×**（Lua→C# **31.31×**）；相对原版 ZLua v1.2.0 纯 AOT **2.50×** / Native JIT **11.27×**，详见 [BENCHMARK.md](BENCHMARK.md) |
| **更少 GC** | 引用类型与 struct（含含引用字段的 struct）默认 **0 GC**；另有 OpaqueValue 等策略 |
| **极小桥接** | 合并相同签名的桥接函数，并且直接生成c++代码；生成的桥接函数大小相比xlua的wrapper文件总大小小一个数量级；支持 **0 桥接函数**，即使不生成任何桥接函数在大多数情况下性能仍然高于其他方案生成wrapper时的性能 |
| **版本更广** | Lua **5.1–5.5** 与 **LuaJIT 2.x**；Unity LTS **2022.3 / 6000.0 / 6000.3**；**团结引擎**全系列 |
| **无缝兼容 HybridCLR** | 与 HybridCLR v9.0.0+ 版本原生兼容，支持与热更新代码无缝交互 |
| **维护更积极** | 全职专业团队；Bug 响应与特性迭代更快 |

### 性能摘要（2026-12-11 · xLua / 原版 ZLua / ZXLua IL2CPP Release 四端 40 项实测）

条件：Unity `2022.3.62f2`，Il2Cpp Win64 Release，统一 Lua 5.3 ABI；主指标 `ns/op` 与 `GC B/op`；加速比 = `对照引擎 / ZXLua`（数值越大越快）。完整 40 项逐项对比、冷启动与体积指标见 **[BENCHMARK.md](BENCHMARK.md)**。

| 评测维度 | 用例数 | 原版 ZLua v1.2.0 (vs xLua) | `ZXLua` 纯 AOT (`JIT=0`，vs xLua / vs ZLua) | `ZXLua` Native JIT (`JIT=1`，vs xLua / vs ZLua) |
| :--- | :---: | :---: | :---: | :---: |
| **Lua → C# 跨语言交互**（字段 / 属性 / `Vector3` / `Transform` / 自定义 struct / 方法 / 容器 / 事件） | 27 | 2.12× | **5.81× / 2.74×** | **31.31× / 14.75×** |
| **C# → Lua xLua 兼容 API**（`LuaTable` / `LuaFunction` / `[CSharpCallLua]` 接口代理） | 4 | N/A | **8.21× / —** | **9.56× / —** |
| **纯 Lua 计算 & 真实游戏负载**（算术 / 递归 / 1000 实体 `Vector3` 更新 / RPG 战斗管线） | 5 | 1.47× | **3.04× / 2.07×** | **10.96× / 7.46×** |
| **四端共有 36 项综合几何平均（ZXLua 40/40 全项 0.0 B GC）** | **36** | **1.90×** | **4.75× / 2.50×** | **21.44× / 11.27×** |

完整 40 项数据与四端对比细节见 [BENCHMARK.md](BENCHMARK.md)。

---

## 特性

- 极度易用，**零配置**，开箱即用。默认C#与lua之间既可任意相互调用，没有烦人的wrapper配置及各种复杂的配置
- 统一和完备的C#与lua交互，lua中能像C#那样原生访问几乎所有C#特性
- 显著高效：40 项 IL2CPP Release 四端实测（40/40 全项 0.0 B GC，纯 AOT 5.02× / Native JIT 19.78× vs xLua，2.50× / 11.27× vs 原版 ZLua）见上表与 [BENCHMARK.md](BENCHMARK.md)
- 更少的GC，更统一和强大的参数传递策略，支持0GC传递任意对象，包括其他lua方案中不支持的含引用字段的struct类型。
- 极小的桥接函数，通过合并相同签名的桥接函数，并且直接生成c++代码，即使全量生成的桥接函数，总大小相比于其他方案wrapper文件翻译的c++代码至少小了一个数量级。而且支持**0**桥接函数，即使不生成任何桥接函数，交互效率在大多数情况下也高于其他方案生成wrapper的情形
- 内置支持 emmylua 调试
- 开发期Mono + 发布时Il2Cpp双runtime，良好平衡开发效率和运行效率

### 平台与版本

| 类别 | 已支持 |
|------|--------|
| **Lua（PUC-Rio）** | **5.1.x**、**5.2.x**、**5.3.x**、**5.4.x**、**5.5.x** |
| **LuaJIT** | **2.x**（Editor Mono；Il2Cpp **仅 iOS / Android** 发布） |
| **Unity LTS** | **2022.3.x**、**6000.0.x**、**6000.3.x** |
| **团结引擎** | 全部 **x.y.z** |
| **运行时** | Editor **Mono** + Player **Il2Cpp** |
| **平台（PUC-Rio）** | Il2Cpp 支持的平台（含 WebGL、微信小游戏、鸿蒙 / 车机等） |
| **平台（LuaJIT）** | Editor；Player 仅 **iOS / Android**（需自备静态库，详见文档） |

---

## 快速示例

完整可运行工程见 [zlua-demo](https://github.com/focus-creative-games/zlua-demo)。

### 1. 初始化（只需 Loader）

```csharp
using System.IO;
using System.Text;
using UnityEngine;
using ZLua;

public static class ZLuaBootstrap
{
    static string LoadLuaModule(string module)
    {
#if UNITY_EDITOR
        var path = Path.Combine(Application.dataPath, "..", "LuaScripts", module + ".lua");
#else
        var path = Path.Combine(Application.streamingAssetsPath, "LuaScripts", module + ".lua.txt");
#endif
        return File.Exists(path) ? File.ReadAllText(path, Encoding.UTF8) : null;
    }

    [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.BeforeSceneLoad)]
    static void Init() => LuaAppDomain.Initialize(LoadLuaModule);
}
```

无需 `LuaCallCSharp` 列表，无需为每个类型 Generate C# Wrap。

### 2. C# 调用 Lua（`GetFunction`）

```csharp
public class GameEntry : MonoBehaviour
{
    void Start()
    {
        var add = LuaAppDomain.GetFunction<Func<int, int, int>>("app", "add");
        Debug.Log(add(10, 20)); // 30
    }
}
```

```lua
-- LuaScripts/app.lua
local function add(a, b)
    return a + b
end

return { add = add }
```

### 3. Lua 访问 C#（懒加载，语法贴近 C#）

```csharp
// 任意 public 类型，无需导出配置
public class Demo
{
    public int x;
    public static int Add(int a, int b) => a + b;
    public void SetX(int v) => x = v;
}
```

```lua
CSharp['AC'] = CSharp['Assembly-CSharp']

print(CSharp.AC.Demo.Add(3, 5))   -- 静态方法

local d = CSharp.AC.Demo()        -- 构造
d.x = 10                          -- 字段
d:SetX(20)                        -- 实例方法
print(d.x)
```

---

## AI Skills

包内附带给 AI 编程助手用的技能说明，不是运行时 API。文件在 `ZLua~/skills/`。目录名以 `~` 结尾，Unity 不会把它当资源导入。

助手不会自动读到包内路径。把 `ZLua~/skills` 配进所用助手的 skill 搜索目录，或把其中的技能目录复制 / 链接过去。不要把这些 Markdown 挪到普通的 `Packages/.../` 子目录，否则 Unity 会导入它们。

---

## 许可证

MIT。欢迎自由使用、修改和分发。

## 联系我们

- GitHub Issue：[focus-creative-games/zlua](https://github.com/focus-creative-games/zlua)
- 邮件：`zlua@code-philosophy.com`
- QQ 群 **ZLua 交流群**：824793773
- Discord：<https://discord.gg/htmr44jW6A>
