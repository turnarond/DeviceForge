# DeviceForge — 工业级系统部署调试工具

DeviceForge 是基于 Qt 6 + C++17 的**工业级系统部署调试工具**，面向 PLC、嵌入式终端、网络设备等工业硬件的批量部署与运维。原名 DeployMaster，2026-07-05 更名为 DeviceForge。

**版本**：2.18.0 | **许可**：MIT License | **平台**：Windows（Linux 待适配）

---

## ✨ 核心特性

| 特性 | 说明 |
|------|------|
| 📁 **FTP 双栏文件管理器** | 本地 ↔ 远程双栏统一表格视图（TC 化交互：双击导航/路径栏跳转、F2 重命名、F5 复制到对面、F6 移动到对面、Tab 切栏、方向指示），拖拽上传、远程文件管理（删除/重命名/新建目录/下载），元数据列（所有者/修改时间/权限）、Ctrl+M 目录对比（差异着色+行对齐+仅差异过滤）、F4 远程文件在线预览编辑与冲突确认回传（v2.12） |
| 🚀 **多设备批量部署** | 一次操作批量部署到多台设备（并发度可配 1-8，默认 1；失败设备跳过），选择性部署（勾选设备）、部署前清空/部署后重启 |
| 🔒 **FTPS 加密传输** | FTP over TLS，防止凭证和文件在网络中被窃听 |
| 🔌 **SFTP 文件管理 + 批量部署** | SshAdapter SFTP 子系统，双栏 FTP/SFTP 协议一键切换，SFTP 批量部署/拖拽上传（与 FTP 同一部署逻辑） |
| 🎨 **工业仪表盘主题（暗/亮可切换）** | 「琴色是动词」主题体系——琴色仅标记可操作/活跃状态，结构一律中性，暗/亮双主题设置中即时切换 |
| 📋 **设备总线** | 标签即分组的设备栏：第 1 行只显已选 chips，「设备 ▾」分组菜单勾选目标；双击＝打开这台设备，右键＝打开/编辑档案/移除；统一设备档案多协议端点，ConfigStore 持久化 + DPAPI 加密凭证 |
| 🗂 **设备任务中心** | 任务模板（文件部署→批量命令→重启→恢复检查）编排多设备执行；执行历史持久化（设备快照不可变、脱敏）、失败阶段恢复（已交付文件不重传）、风险确认默认拒绝 |
| 📝 **统一日志** | 所有 Tool 日志统一路由到底部可折叠全局日志面板 |
| 🔁 **网络中继 + 录制回放** | TCP/UDP 透明中继旁路抓包，流量录制为 `.nrec` 并按原始时序回放 |
| 🧩 **可扩展 Tool 架构** | Tool = Backend (ServiceTask) + Widget (QWidget)，新增功能无需修改主窗口 |

---

## 📸 界面截图

| 文件部署（双栏） | 批量命令 |
|----------|----------|
| ![文件部署](docs/images/v2.17-界面-亮色.png) | ![文件部署·深色](docs/images/v2.17-界面-深色.png) |

| 文件管理增强（目录对比） | 文件在线编辑（F4） |
|--------------------------|----------------------|
| ![目录对比](docs/images/文件管理目录对比.png) | ![在线编辑](docs/images/文件在线编辑.png) |

| MODBUS 测试 | WebSocket 通信 |
|-------------|---------------|
| ![MODBUS](docs/images/MODBUS测试.png) | ![WebSocket](docs/images/WebSocket.png) |

| 网络调试（中继） | 网络调试（录制回放） |
|------------------------------|------------------------------|
| ![网络调试](docs/images/网络调试.png) | ![网络调试回放](docs/images/网络调试回放.png) |

| OPC UA 客户端 | |
|---------------|---------------|
| ![OPC UA](docs/images/OPCUA客户端.png) | |

---

## 技术文章

- [我写了一个透明 TCP/UDP 中继调试工具：在不打断生产链路的前提下抓包 + 录制回放](docs/06-运营与文章/articles/2026-07-09-透明中继调试工具设计.md) — NetRelayTool 设计与实现，透明中继、`.nrec` 录制、按原始时序回放
- [open62541 与 Qt 集成的 5 个陷阱](docs/06-运营与文章/articles/2026-07-13-opc-ua-open62541-qt-集成陷阱.md) — OPC UA 客户端开发踩坑实录（内存管理/线程安全/编码细节）
- [DeviceForge v2.4：一个工业设备运维工具的现代化历程](docs/06-运营与文章/articles/2026-07-25-deviceforge-v2.4-现代化工业运维平台.md) — FTP 双栏重构 + 主窗口布局现代化 + 日志统一
- [DeviceForge v2.5：一个工业设备运维工具的现代化历程](docs/06-运营与文章/articles/2026-08-06-deviceforge-v2.5-现代化工业运维平台.md) — 远程文件管理补完 + SFTP 文件管理 + SylixOS 深度适配，务实推广文
- [DeviceForge v2.6：SFTP 批量部署，从「能浏览」到「能部署」](docs/06-运营与文章/articles/2026-08-07-deviceforge-v2.6-sftp-deploy.md) — 传输能力补完：SFTP 部署与 FTP 完全对等，IDeployable 接口抽象

