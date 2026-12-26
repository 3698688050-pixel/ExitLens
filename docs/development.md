# 构建与核验原理

[首页](../README.md) · [使用指南](guide.md) · [网络与隐私](privacy.md) · [故障排查](troubleshooting.md)

## 从源码构建 0.9.0 Beta

使用 [发布源码包](https://github.com/3698688050-pixel/ExitLens/releases/download/v0.9.0-beta/ExitLens-0.9.0-source.zip) 或仓库的 `v0.9.0-beta` 标签。文档包不包含编译所需的 C++ 源码。建议解压到独立目录，避免覆盖正在运行的程序。

已验证环境为 Windows 11 x64、MinGW-w64 GCC 16.2、GNU windres 和 PowerShell 7。将同一工具链的 `g++.exe`、`windres.exe` 加入 `PATH`。所需 JSON 头文件、国旗数据、图标和许可文本已随源代码提供，常规编译无需 Python 或在线拉取依赖。

在包含 `build.ps1` 的项目根目录运行以下命令。

```powershell
Get-Command pwsh, g++.exe, windres.exe
g++.exe -dumpmachine
pwsh -File .\build.ps1
```

目标应为 Windows x64，例如 `x86_64-w64-mingw32`。脚本先编译资源与网络模块，再构建 GUI 和测试程序，最后自动运行离线检查。0.9.0 Beta 对应输出为 `176 offline checks passed`。

| 产物 | 作用 |
| --- | --- |
| `out\ExitLens.exe` | 主程序。启动后会按当前用户的配置进行联网检测 |
| `out\tests.exe` | 从项目根目录运行 `& .\out\tests.exe` 可单独复测，无需启动 Clash |
| `out\*.bmp` | 任务栏和提醒条的测试预览，采用示例数据 |

若希望保留现有主程序，可运行 `pwsh -File .\build.ps1 -OutputName ExitLens-dev.exe`。这个参数只更改主程序文件名，测试文件仍写入 `out`，运行时也仍使用同一个单实例标识和用户目录。

## 怎样核实出口

1. `network.cpp` 读取当前用户的 `%APPDATA%\io.github.clash-verge-rev.clash-verge-rev\clash-verge.yaml`。从运行配置取得本地 `mixed-port`、`external-controller-pipe` 和 `MATCH` 目标。手动组名优先。这里按行匹配常见配置形式，无法解析复杂 YAML 时可手动指定组名。
2. 通过 Mihomo 本地管道逐层读取组内 `now` 选择，找到叶子节点并读取 `history` 的最后一次延迟。节点遍历有深度限制。
3. 经本地 HTTP 代理向 `https://api.ipify.org/?format=json` 发出 HTTPS 请求。取请求连接的本地端口，匹配 `/connections` 中的来源端口、目标域名和 `chains` 内的组名。
4. 验证返回的 IPv4，再读当前节点。节点切换或组链核对失败时，本轮不采纳该地址。只有通过验证，才将 IP 发布给界面、名单与报警逻辑。
5. `worker.hpp` 使用单独线程补充位置和风险分。更改设置或新一轮检测使旧任务失效，返回结果不再覆盖新状态。若已取得有效评分但需要备用位置查询，先发布评分。

### 调度与状态

| 工作 | 正常节奏 | 异常处理 |
| --- | --- | --- |
| 本机节点选择 | 空闲时约每 3 秒检查 | 节点切换、地址变化、休眠恢复和手动检测会触发复查 |
| 出口探测 | 成功后约 60 秒再查 | 同一节点探测失败依次等待 10、10、30、60 秒，后续最长约 60 秒。管道故障会重新发现 Clash |
| 位置与评分 | 各自有效 6 小时，主动重查可刷新已满 5 分钟的数据 | 普通失败按 10、20、45、120、300 秒退避，识别到限流时等待 15 分钟 |

以上为调度间隔，实际完成时间还包括请求耗时。核心检测仍可能受 Clash 和 ipify 响应速度影响。

## 源码导航

| 文件 | 修改时应重点验证 |
| --- | --- |
| `core.hpp` | CIDR 匹配、时间戳、报警状态和故障恢复 |
| `network.cpp` | 管道请求、链路验证、接口解析、配置与缓存读写 |
| `worker.hpp` | 两条工作线程、更新顺序、取消过期任务和重试 |
| `main.cpp`、`app.rc` | 托盘、设置、自启动、剪贴板、资源与 Windows 版本信息 |
| `taskbar.hpp`、`warning.hpp` | 主屏布局、主题、透明绘制、提醒历史与确认操作 |
| `tests.cpp` | 离线数据、隐藏对话框、像素检查与模拟慢查询 |

## 测试边界

离线检查覆盖名单匹配、报警去重与恢复、过期评分、查询中关闭设置、旧结果丢弃、DPI 布局和资源加载。测试不需要真实出口，也无法代替下面的真机验收。

- 启动及重启 Clash Verge Rev，核对首次基准、断开提示与恢复行为。
- 使用授权的测试环境检查匹配和不匹配的分流，确认未核实地址无法复制。
- 在查询耗时较长时切换节点、关闭查询，检查旧评分不会覆盖新节点。
- 在休眠恢复、主屏缩放变动和资源管理器重启后检查托盘、主屏位置和提醒条。

`network.cpp` 还保留两个单独编译的诊断入口。`DELAY_DIAGNOSTICS` 读取本机节点记录，`DIAGNOSTICS` 会请求真实的 ipify 和 ProxyCheck 服务。默认构建脚本不运行这两个入口。

<a id="licenses"></a>
## 第三方许可与资源

- ExitLens 新增代码采用 [Anti-996 许可证](../LICENSE)。任务栏定位改编自 [TrafficMonitor](https://github.com/zhongyang219/TrafficMonitor/blob/master/TrafficMonitor/Win11TaskbarDlg.cpp)，版权归 zhongyang219。源码包保留参考文件和[中文许可](../vendor/TrafficMonitor-master/LICENSE_CN)。
- [nlohmann/json 3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0) 使用 [MIT 许可](../vendor/json-3.12.0/LICENSE.MIT)。
- [Flagpack Core 2.1.0](https://github.com/Yummygum/flagpack-core) 的版权归 Yummygum，使用 [MIT 许可](../vendor/package/LICENSE)。如需重新生成 `flags.bin`，将对应 npm 原包置于 `vendor/flagpack-core-2.1.0.tgz`，在具备 PyMuPDF 和 Pillow 的 Python 环境运行 `python .\flags.py`。这会重写国旗数据。

程序内可从「设置与公司名单… → 开源许可」查看第三方许可文本。
