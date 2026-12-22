# OurLand 插件 ABI 接口规范（ABI Specification）

本文档结合 OurLand 主体软件真实代码实现（`src/plugins/PluginTypes.h`、`PluginManager.cpp`、`PluginD2Runner.cpp`、`PluginUiSchema.h`），明确定义插件与主体软件之间的二进制交互边界（ABI）、公共接口契约以及 C++ 跨模块调用约束。

---

## 1. 核心架构定性：为什么采用进程外协议 ABI，而非进程内 C++ DLL

**严禁将普通 C++ 类接口直接视为稳定 ABI。**

在 Windows 平台上，不同编译器（MinGW GCC 14.2 vs MSVC vs Clang）、不同 C++ 运行时库（`libstdc++` vs MSVC STL）、不同编译选项（Debug/Release、异常处理模型 SEH/DWARF）以及不同 Qt 小版本之间，C++ 对象的内存布局、虚函数表（vtable）、名称修饰（Name Mangling）与堆分配器均不兼容。直接通过 `LoadLibrary` 将第三方 C++ DLL 加载进 OurLand 宿主进程会导致：
- 插件空指针/内存越界直接拖垮整个灵动岛主进程；
- 宿主升级 Qt 6.x 或编译器后，所有历史 C++ DLL 插件立即失效或崩溃。

