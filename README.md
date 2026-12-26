<p align="center"><img src="docs/icon.png" width="80" height="80" alt="ExitLens"></p>

<h1 align="center">ExitLens</h1>

<p align="center">在 Windows 11 任务栏查看 Clash Verge Rev 的出口 IPv4，检测到地址变化时置顶提醒。</p>

<p align="center"><strong><a href="https://github.com/3698688050-pixel/ExitLens/releases/download/v0.9.0-beta/ExitLens-0.9.0-win64.zip">下载 Windows x64 绿色版</a></strong> · <a href="https://github.com/3698688050-pixel/ExitLens/releases/tag/v0.9.0-beta">0.9.0 Beta 发布说明</a> · <a href="docs/guide.md">使用指南</a> · <a href="docs/troubleshooting.md">故障排查</a></p>

## 先看出口，再看延迟

ExitLens 会核对 ipify 的 IPv4 检测请求是否经过所选代理组。核实后，任务栏先显示出口 IP，再补充位置、网络类型和风险评分。顶部提醒只通知你，不会断网或修改 Clash 分流规则。

| 任务栏预览 | 怎么读 |
| --- | --- |
| ![深色任务栏，绿点、风险分 20、延迟 128 ms](docs/taskbar-dark.png) | 评分仍有效，低于提醒阈值，且未命中本机名单。 |
| ![浅色任务栏，黄点、评分已过期、延迟 128 ms](docs/taskbar-light.png) | 评分已过期。右侧绿色的 128 ms 是 Clash 的测速记录，与评分无关。 |

![出口从 203.0.113.8 变更为 198.51.100.24 的置顶提醒](docs/ip-change.png)

以上预览使用文档示例地址。点击提醒上的地址可展开记录，圆箭头用于重查，点「确认」关闭并清空本批记录。

## 第一次运行

1. **检查环境。** 使用 Windows 11 x64，先在当前用户下启动 Clash Verge Rev。ExitLens 需要其本地 Mihomo 命名管道和 `mixed-port`。
2. **下载并解压。** 选择 [ExitLens-0.9.0-win64.zip](https://github.com/3698688050-pixel/ExitLens/releases/download/v0.9.0-beta/ExitLens-0.9.0-win64.zip)，将整个压缩包解压到固定目录，运行 `ExitLens.exe`。程序免安装，当前版本未签名，可先[核对 SHA-256](docs/guide.md#verify)。
3. **确认代理组。** 左键点击主屏任务栏文字或托盘图标。检查「主代理组」「节点」「出口 IPv4」和核实时间。默认跟随 `MATCH`，也可右键进入「设置与公司名单…」指定组名。
4. **试一次重查。** 右键选择「立即检测」。核实成功后，可以复制出口 IPv4。首次成功会建立本次运行的比较基准。

> **检测范围**　这里只能确认这一次 ipify 请求的 IPv4。不同网站的分流、IPv6 和负载均衡可能使用其他出口。绿色圆点也不能保证账号安全。

## 按需要配置

想离线阅读？[下载中文文档包](https://github.com/3698688050-pixel/ExitLens/releases/download/v0.9.0-beta/ExitLens-0.9.0-docs.zip)，解压后从 `README.md` 开始。

| 我想做什么 | 从哪里开始 |
| --- | --- |
| 指定监控组、设置阈值、填写 IP 名单 | [设置与提醒](docs/guide.md#alerts) |
| 只监控出口变化，不查询风险和位置 | [关掉第三方评分服务](docs/privacy.md#disable) |
| 看懂黄点、断连和出口未确认 | [按提示排查](docs/troubleshooting.md) |
| 迁移目录、升级或彻底卸载 | [升级与移除](docs/guide.md#upgrade) |
| 了解请求去向、缓存和自启动 | [网络与隐私](docs/privacy.md) |
| 从源码构建、测试或了解核验原理 | [开发文档](docs/development.md) |

## 数据和隐私

默认通过 Clash 向 ipify 核实出口，并将核实的 IPv4 发送给 ProxyCheck 查询位置、类型和风险。**备用位置查询、磁盘缓存和登录启动默认关闭。** 公司名单只在本机匹配。首次启动就可能发生网络请求，请在使用前阅读[数据流和保存位置](docs/privacy.md)。

## 反馈与许可

遇到问题时，请先看[故障排查](docs/troubleshooting.md)，再按[反馈模板](docs/troubleshooting.md#report)提交 [GitHub Issue](https://github.com/3698688050-pixel/ExitLens/issues/new)。公开截图前请遮挡真实 IP、节点名和公司名单。

ExitLens 使用 [Anti-996 许可证](LICENSE)。任务栏定位参考 [TrafficMonitor](https://github.com/zhongyang219/TrafficMonitor)，另使用 nlohmann/json 和 Flagpack Core。详见[第三方许可](docs/development.md#licenses)。