---

## 功能模块

| 模块 | 状态 | 协议 | 说明 |
|------|------|------|------|
| 文件部署 | ✅ 双栏文件管理器 | FTP/FTPS (libcurl) | 本地↔远程双栏统一表格视图、双击导航/路径栏跳转、F2 重命名、F5 复制到对面、F6 移动到对面、Tab 切栏、面板间拖拽（方向语义）、多设备批量部署（并发度可配 1-8，部署目标=右侧面板当前路径）、部署报告导出（CSV/HTML）、失败设备一键重试、选择性部署、目录递归删除、远程重命名/新建目录、远程文件精确对比 |
| SFTP 文件管理 | ✅ 文件管理 + 批量部署 | SFTP (libssh2) | 列目录/上传/下载/删除/重命名/新建目录，双栏协议切换，批量部署（IDeployable 统一部署循环，与文件部署同源：并发度可配/报告导出/失败重试） |
| 批量命令执行 | ✅ Tool 架构 | Telnet / SSH (libssh2) | 批量 Shell 命令，Telnet/SSH 切换，认证失败阻断 |
| WebSocket 通信 | ✅ Tool 架构 | WebSocket | Server/Client，控制台+消息事件流双栏（v2.12），默认 localhost + 可选 Token 认证，WSS 服务端自签名证书（测试用） |
| Modbus 集群测试 | ✅ Tool 架构 | Modbus TCP | 批量读写寄存器（0x01-0x04 正确映射、0x06/0x05 写入对话框、异常码中文展示），自动刷新 |
| 网络调试中继 | ✅ Tool 架构 | TCP/UDP/组播 透明代理 | 双向流量中继，Hex+ASCII 实时视图，数据导出，流量录制(.nrec)与按原始时序回放 |
| OPC UA 客户端 | ✅ Tool 架构 | OPC UA (open62541 + mbedTLS) | None / Basic256Sha256（Sign & Encrypt），匿名/用户名/证书认证，服务器证书 TOFU 指纹确认，批量读/写节点，DataChange 订阅，地址空间浏览 |
| 设备任务中心 | ✅ 任务中心页（非 Tool 框架） | 复用 FTP/SFTP/Telnet/SSH 适配器 | 任务模板版本化持久化（拒绝凭据入库）、部署→命令→重启→恢复编排执行、执行记录三级持久化与历史筛选、失败阶段恢复、任务运行 CSV/HTML 报告导出 |

---

## 技术架构

### 双层架构

```
Qt Shell (Widget)          Framework Layer           Adapter Layer
─────────────────          ─────────────────         ──────────────
NavBar 导航栏               ToolHost (桥接)          IProtocolAdapter
DeviceBusWidget             ToolRegistry (注册表)      ├─ FtpAdapter
QStackedWidget 工作区        ToolBackend (基类)         ├─ TelnetAdapter
darkstyle.qss / darkstyle-light.qss（双主题）  ToolWidget (基类)          ├─ SshAdapter (SFTP)
      ↕                          ↕                    ├─ OpcUaAdapter
  lwmsgq 消息队列            ServiceManager            └─ ProtocolRegistry
      ↕                          ↕                         ↕
  AppState                   ServiceTask               libcurl / libssh2 / QTcpSocket
```

**文档中心**：[docs/README.md](docs/README.md)（00-开发规范 / 01-白皮书 / 02-需求分析 / 03-设计 / 04-使用手册 / 05-部署文档 / 06-运营与文章，文档是唯一对外标准）

**设计文档**：[架构设计](docs/03-设计/方案设计/2026-07-04-工具框架设计.md) | [实施计划](docs/03-设计/实施计划/2026-07-04-工具框架计划.md) | [FTP 双栏重构设计](docs/03-设计/方案设计/2026-07-25-FTP双栏重构设计.md) | [v2.5 功能补完设计](docs/03-设计/方案设计/2026-07-26-v2.5-ftp-scp-功能补完设计.md)

