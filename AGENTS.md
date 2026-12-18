# AGENTS.md

DeviceForge 工程会话指引。架构细节见 `CLAUDE.md`；二者冲突时，以 `CMakeLists.txt`、`tests/CMakeLists.txt`、脚本和实际目录为准。

## 项目速览

- Windows x64 工业部署调试工具：Qt 6.11.1 + C++17，CMake 是唯一构建系统（无 `.vcxproj`）。
- 应用壳在 `src/app/`（`main.cpp`、`DeviceForge.cpp/.ui/.qrc/.rc`、双主题 QSS）。
- 版本唯一来源是 `CMakeLists.txt` 的 `project(DeviceForge VERSION ...)`；改版本须同步 `src/app/DeviceForge.rc`、`README.md`、`CHANGELOG.md`、`CLAUDE.md`。
- 交互与文档用中文；专有名词保留原文。

## 构建与测试命令

```powershell
# 一键构建（清旧缓存 -> VS2022 生成器 -> Release）
./build.bat

# 等价手动流程
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="D:/Qt/6.11.1/msvc2022_64"
cmake --build build --config Release

# 测试必须在 build/ 下执行（仓库根 ctest 会显示 0 个测试）
cd build
ctest -C Release --output-on-failure
ctest -C Release -R tst_panel_async --output-on-failure   # 单个目标
```

- `build.bat` 顶部硬编码 `c:\Qt\6.11.1\msvc2022_64`；本机 `build/CMakeCache.txt` 实际用的是 `d:/Qt/6.11.1/msvc2022_64`。Qt 不在默认位置时改脚本 `QT_PREFIX` 或显式传 `-DCMAKE_PREFIX_PATH`。
- 产物：`build/Release/DeviceForge.exe`（Debug 为 `DeviceForged.exe`，`DEBUG_POSTFIX d`）；解决方案 `build/DeviceForge.sln`。
- 只重编一个测试目标：`cmake --build build --config Release --target tst_remote_model`。

## 构建陷阱（勿“修复”）

- 全局强制 `_ITERATOR_DEBUG_LEVEL=0` 且统一 `/MD`（含 Debug）：thirdparty 是 Release 预编译库，混用会导致跨库 `std::string` 布局不一致、堆损坏。
- `/utf-8` 必须保留：源码含中文字面量与中文注释。
- POST_BUILD 会把 `lib/libcurl-x64.dll` **改名**为 `libcurl.dll` 复制到输出目录（导入库按此名解析），并复制 `libssh2.dll`、`Updater.exe`、`plugins/sqldrivers/qsqlite.dll`。缺 `qsqlite.dll` 时 `ConfigStore::open()` 失败。
- `lib/` 是预编译 `.lib`，头文件在 `src/thirdparty/`；依赖链 `lwcomm -> lwevent -> lwmsgq -> lwlog -> lwcommunicate -> lwserverbase`，改链接顺序前先读 `CMakeLists.txt`。
- open62541 是单文件分发版：功能开关在头文件 `#define` 块，禁止用 `-DUA_ENABLE_X=0` 覆盖（open62541 用 `defined()` 判断，传 `=0` 反而激活代码路径）。

## 测试约定

- 当前 16 个 CTest 目标，源在 `tests/`，逐目标在 `tests/CMakeLists.txt` 注册。
- 没有公共“被测库”：每个测试直接编译被测生产 `.cpp` 和依赖 TU，并自行链接依赖（常见 `lwserverbase`、`libcurl`、`libssh2`、`Qt6::SerialBus`）。新增测试要补齐这些，否则链接失败。
- CTest 用 `ENVIRONMENT_MODIFICATION` 前插 Qt `bin`（部分目标还要 `QT_PLUGIN_PATH` 或 `lib/`）。直接双击/裸跑测试 exe 会报 `0xc0000135`（DLL 缺失），需自行设置 `PATH`。
- 新增测试后要重新配置并构建，再在 `build/` 下用 `ctest -R <名字>` 验证。

## 架构约定

