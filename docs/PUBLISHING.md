# CursorMotion 发布与国内镜像指南

本文说明如何把 CursorMotion 发布成「别人双击安装、重启后自动生效、设置里能一键更新」的正式版本，以及如何同步国内镜像让大陆网络也能正常检查和下载更新。

## 1. 发布物一览

运行 `tools\package_release.ps1` 后，`release\` 目录包含：

| 文件 / 目录 | 说明 |
|---|---|
| `CursorMotionSetup-vX.Y.Z.exe` | 傻瓜式图形安装器（内嵌主程序，默认勾选开机自启 + 增强覆盖） |
| `CursorMotion-portable-vX.Y.Z.exe` | 免安装单文件主程序 |
| `CursorMotion-vX.Y.Z-source.zip` | 源码包（含 `assets/cursors/*.svg`、`tools/`、`docs/`，可独立重编） |
| `CursorMotion-vX.Y.Z-backup-YYYYMMDD.zip` | 完整离线备份（安装器 + 便携版 + 源码 + 说明 + 校验 + update.json） |
| `update.json` | 应用内「检查更新」读取的清单（version / notes / setup / sha256 / size / url / mirrors / page） |
| `mirror\` | **镜像分支载荷**：`update.json` + 安装器，推到孤儿分支 `mirror` 后由 jsDelivr 提供国内加速 |
| `README.md` / `INSTALL.txt` / `SHA256SUMS.txt` / `RELEASE_NOTES.md` | 文档、校验与发行说明 |

同时（除非 `-NoBackupCopy`）会把安装包、备份 zip、`INSTALL.txt` 复制到 `文档\CursorMotion-Backup\` 作为本机永久备份。

`update.json` 的 `mirrors` 会自动包含：

- `https://cdn.jsdelivr.net/gh/<Repo>@mirror/CursorMotionSetup-vX.Y.Z.exe`（Repo 不是占位符时）
- 你额外通过 `-Mirrors @('https://...')` 传入的地址（Gitee / GitCode / 自建 OSS 等）

## 2. 一次性准备

1. 安装 Git 与 [GitHub CLI](https://cli.github.com/)：
   ```powershell
   winget install GitHub.cli
   ```
2. 登录 GitHub（只需一次）：
   ```powershell
   gh auth login
   ```
3. 确认 `git config user.name` / `user.email` 已配置（未配置时脚本会自动填默认值）。

## 3. 发布新版本（推荐流程：CI 自动签名发布）

正式发布从 **v1.0.0** 开始，正式发布包必须经过 **SignPath Foundation 开源代码签名**：`.github/workflows/release.yml` 会在 GitHub-hosted Windows runner 上先构建并签名主程序，再用 `build.ps1 -SkipMain` 把已签名主程序嵌入安装器并签名安装器，最后校验 PE 元数据/签名/内嵌载荷哈希、打包并更新 GitHub Release 与 `mirror` 分支。首次接入请先按 [SIGNPATH.md](SIGNPATH.md) 完成 SignPath 申请（实际为 HubSpot 表单，包含必填 Reputation、Code signing policy 与隐私政策要求）、项目/策略/artifact configuration 配置与仓库密钥设置（`SIGNPATH_API_TOKEN`、`SIGNPATH_ORGANIZATION_ID`）。未配置签名凭据时 Release 工作流会直接失败，避免发出未签名安装包；当前首批 v1.0.0 为先行发布的未签名构建，SignPath 审核通过后通过替换同一版本发布更新为签名资产。

仓库已配置 `.github/workflows/release.yml`，发版只需要「改版本号 → 本地验证 → 提交并推 tag」，其余由 CI 完成：

```powershell
# 1. 同步提升版本号（必须完全一致，CI 与打包脚本都会校验）
#    src\common.h             kAppVersion[]  = L"X.Y.Z"
#    setup\setup_main.cpp     kSetupVersion[] = L"X.Y.Z"

# 2. 本地完整验证（建议每次发版都执行；本地产物未签名，只用于验证）
.\build.ps1 -Repo YanceyW/CursorMotion -SkipSetup
.\build.ps1 -Repo YanceyW/CursorMotion -SkipMain
.\tools\verify_release.ps1
.\dist\CursorMotion.exe --selftest
.\dist\CursorMotion.exe --render-preview build\preview.png
.\dist\CursorMotion.exe --render-settings build\settings.png
.\dist\CursorMotion.exe --update-info
.\tools\package_release.ps1 -Repo YanceyW/CursorMotion -SkipBuild -NoBackupCopy
.\tools\verify_release.ps1 -IncludeRelease
Remove-Item -Recurse -Force release

# 3. 提交并打 tag
git add -A
git commit -m "release: CursorMotion vX.Y.Z"
git tag -a vX.Y.Z -m "CursorMotion vX.Y.Z"
git push origin main
git push origin vX.Y.Z

# 4. 等待 GitHub Actions → Release 完成后核验
gh run list --workflow release.yml --limit 3
gh release view vX.Y.Z --json assets,url
.\dist\CursorMotion.exe --update-selftest https://cdn.jsdelivr.net/gh/你的用户名/CursorMotion@mirror/update.json
```

CI 执行内容（见第 5 节）会自动内嵌当前仓库更新源、检查 tag 与版本一致、两阶段通过 SignPath 签名并校验签名/内嵌载荷、运行自测/设置快照/更新源断言、打包并创建（或按需替换）GitHub Release 与 `mirror` 分支。完成后，已安装官方版本的用户只需打开设置「系统」页（或托盘右键）点击「检查更新」，在弹窗确认后即可下载、校验并自动覆盖更新（保留原设置与安装目录）。

> **替换已存在版本的 Release**（例如把 v1.0.0 的未签名先行版替换为签名版）：将标签移动到包含签名流水线的提交后推送 tag（tag 事件会自动允许替换同名 Release），或在 Actions 页面运行 `Release` 工作流并填写 `tag=v1.0.0`、`replace_existing=true`。工作流会以新签名资产覆盖同名资产、删除过期旧资产（如旧的日期备份包）、更新发布说明并刷新 `mirror` 分支。替换同一版本不会通知已经安装该版本的用户；需要覆盖他们请发布新版本号（如 `v1.0.1`）。

> 更新源守卫：`tools\package_release.ps1` 在 `-Repo` 为空、仍为占位 `OWNER/CursorMotion` 或不是 `owner/repo` 格式时会直接报错；同时运行 `--update-info` 断言产物内嵌指定仓库且 `has_source=1`。普通本地开发构建（`.\build.ps1` 不带 `-Repo`）可编译运行，但不会显示「检查更新」入口。
>
> 本地分支上未推送的版本不会影响线上用户：只有推送 `v*` tag 才会触发 CI 发布。发布前务必确认远端 `main` 和 tag 就是想要发布的提交。

## 4. 手动兜底发布（Actions 不可用时）

```powershell
.\tools\package_release.ps1 -Repo 你的用户名/CursorMotion
git add -A
git commit -m "release: CursorMotion vX.Y.Z"
git tag -a vX.Y.Z -m "CursorMotion vX.Y.Z"
git push -u origin main
git push origin vX.Y.Z
```

如果 Actions 未自动运行，或需要本机手工发布：

1. 到 GitHub 仓库网页 → Releases → Draft a new release；
2. 选择 tag `vX.Y.Z`，把 `release\RELEASE_NOTES.md` 内容粘进说明；
3. 上传 `release\` 下除子目录外的全部文件（**尤其要上传 `update.json`**，这样 `releases/latest/download/update.json` 可用）；
4. 按下面命令更新孤儿 `mirror` 分支：

```powershell
$wt = "build\_mirror_wt"
if (Test-Path $wt) { git worktree remove --force $wt; Remove-Item -Recurse -Force $wt -ErrorAction SilentlyContinue }
git worktree add --detach $wt
git -C $wt checkout --orphan mirror
Get-ChildItem -LiteralPath $wt -Force | Where-Object { $_.Name -ne '.git' } | Remove-Item -Recurse -Force
Copy-Item release\mirror\* $wt -Force
git -C $wt add -A
git -C $wt commit -m "mirror: CursorMotion vX.Y.Z"
git -C $wt push --force origin HEAD:refs/heads/mirror
git worktree remove --force $wt
```

`tools\publish_github.ps1` 是早期的一键本地打包 + 提交 + 推送 + 创建 Release 的辅助脚本；它不经过 SignPath 签名，正式发布请使用第 3 节的 CI 流程，避免发出未签名安装包或遗漏 `update.json` / `mirror` 分支更新。

## 5. GitHub Actions 自动发布

- 推送形如 `v*` 的 tag（例如 `git push origin vX.Y.Z`）会触发 `.github/workflows/release.yml`：
  1. 校验 tag 与 `src\common.h` 的 `kAppVersion` 一致、导出 `VERSION`，并检查 `SIGNPATH_API_TOKEN` / `SIGNPATH_ORGANIZATION_ID` 已配置；
  2. MSYS2 UCRT64 MinGW 构建主程序（`-SkipSetup`），写入 `-Repo ${{ github.repository }}` 作为内嵌更新源；`build.ps1` 自动按版本号生成 PE `VERSIONINFO`；
  3. 上传未签名主程序 artifact，调用 SignPath（`cursormotion-main` / `release-signing`，传入 `parameters.version`，等待人工批准最长 3600 秒）签名并下载签名后主程序；
  4. `build.ps1 -SkipMain` 把已签名主程序嵌入并重建安装器；上传未签名安装器 artifact，调用 SignPath（`cursormotion-setup` / `release-signing`，传入 `parameters.version`）签名并下载签名后安装器；
  5. `tools\verify_release.ps1 -RequireSigned` 校验两份 PE 版本元数据、签名、时间戳与安装器内嵌载荷哈希；
  6. `Start-Process` 运行签名主程序的 `--selftest`、`--render-preview`、`--render-settings`、`--update-info`，断言退出码、更新源仓库与 `has_source=1`；
  7. `package_release.ps1` 按签名后的文件重新计算 `update.json` / `SHA256SUMS.txt` 并打包 `release\`（发布说明自动附带 `Code signing policy`）；`verify_release.ps1 -RequireSigned -IncludeRelease` 校验发布目录、mirror 与哈希；
  8. `gh release create`（或替换已有 Release：上传覆盖同名资产并删除过期旧资产）上传全部资产（含 `update.json`）；
  9. 强制推送 `release\mirror\*`（`update.json` + 签名安装器）到孤儿 `mirror` 分支供 jsDelivr 加速。
- 也可在 Actions 页面手动 `workflow_dispatch`，填写 tag（留空则用 `src\common.h` 的 `kAppVersion`；填写的 tag 必须与版本号一致）；替换已有同名 Release 时勾选 `replace_existing`。
- CI 构建自动写入当前仓库为更新源，生成的 `update.json` 的 `mirrors` 自动带 jsDelivr 安装器地址。

## 6. 国内镜像方案

### 6.1 jsDelivr 镜像分支（默认，零运维）

`mirror` 分支只放两个文件：`update.json` 和 `CursorMotionSetup-vX.Y.Z.exe`。

- 更新清单：`https://cdn.jsdelivr.net/gh/<user>/CursorMotion@mirror/update.json`
- 安装包：`https://cdn.jsdelivr.net/gh/<user>/CursorMotion@mirror/CursorMotionSetup-vX.Y.Z.exe`

主程序启动「检查更新」时的清单尝试顺序：

1. `config.ini [Update] Url=`（自定义优先，可填 Gitee/GitCode/自建地址）
2. 构建时 `-Mirror` 写入的 `CM_UPDATE_MIRROR`
3. `cdn.jsdelivr.net/gh/<repo>@mirror/update.json` ← **国内镜像**
4. `github.com/<repo>/releases/latest/download/update.json` ← GitHub Release 权威兜底
5. `cdn.jsdelivr.net/gh/<repo>@main/update.json`
6. `raw.githubusercontent.com/<repo>/main/update.json`

拿到清单后，更新窗口展示版本号、安装包大小与 `notes`（支持换行/条目，显示在可滚动区域）；点击「立即更新」后按 `url` → `mirrors` 顺序下载安装包，逐个校验 `size` 与 `sha256`。窗口会显示四步状态、进度条、已下载/总量、实时网速与预计剩余时间，并支持取消下载与失败重试。校验通过后点击「开始安装」，以 `--update` 启动安装器；安装器显示安装进度、安装完成与正在重启软件，保留原安装目录、开机自启与增强显示状态，原子替换主程序并自动重启；随后新启动的主程序读取 `%APPDATA%\CursorMotion\update_complete.txt` 显示「更新完成」托盘气泡。旧版安装器的更新器只传 `--update` 时，安装器同样会根据自身所在 `%APPDATA%\CursorMotion\Update` 目录自动识别为更新并显示安装进度窗口。

**缓存刷新**：jsDelivr 对分支文件有 CDN 缓存。刚推送 mirror 分支后如果读取到旧版，可访问以下任一地址强制刷新（返回 JSON 结果）：

```
https://purge.jsdelivr.net/gh/<user>/CursorMotion@mirror/update.json
https://purge.jsdelivr.net/gh/<user>/CursorMotion@mirror/CursorMotionSetup-vX.Y.Z.exe
```

> 注意：jsDelivr 单文件大小上限约 20 MB。当前安装器 < 1 MB 完全没问题；若将来内置大量位图/字体超过上限，请改用下方 Gitee / GitCode / 自建 OSS 方案。

### 6.2 Gitee / GitCode / 自建 OSS（可选补充）

1. 在 Gitee 或 GitCode 建同名仓库（GitCode 支持从 GitHub 一键导入），把 `update.json` 与安装器上传到该仓库的 Release 或 `mirror` 分支（保持文件名一致）。
2. 打包时把这些直链写入清单，例如：
   ```powershell
   .\tools\package_release.ps1 -Repo 你的用户名/CursorMotion `
       -Mirrors @('https://gitee.com/你的用户名/CursorMotion/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe',
                 'https://gitcode.com/你的用户名/CursorMotion/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe')
   ```
   重新打包后，`update.json` 会合并 jsDelivr 与这些镜像地址；同时把新 `update.json` 同步到对应仓库。
3. 也可以把 Gitee/自建地址直接写进 `%APPDATA%\CursorMotion\config.ini`：
   ```ini
   [Update]
   Repo=你的用户名/CursorMotion
   Url=https://gitee.com/你的用户名/CursorMotion/raw/main/update.json
   Page=https://github.com/你的用户名/CursorMotion/releases
   ```
4. 网盘（蓝奏云/123 云盘）只能作为发布页里的手动下载兜底，更新器无法自动拉取。

## 7. 发布前检查清单

```powershell
# 1. 版本号同步：src\common.h kAppVersion 与 setup\setup_main.cpp kSetupVersion 必须一致
# 2. 构建（两阶段本地验证；正式签名由 CI 完成）并跑自测 / 预览 / 设置快照 / 更新源检查
.\build.ps1 -Repo YanceyW/CursorMotion -SkipSetup
.\build.ps1 -Repo YanceyW/CursorMotion -SkipMain
.\tools\verify_release.ps1
.\dist\CursorMotion.exe --selftest
.\dist\CursorMotion.exe --render-preview build\preview.png
.\dist\CursorMotion.exe --render-settings build\settings.png
.\dist\CursorMotion.exe --update-info
# 3. 实机冒烟（会短暂接管鼠标并做点击穿透/滚轮/聚光断言；锁屏时返回退出码 2）
.\dist\CursorMotion.exe --verify-live build\verify_live
# 4. 打包（含 mirror\、源码包、备份、Documents 备份；会校验安装器版本与内嵌更新源）
.\tools\package_release.ps1 -Repo 你的用户名/CursorMotion -SkipBuild
# 5. 校验 update.json（UTF-8 无 BOM）与 SHA256SUMS
Get-Content release\update.json -Encoding UTF8
Get-Content release\SHA256SUMS.txt
# 6. 用真实清单做一次下载+哈希自测（本地或线上均可）
.\dist\CursorMotion.exe --update-selftest https://cdn.jsdelivr.net/gh/你的用户名/CursorMotion@mirror/update.json
```

- 源码包完整性：解压 `release\CursorMotion-vX.Y.Z-source.zip` 后单独运行 `.\build.ps1 -SkipSetup` 应能编过（证明 `assets/cursors/*.svg`、`tools/` 都在包内）。
- 发布后核验：GitHub Release 资产齐全（setup / portable / source / backup / update.json / SHA256SUMS.txt / INSTALL.txt），发布说明包含 `Code signing policy`；`Get-AuthenticodeSignature` 检查 setup/portable 均为 `Valid` 且签名者为 SignPath Foundation、带时间戳；PE 版本信息 ProductName/ProductVersion/FileVersion/OriginalFilename 正确；`update.json` 的 `version`、`size`、`sha256` 与实际安装包一致，`mirror` 分支包含相同 `update.json` 与安装包；建议在打包工作区用 `tools\verify_release.ps1 -RequireSigned -IncludeRelease` 复核，并对公开清单执行一次 `--update-selftest`。签名接入与限制见 [SIGNPATH.md](SIGNPATH.md)。
- 用户升级路径：已安装官方构建（内嵌真实更新源）的旧版本，点击「检查更新」→ 确认 → 下载校验 → 自动启动安装器并重启，无需手动改配置或重新下载；更早的占位源版本需手动安装一次官方安装包，之后即可一键更新。

## 8. 常见问题

| 现象 | 处理 |
|---|---|
| `gh` 未安装 / 未登录 | `winget install GitHub.cli` 后 `gh auth login`；或按第 4 节手动发布 |
| `git push` 失败 | 检查网络/代理与 GitHub 凭据；`git remote -v` 确认 `origin` |
| jsDelivr 读到旧 update.json | 调 purge 地址刷新缓存；确认 `mirror` 分支文件已更新（`git ls-remote origin mirror`） |
| 应用内检查更新失败但浏览器能打开 GitHub | 大陆网络优先走 jsDelivr；确认 `update.json` 里 `mirrors` 非空且安装器已推送到 `mirror` 分支 |
| 下载完成但校验失败 | 确认 `package_release.ps1` 重新生成的 `update.json` 与 `mirror\` 是同一次打包产物；重新推送 `mirror` 分支 |
| Release 工作流提示缺少 SignPath 凭据 | 按 [SIGNPATH.md](SIGNPATH.md) 配置 `SIGNPATH_API_TOKEN` secret 与 `SIGNPATH_ORGANIZATION_ID` variable，并确认 SignPath 项目/策略/artifact configuration slug 与工作流一致 |
| 签名校验失败（签名者/时间戳/内嵌载荷） | 确认 SignPath artifact configuration 分别对应 `CursorMotion.exe` 与 `CursorMotionSetup.exe`；确认安装器由 `-SkipMain` 在签名主程序之后重建；不要手工替换 `dist` 文件后再打包 |