### 第三方库

| 库 | 用途 |
|----|------|
| lwserverbase | 服务框架（ServiceTask 生命周期 / ConfigManager） |
| lwcommunicate | 网络通信库（TCP/UDP/Serial 连接池 + 自动重连） |
| lwlog | 管道式日志（Filter → Formatter → Appender） |
| lwmsgq | 线程安全消息队列（发布/订阅解耦） |
| lwcomm | 跨平台工具库（文件系统 / Base64 / 字符串 / 时间） |
| tinyxml2 | XML 解析（插件清单 manifest.xml） |
| open62541 | OPC UA 客户端（单文件分发，UA_MULTITHREADING=100；MPL-2.0） |
| mbedTLS | 密码学/X.509/TLS 基础库（open62541 加密后端；3.6.8，Apache-2.0） |
| libcurl | FTP/FTPS 文件传输 |
| libssh2 | SSH 命令通道 + SFTP 文件子系统 |
| SQLite | ConfigStore 配置持久化（Qt Sql） |

---

## 快速开始

### 预编译版（推荐）

从 [Releases](../../releases) 下载 `DeviceForge-v2.18.0-win64.zip`，解压后运行 `DeviceForge.exe`。

> 需要安装 [Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe)（如已安装 VS2022 可跳过）。
### 从源码构建

```bash
mkdir build && cd build
cmake .. -DCMAKE_PREFIX_PATH="D:\Qt\6.11.1\msvc2022_64"
cmake --build . --config Release
```

示例路径可替换为本机实际 Qt 6.11.1 `msvc2022_64` 目录；或在调用一键脚本前设置 `QT_PREFIX`（例如 `set QT_PREFIX=D:\Qt\6.11.1\msvc2022_64`）。`build.bat` 会自动清理缓存、配置并编译；未显式设置时按 `D:\Qt`、`C:\Qt` 顺序探测。

### Visual Studio

运行 `build.bat` 后打开生成的 `build/DeviceForge.sln` 即可（旧 `DeployMaster.vcxproj` 已移除，CMake 是唯一构建系统）。

### CI

- 日常 CI：`.github/workflows/ci.yml`，push/PR 到 `main` 时在 Windows + Qt 6.9.2 下分别构建 Debug/Release，并运行全部 CTest、Python 工具测试和版本一致性检查。
- 手动发布验收：`.github/workflows/release-validation.yml`，仅由 `workflow_dispatch` 启动 Release 构建、CTest 与 `windeployqt`，生成绿色 zip 后从全新解压目录在隔离 Qt SDK 的环境中执行 UI 冒烟，并且只上传 portable zip artifact；它不会创建 GitHub Release 或 Tag。NSIS 自动化与安装包分发因现有递归卸载语义不安全而阻塞，必须由独立 PATCH 修复后恢复；既有 `v2.8.0` Tag 不变。

---

## 系统要求

| 依赖 | 版本 |
|------|------|
| Qt | 6.11.1（Core/Gui/Widgets/Network/SerialBus/WebSockets/Sql/Concurrent） |
| MSVC | Visual Studio 2022 (v143) |
| CMake | 3.22+ |
| libcurl | 8.16.0（已内置 `lib/libcurl-x64.dll`） |
| 操作系统 | Windows 10/11 x64 |

---

## 项目结构

```
DeviceForge/
├── src/
│   ├── app/             # 应用壳（main.cpp + DeviceForge 主窗口 + .ui/.qrc/.rc + 主题/图标）
│   ├── adapter/         # 协议适配器（FtpAdapter / SshAdapter / TelnetAdapter / OpcUaAdapter / ProtocolRegistry / IDeployable）
│   ├── framework/       # 框架层（ToolBackend / ToolWidget / ToolHost / ToolRegistry / AppState）
│   ├── config/          # 配置持久化（ConfigStore / DpapiCrypto / SettingsDialog）
│   ├── logging/         # LogBridge（Qt → lwlog）
│   ├── ui/              # UI 组件（NavBar / DeviceBusWidget）
│   ├── tools/           # Tool 实现（FtpDeployTool / TelnetTool / WebSocketTool / ModbusTool / NetRelayTool / OpcUaClientTool）
│   ├── updater/         # OTA 在线更新（UpdateChecker / UpdateDialog / Updater.exe）
│   ├── utils/           # 工具类（FormatUtils）
│   └── thirdparty/      # 第三方库
├── docs/                # 文档中心（索引见 docs/README.md）
│   ├── 00-开发规范/      # 强制行为准则（16 条）+ SDD 流程 + 评审检查单
│   ├── 01-白皮书/        # 白皮书 / 产品路线图 / 版本发布与 Tag 规范
│   ├── 02-需求分析/      # 需求文档
│   ├── 03-设计/          # 方案设计 / 实施计划（过程归档）
│   ├── 04-使用手册/      # 用户手册 / 接口参考 / 架构设计
│   ├── 05-部署文档/      # 构建 / 部署 / 安全 / 调试指南
│   ├── 06-运营与文章/    # 运营流程 / articles 技术文章
│   └── images/          # 界面截图
├── include/curl/        # libcurl 头文件
├── lib/                 # libcurl / libssh2 二进制
├── CMakeLists.txt       # CMake 构建
└── AGENTS.md            # AI 助手知识库（导航层，细节源见 CLAUDE.md 与 docs/）
```