- 双层架构：Qt Widget 壳 + `lwserverbase` 服务核。Tool = `ToolBackend`（`ServiceTask`）+ `ToolWidget`（`QWidget`），经 `lwmsgq` 解耦。
- 协议统一走 `IProtocolAdapter` + `ProtocolRegistry`；文件传输/部署能力走 `IDeployable`（`FtpAdapter`/`SshAdapter`）。
- `ToolHost` 目前只被实例化：所有 Tool 由 `DeviceForge` 主窗口直接创建（它只支持单个活跃 Tool）。除非需求明确，不要顺手“迁移到 ToolHost”。
- 双栏文件 UI 统一在 `src/ui/FileBrowserPanel` + `IFileSource`（`LocalFileSource`/`RemoteFileSource`）；部署目标是右侧远程面板当前路径。
- 常驻/并发代码注意 7×24 稳定性：连接、线程、定时器都要有停止/回收路径（见 `docs/04-构建与部署/` 与既有评审修复）。

## 文档与版本

- `docs/` 是对外标准。一级目录为中文+序号（`01-方案设计`、`02-实施计划`、`03-架构与接口`、`04-构建与部署`），另有 `images/`、`articles/` 与顶层英文交付文件（`architecture.md`、`api-reference.md`、`user-guide.md`、`build-guide.md`、`security.md`）。
- 改接口/架构/行为必须同步对应文档；文档与代码不一致按缺陷处理。
- 每版本更新 `CHANGELOG.md`；同步 `ROADMAP.md`、`docs/白皮书.md`。
- `docs/superpowers/` 是本地 SDD 历史，已被 `.gitignore` 忽略，不要当作对外文档提交。

## 工程规范（engineering-playbook）

- 规则源：`D:\personal\iscs\engineering-playbook\`（私有，只读引用，勿复制进本仓）。入口 `skills/engineering-playbook/SKILL.md`；可移植规则 `03-可移植模板/ENGINEERING-PLAYBOOK.md`；C++ 画像 `skills/engineering-playbook/references/profiles/cpp.md`。
- 已接入：`.engineering-playbook.json`（skillVersion 0.3.0，profile `cpp`，adopted 2026-12-18），检查器已复制到本仓 `scripts/`。
- 升级/体检：`python D:/personal/iscs/engineering-playbook/skills/engineering-playbook/scripts/playbook.py upgrade|doctor --dir D:/personal/DeviceForge`
- 自测：`python scripts/test_checkers.py`（当前全过；credential 扫描因未安装 `check_credentials.py` 为 SKIP，按 R26 记“不可用”，不得写成 PASS）。
- 变更卡/评审/发布门：`scripts/check_change_card.py`、`check_review_evidence.py`、`release_gate.py`、`freeze_baseline.py`、`check_baseline_order.py`；模板在 `references/templates/`。
- `adopt` 未创建 `doc/` 骨架：本仓文档根仍是 `docs/`，变更卡写到 `docs/02-实施计划/changes/<id>.md`（与 playbook 默认 `doc/02-需求分析/` 的本地差异，R19 允许）。
- 不得自行修改规则文件或 marker（规则 R19）：规则变更须用户显式发起，先展示 diff、取得许可再提交。
- 本仓会话纪律：未经明确许可禁止 `commit`/`push`；一个逻辑变更一个 commit，消息 `<类型>(<范围>): <中文摘要>`（feat/fix/refactor/docs/test/chore/build）；新功能/修复先建分支，不在 `main` 直接堆改动。
- `.claude/`、`.omc/`、`.superpowers/`、`.vs/`、`build/`、`dist/`、`x64/`、`Testing/` 等是本地或被忽略产物，勿提交。

## 已知漂移（以可执行源为准）

- `CLAUDE.md`/`README.md` 提到 `.github/workflows/msbuild.yml`，但仓库没有 `.github/` 且它被 `.gitignore` 忽略 → 实际无 CI，验证必须在本地完成。
- `ROADMAP.md` 写 13 个测试目标，实际 16 个（`tests/CMakeLists.txt`）。
- `RELEASE_NOTES.md` 仍是 v2.1.0 内容；版本以 `CMakeLists.txt` + `CHANGELOG.md` 为准。