因此，**OurLand 当前公共 ABI（v1.0.0）采用「进程外强隔离协议 ABI」**：
1. **传输层**：Windows 匿名管道（`stdin` / `stdout`），UTF-8 编码，`\n` 分隔的 **JSON Lines**，单行严格不超过 **65,536 字节（64 KiB）**；`stderr` 仅用于诊断日志。
2. **进程边界**：宿主通过 `QProcess` 启动插件并绑定 **Windows Job Object**（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`），确保宿主退出或插件超时时子进程树被彻底清理。
3. **公共边界 vs 内部实现**：
   - **属于公共 ABI**：`plugin.json` 清单契约、D2 JSON Lines 协议、UI Schema v1、以及本仓库 `include/ourland_plugin/*.h(pp)` 公共头文件。
   - **属于主体内部实现（严禁依赖）**：OurLand 源码中所有内部 C++ 类（`IslandWindow`、`PluginManager`、`PluginD2Runner`、`PluginUiRenderer` 等）及内部 Qt 私有对象、以及仅限官方默认插件使用的 `nativeBridge` 字段。

---

## 2. 公共 ABI 接口定义（D2 进程协议 v1.0.0）

### 2.1 插件入口与导出规范
- **当前 D2 架构入口**：标准的操作系统可执行文件入口 `int main(int argc, char **argv)`，由 `plugin.json` 的 `d2.executable`（相对路径）和 `d2.args` 声明；工作目录（CWD）由宿主固定设为该插件根目录 `pluginDir`。
- **进程内 C ABI 扩展预留入口**（见 `include/ourland_plugin/c_abi_boundary.h`）：若未来宿主引入受控进程内纯 C ABI DLL 扩展，唯一合法的导出符号为 `extern "C" OURLAND_ABI_EXPORT OurLandStatus OURLAND_ABI_CALL ourland_plugin_query_entry(...)`，禁止导出任何 C++ 修饰符号。

### 2.2 插件生命周期接口与状态流转

```text
[宿主启动进程]
     │
     ▼  Host -> Plugin: {"type":"initialize","id":1,"apiVersion":1,"hostVersion":"1.2.2","pluginId":"...","settings":{...}}
[握手阶段] (超时: d2.handshakeTimeoutMs, 默认 5000 ms)
     │
     ▼  Plugin -> Host: {"type":"initialized","id":1,"ok":true,"message":"..."}
[运行阶段] ◄─────── Host -> Plugin: {"type":"refresh","id":2,"reason":"manual"}
     │     ◄─────── Host -> Plugin: {"type":"action","id":3,"actionId":"inc","payload":{...}}
     │     ◄─────── Host -> Plugin: {"type":"settings_updated","id":4,"settings":{...}}
     │     ───────► Plugin -> Host: {"type":"publish","id":2,"title":"...","summary":"...","data":{},"ui":{},"capsuleToast":"...","capsuleSlot":"..."}
     │     ───────► Plugin -> Host: {"type":"error","id":3,"message":"..."}
     │  (请求超时: d2.requestTimeoutMs 默认 8000 ms；连续失败 3 次触发熔断 AutoDisabled)
     ▼  (空闲超过 d2.idleTimeoutMs 默认 60000 ms，或用户停用/宿主退出)
[优雅退出]
     │  Host -> Plugin: {"type":"shutdown","id":5}  +  关闭插件 stdin 管道
     ▼  Plugin -> Host: {"type":"shutdown_ack","id":5}  并在 1500 ms 内自行退出
[宽限期 1500 ms 超时则由宿主通过 Job Object 强杀]
```

### 2.3 宿主向插件提供的服务与插件向宿主注册的扩展
- **宿主服务（Host Services）**：
  1. **胶囊临时提醒**：通过 `publish.capsuleToast` + `capsuleToastDurationMs`（宿主夹紧在 `1500~10000 ms`）触发。
  2. **胶囊常驻位**：通过 `publish.capsuleSlot` + `capsuleSlotColor` 更新。
  3. **配置与隔离凭据服务**：宿主管理设置 UI 与持久化，将 `type:"secret"` 字段加密存入 Windows 凭据管理器（`OurLand/plugin/<id>/<key>`），仅在内存中通过 `initialize.settings` 与 `settings_updated.settings` 下发。
- **插件注册扩展（Plugin Extensions）**：
  - 在 `plugin.json` 中通过 `detailKind`（`service` / `card` / `window` / `fullCard`）与 `extensionPoints` 静态声明扩展点；
  - 运行期通过 `publish.ui` 注册声明式组件树与 2D Canvas 视图，通过按钮 `actionId` 注册交互回调。

### 2.4 插件间调用边界
- **默认完全隔离**：OurLand 当前禁止插件之间直接调用或共享内存/文件。
- 原因：防止插件间隐式依赖链导致级联崩溃与越权窃取凭据。若未来需要跨插件协作，必须经由宿主受控事件总线按显式权限声明中转。

### 2.5 插件元数据定义与获取方式
- 静态元数据统一定义在插件根目录 `plugin.json`（上限 64 KiB），宿主在扫描阶段由 `parsePluginManifest()` 解析并校验，**在启动任何可执行代码之前**完成元数据与版本检查。

---

## 3. C++ 跨模块（DLL / 二进制边界）ABI 调用约束

无论是在插件内部拆分自有 DLL，还是为未来可能演进的进程内 C ABI 扩展做准备，跨越任何 C++ 动态库边界时**必须严格遵守以下 9 项约束**（对应公共契约头文件 `include/ourland_plugin/c_abi_boundary.h`）。

### 3.1 接口类与虚函数表规范
C++ 编译器对多重继承、析构函数槽位与虚表布局无跨编译器标准。跨模块边界应使用**纯 C 函数指针表（VTable 结构体）+ `struct_size` 版本头**，仅在末尾追加新函数指针，绝不重排或删除已有槽位。

```cpp
// [正确] 使用带 struct_size 的纯 C 函数表与不透明句柄（见 c_abi_boundary.h）
typedef struct OurLandPluginVTable {
    uint32_t struct_size;
    OurLandStatus (OURLAND_ABI_CALL *create_fn)(const OurLandHostServiceTable *, OurLandPluginHandle *);
    void          (OURLAND_ABI_CALL *destroy_fn)(OurLandPluginHandle);
} OurLandPluginVTable;

// [禁止] 直接跨 DLL 导出普通 C++ 接口类或修改虚函数顺序
class BadPluginInterface {
public:
    virtual ~BadPluginInterface() = default;
    virtual std::string name() const = 0; // 跨编译器/CRT 布局与 STL 均不稳定！
};
```

### 3.2 统一内存管理规则（谁分配、谁释放）
不同 DLL 可能链接不同的 CRT 堆（如宿主 MinGW `ucrtbase` vs 插件 MSVC `vcruntime`），**严禁在模块 A 中 `free()` / `delete` 由模块 B 分配的内存**。

```cpp
// [正确] 通过显式释放回调归还给分配方释放（见 c_abi_boundary.h: OurLandOwnedBuffer）
OurLandOwnedBuffer buf{};
if (vtable->on_json_message_fn(handle, msg, &buf) == OURLAND_STATUS_OK && buf.data) {
    process(buf.data, buf.length);
    buf.free_fn(buf.data, buf.user_data); // 由分配方自己的堆释放
}

// [禁止] 直接 delete[] 另一模块返回的指针
// char *p = plugin_alloc_string();
// delete[] p; // 未定义行为：跨 CRT 堆损坏 / 直接崩溃！
```

### 3.3 STL 容器与 Qt 对象跨 ABI 限制
`std::string`、`std::vector`、`QString`、`QJsonObject`、`QWidget*` 在不同编译选项/版本下内部布局与引用计数实现均不同，**禁止出现在任何跨模块 ABI 函数签名或结构体字段中**。跨边界仅允许传递固定宽度整数、纯 C POD 结构体、UTF-8 字节视图（`OurLandStringView`）与不透明句柄。

### 3.4 异常（Exception）、RTTI 与模板实例化禁区
- **禁止让任何 C++ 异常跨越模块边界**：MinGW（SEH/SJLJ）与 MSVC（C++ EH）的栈展开机制完全不兼容。所有跨边界入口函数必须用 `try { ... } catch (...) { return OURLAND_STATUS_INTERNAL_ERROR; }` 兜底转为状态码。
- **禁止跨边界使用 `dynamic_cast` / `typeid`（RTTI）**：不同模块的 `type_info` 地址不同。
- **禁止跨边界暴露带静态状态的模板实例化**（如跨 DLL 单例模板）。

### 3.5 结构体内存布局、对齐、固定宽度类型与调用约定
- 禁止在 ABI 结构体中使用 `int` / `long` / `bool` / `size_t` 等随平台或位宽变化的类型；统一使用 `<stdint.h>` 固定宽度整数（`uint32_t`、`int32_t`、`uint64_t`）。
- 显式声明调用约定（Windows 统一 `OURLAND_ABI_CALL` 即 `__cdecl`），并固定自然对齐，不依赖编译器默认开关。

### 3.6 字符串、缓冲区与指针的所有权及生命周期
- `OurLandStringView`（只读视图）仅在**当前回调函数执行期间**有效；若接收方需要在异步线程中使用，必须立即深拷贝到自身内存。
- 静态元数据指针（`OurLandPluginDescriptor`）必须指向静态只读存储区，生命周期覆盖整个模块加载期。

### 3.7 线程安全与回调重入
- **D2 协议通道**：`stdout` 写入不是天然原子的；若插件内部开启后台线程（参考 `examples/04-lifecycle-plugin`），后台线程应只更新受互斥锁保护的内存状态，由主线程统一通过 `HostChannel` 序列化输出，避免两条 JSON 行交错损坏。
- **回调函数**：避免在持锁状态下调用外部宿主回调，防止重入死锁。

### 3.8 插件卸载时的资源释放
- 收到 `shutdown` 消息或 `stdin` EOF 时，插件必须在 **1500 ms 宽限期内**：停止并 `join()` 全部工作线程、关闭打开的文件/Socket/系统句柄、落盘必要状态并回复 `shutdown_ack`。
- 禁止在全局静态对象析构函数或 `DllMain` 中执行 `thread::join()`、网络请求或获取锁（Windows Loader Lock 极易死锁）。
