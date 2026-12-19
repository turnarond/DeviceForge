# DeviceForge v2.18.0 Release Notes

发布日期：2026-12-19 · 平台：Windows（x64）· 许可：MIT License

本版主题：**文件管理 TC 收尾 + 工程可信化（分层边界、OTA 更新可信链）**。

## 本版新增

### 一、文件管理 TC 收尾

- **常驻后台（系统托盘）**：关闭主窗口改为最小化到托盘（首次气泡提示），托盘双击/菜单恢复，菜单「退出程序」才真正结束进程，减少反复冷启动的等待。
- **F10 目录对比**：`F10` 成为左右栏目录对比快捷键（`Ctrl+M` 保留兼容），按钮文案同步为「目录对比 F10」。
- **可配置外部工具**：设置页可配置编辑/查看/对比命令（`%f` 文件、`%1`/`%2` 对比双方；留空用内置）。本地文件 F4/双击走外部编辑器、F3 走外部查看器，右键可调用外部 diff（仅两侧皆本地）。
- **自定义快速启动栏**：设置页按「名称 | 命令」配置，主窗口顶部生成同名按钮，以 `QProcess::startDetached` 拉起外部小工具，不阻塞主界面。

### 二、工程与可信化

- **分层边界重构**：`FtpFileInfo` 下沉 `src/common/`、`FtpListParser` 归位 `src/adapter/`、`ThemeTokens` 与 `RemoteFileModel` 归位 `src/ui/`；`ui/adapter/transfer` 对 `tools/` 的反向依赖与 `ui` 对 `app/` 的依赖归零。行为零变化。
- **分层守卫**：新增 `tools/devtools/layer_guard.py`（退出码 0/1/2/3、零证据即失败、基线双向校验、BOM 容错）。
- **OTA 更新可信链**：
  - 非 ASCII 路径（中文用户名/安装目录）全面改用 `QFile` 与宽字符 Win32 API；
  - 下载后按 `SHA256SUMS` 校验，缺失、重复、无对应条目或哈希不匹配一律**拒绝安装**；
  - 写回调内强制下载大小上限；解压前预检条目数与声明大小，超限不落盘；
  - 回滚改为真正还原；失败时如实提示并保留备份目录，不再谎报“旧版本已恢复”；
  - 新增 `tools/devtools/release_asset.py`：生成/校验/上传 zip 与 `SHA256SUMS`，发布前可门禁检查。

## 测试与验证

- 54 个 CTest 目标，本机全量 **54/54 通过**（受限环境需把 `TEMP`/`TMP` 指到可写目录）。
- 工具集 Python 测试 110 个用例通过；`layer_guard` 在真实仓库扫描 117 个文件、无越层依赖。
- **非 ASCII 路径验证**：已在中文目录下完成 `Updater.exe` 成功路径的手工端到端验证（2026-12-19：宽字符 manifest 读取 → 文件替换 → 清理备份 → 启动新版）。**回滚失败路径**仍仅由单元测试覆盖（`restoreDirectory`/`decideRollback`），未做端到端演练。

## 升级提示

- 本版无数据迁移；ConfigStore 键无删除/重命名，覆盖安装不会丢失设备档案与模板。
- OTA 更新现在要求 Release 同时提供 `DeviceForge-v2.18.0-win64.zip` 与 `SHA256SUMS`；缺少清单时更新会被拒绝（有意的 fail closed）。
- 便携包解压覆盖即可；配置文件位于用户目录（ConfigStore SQLite）。

## 下载

- `DeviceForge-v2.18.0-win64.zip`
- `SHA256SUMS`