---

## 里程碑

| 版本 | 日期 | 内容 |
|------|------|------|
| **2.17.0** | 2026-11-07 | UI 视觉语言重构（Instrument 双主题：亮色冷灰画布 + 深青信号 / 深色炭黑 + 亮青信号，色值单源 `ThemeTokens.h` + `theme_guard.py` 守卫）；文件管理全面 TC 化（单行操作栏 + ⚙ 折叠选项、宽屏几何、驱动器按钮条、多标签、F2/F3/F4/F5/F6/F7/F8/Delete/Enter/Backspace、列头排序、路径历史补全、表格内打字即定位、目录递归复制、中文文件名、选中态实底反色、日志默认折叠）；测试基线 **54** 目标。详见 `RELEASE_NOTES.md` |
| **2.16.0** | 2026-10-23 | 设备栏标签分组版：第 1 行只显已选 chips + 「设备 ▾」分组菜单（标签即分组、零迁移）+ 双击/右键「打开这台设备」按端点协议跳页（含部署页设备下拉与远程目录重建）+ 未选择设备＝没有目标的语义统一（**现场可见变更**）+ 标签归一单源化（含两处放宽例外）+ SylixOS FTP 三禁单源化与静态守卫（#59 闭环）；测试基线 **53** 目标。详见 `RELEASE_NOTES.md` |
| **2.15.0** | 2026-10-20 | 全量收编版：文件夹条目三入口递归展开镜像部署（单次 5000 条目上限整体拒绝、远端子目录自动创建；**含 SFTP 目录落点加深一层的行为变更**）+ 清单去 1000 条隐性截断（显式 limit 逐字不变）+ 保存为模板与导入共用落库通道 + 运行终态聚合单源 + 运行级已确保远端目录复用 + 部署页工具栏两行化（1366/1280 不再右侧裁切）+ 模板编辑器批量刷表与空目录提示。已知问题：SylixOS FTP 三禁未单源化（#59，留 v2.16）。详见 `RELEASE_NOTES.md` |
| **2.14.1** | 2026-10-18 | 评审后续波补丁版：主窗口初始几何主屏优先兑现（兑现 WindowPlacement 调用方契约）+ 传输层目录条目口径钉桩（回归用例+注释/手册就实：单发与模板同走 TransferExecutor，仅普通文件可部署）（此句对单发路径失实，2026-10-20 v2.15 波2 勘误：DeployJob 一直展开目录，见 RELEASE_NOTES/CHANGELOG [2.14.1] 注记）+ v2.13 规格校验文案勘误注记 |
| **2.14.0** | 2026-10-18 | 加固与可见性版：部署页「保存为模板」（v2.11 承诺兑现）+ 任务中心加固批（校验单源/异常脱敏/重试文案分档/档案落盘回滚/凭据降级定档）+ WebSocket 五项（事件流对端列、方向/主题过滤、Token 常量时间+256 上限、丢弃计数语义、运行输入守卫）+ 冒烟修复批（编辑器按钮接线、条目移除、任务中心页显刷新、双屏初始放置）；全量测试 49 目标 |
| **2.13.0** | 2026-10-16 | 轻还债版：任务模板跨机迁移（导出/导入文件通道，格式契约带版本闸）+ 任务模板编辑器（产品内新建/编辑/删除）+ 还债波（档案端点同键校验、GBK 明示换码、警告清零、手册/规格口径归一、smoke 环境预检）；全量测试 46 目标 |
| **2.12.0** | 2026-10-14 | 三大界面重构：WebSocket 双栏控制台 + 实时事件流（Token DPAPI）、MODBUS 多 PLC 主看偶写重构（档案身份 + 轮询调度器 + 逐寄存器视图）、文件管理增强（元数据列 / Ctrl+M 目录对比 / F4 在线预览编辑回传）；新增 9 个测试目标（全量 45） |
| **2.11.1** | 2026-10-08 | 现场反馈可用性补丁：设备编辑器协议下拉与凭据就地创建（DPAPI）、综合日志折叠条常驻+比例记忆、批量命令结果表列宽可拖动；新增 2 个测试目标（全量 36） |
| **2.11.0** | 2026-10-08 | 设备任务中心：统一设备档案（DeviceProfile/DeviceRegistry + 旧设备列表兼容迁移）、任务模板库（TaskTemplateStore，版本化 + 凭据拒绝）、执行引擎（TaskExecutionEngine，部署→命令→重启→恢复编排 + retryFailed 阶段恢复 + 重启断开按预期成功）、执行记录持久化（TaskRunStore，名称/地址不可变快照 + 筛选 + 保留清理 + 脱敏）、三栏任务中心页与设备总线档案编辑、任务运行报告 CSV/HTML；新增 7 个测试目标（全量 34） |
| **2.10.0** | 2026-09-29 | 统一批量命令下发内核（BatchCommandRunner：Telnet/SSH、超时、重试、取消）+ 部署后仅对成功设备重启（重启断开识别为预期成功）+ FTP 部署重启参数持久化 |
| **2.9.1** | 2026-09-26 | 修复 FTP QUOTE 响应写入失败；批量部署瞬时提交错误自动重连重试 |
| **2.9.0** | 2026-09-16 | 双栏上传/下载、本地复制与移动、批量部署统一可靠传输闭环；重试、校验、原子提交、取消、失败恢复与非原子告警 |
| **2.8.0** | 2026-08-22 | 并行批量部署（DeploymentRunner 线程池并发调度，并发度可配 1-8）+ 每设备实时进度（总进度节流聚合）+ 部署报告导出（CSV/HTML）+ 失败设备一键重试；顺带修复 FtpListParser 单数字日/小写 pm 解析缺陷与更新检查偶发退出阻塞 |
| **2.7.0** | 2026-08-19 | UX 收尾（远程列表/连接异步化不冻结 UI + 面板源选择器 + 系统文件拖入上传恢复 + 顺带项：readdir 错误上报/sort 降序 SWO 修复/像素验证测试）+ 全量健康评审修复 21 项（Modbus 映射/写入/异常码、Telnet 登录/超时/取消、WSS 自签名证书、NetRelay 背压等） |
| **2.6.0** | 2026-08-07 | SFTP 批量部署（IDeployable 部署接口 + SshAdapter 递归 mkdir 上传/清空目录/取消 + 部署循环协议化 + UI 解锁 FTP/SFTP 一键切换部署） |
| **2.5.0** | 2026-07-26 | FTP 重命名/新建目录 + 远程精确对比 + SFTP 文件管理 + SylixOS 适配（EPSV/MULTICWD/递归删除） |
| 2.4.0 | 2026-07-26 | FTP 双栏重构 + 布局现代化（NavBar + 胶囊设备栏 + 可折叠日志）+ 日志统一 |
| 2.3.0 | 2026-07-24 | ConfigStore 配置持久化（SQLite + DPAPI）+ OPC UA 订阅卡死修复 |
| 2.2.0 | 2026-07-18 | OTA 在线更新 + 远端预览重构 + CMake 标准构建 |
| 2.1.0 | 2026-07-09 | Modbus Tool 迁移 + NetRelayTool 网络调试中继（录制回放 .nrec）+ SSH 适配器 |
| 2.0.0 | 2026-07-04 | 插件化 Tool 架构 + Protocol Adapter 层 + 工业仪表盘主题 |
| 1.0.0 | 2026-06 | 7 模块功能完整，MVP+EventBus 架构（已废弃） |

[完整变更日志](CHANGELOG.md) · [发展路线图](ROADMAP.md)

---

## 注意事项

- FTP 凭证密码可通过 DPAPI 加密后持久化（SettingsDialog 开启）；未启用时每次启动手动输入
- OPC UA 客户端支持 None 与 Basic256Sha256（Sign & Encrypt）；服务器证书首次连接需按 SHA-256 指纹确认（TOFU，默认拒绝），信任库位于 `%APPDATA%\DeviceForge\opcua\trusted`
- SFTP 批量部署已支持：协议下拉选 SFTP 即可直接部署/拖拽上传（部署逻辑与 FTP 一致，复用 SSH 通道）
- VS 手动调试时需确保 `libcurl-x64.dll` 在输出目录（CMake 构建已自动处理）
