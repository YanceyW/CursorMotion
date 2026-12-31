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
| `mirror\` | **镜像分支载荷**：`update.json` + 安装器，推到孤儿分支 `mirror` 后由 jsDelivr 各边缘域名提供清单加速；安装包镜像由 gh-proxy.com / ghproxy.net 提供（jsDelivr 会拒绝分发 `.exe`） |
| `README.md` / `INSTALL.txt` / `SHA256SUMS.txt` / `RELEASE_NOTES.md` | 文档、校验与发行说明 |

同时（除非 `-NoBackupCopy`）会把安装包、备份 zip、`INSTALL.txt` 复制到 `文档\CursorMotion-Backup\` 作为本机永久备份。

`update.json` 的 `mirrors` 会自动包含（Repo 不是占位符时）：

- `https://gh-proxy.com/https://github.com/<Repo>/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe`
- `https://ghproxy.net/https://github.com/<Repo>/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe`
- 你额外通过 `-Mirrors @('https://...')` 传入的地址（Gitee / GitCode / 自建 OSS 等）

> jsDelivr 对 `.exe` 文件返回 HTTP 403，不能作为安装包下载源；它只负责分发很小的 `update.json`。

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

## 3. 发布新版本（推荐流程：CI 自动构建发布，未签名）

当前暂不接入 SignPath，沿用此前发布方式：GitHub Release 中的主程序与安装器不做 Authenticode 签名（安装时按需生成的 UIAccess「增强显示」副本仍使用仅本机信任的自签证书签名）。`.github/workflows/release.yml` 会在 GitHub-hosted Windows runner 上构建主程序与安装器、校验 PE 元数据与内嵌载荷哈希、运行自测、打包并更新 GitHub Release 与 `mirror` 分支。

仓库已配置 `.github/workflows/release.yml`，发版只需要「改版本号 → 本地验证 → 提交并推 tag」，其余由 CI 完成：

```powershell
# 1. 同步提升版本号（必须完全一致，CI 与打包脚本都会校验）
#    src\common.h             kAppVersion[]  = L"X.Y.Z"
#    setup\setup_main.cpp     kSetupVersion[] = L"X.Y.Z"

# 2. 本地完整验证（建议每次发版都执行）
.\build.ps1 -Repo YanceyW/CursorMotion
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
.\dist\CursorMotion.exe --update-selftest https://gh-proxy.com/https://github.com/你的用户名/CursorMotion/releases/latest/download/update.json
```

CI 执行内容（见第 5 节）会自动内嵌当前仓库更新源、检查 tag 与版本一致、构建并校验 PE 元数据与内嵌载荷、运行自测/设置快照/更新源断言、打包并创建（或按需替换）GitHub Release 与 `mirror` 分支。完成后，已安装官方版本的用户只需打开设置「系统」页（或托盘右键）点击「检查更新」，在弹窗确认后即可下载、校验并自动覆盖更新（保留原设置与安装目录）。

> **替换已存在版本的 Release**：将标签移动到新提交后推送 tag，或在 Actions 页面运行 `Release` 工作流并填写 `tag=vX.Y.Z`、`replace_existing=true`。工作流会以新资产覆盖同名资产、删除过期旧资产（如旧的日期备份包）、更新发布说明并刷新 `mirror` 分支。替换同一版本不会通知已经安装该版本的用户；需要覆盖他们请发布新版本号。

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

`tools\publish_github.ps1` 是一键本地打包 + 提交 + 推送 + 创建 Release 的辅助脚本（依赖已安装并登录的 `gh`）；本地未安装 `gh` 时可按本节手动上传资产并推送 `mirror` 分支。

## 5. GitHub Actions 自动发布

- 推送形如 `v*` 的 tag（例如 `git push origin vX.Y.Z`）会触发 `.github/workflows/release.yml`：
  1. 校验 tag 与 `src\common.h` 的 `kAppVersion` 一致、导出 `VERSION`；
  2. MSYS2 UCRT64 MinGW 构建主程序与安装器（`build.ps1 -Repo ${{ github.repository }}`），写入当前仓库为内嵌更新源并按版本号生成 PE `VERSIONINFO`；
  3. `tools\verify_release.ps1` 校验两份 PE 版本元数据与安装器内嵌载荷哈希；
  4. `Start-Process` 运行 `--selftest`、`--render-preview`、`--render-settings`、`--update-info`，断言退出码、更新源仓库与 `has_source=1`；
  5. `package_release.ps1` 计算 `update.json` / `SHA256SUMS.txt` 并打包 `release\`（`mirrors` 自动写入 gh-proxy.com / ghproxy.net 安装包地址与 gh-proxy 加速清单）；`verify_release.ps1 -IncludeRelease` 校验发布目录、mirror 与哈希；
  6. `gh release create`（或替换已有 Release：上传覆盖同名资产并删除过期旧资产）上传全部资产（含 `update.json`）；
  7. 强制推送 `release\mirror\*`（`update.json` + 安装器）到孤儿 `mirror` 分支供 jsDelivr 清单加速；
  8. 将 `release\update.json` 同步提交到 `main` 根目录（`[skip ci]`），补齐旧客户端检查的 `@main` / raw 线路；
  9. 调用 jsDelivr purge 刷新 `@mirror/update.json` 缓存，并校验 Release latest 与 `main` 根 `update.json` 版本；fastly / gcore 等边缘缓存刷新结果以警告记录（不阻塞发布）。
- 也可在 Actions 页面手动 `workflow_dispatch`，填写 tag（留空则用 `src\common.h` 的 `kAppVersion`；填写的 tag 必须与版本号一致）；替换已有同名 Release 时勾选 `replace_existing`。
- CI 构建自动写入当前仓库为更新源，生成的 `update.json` 的 `mirrors` 自动带 gh-proxy.com / ghproxy.net 安装包地址。

## 6. 国内镜像方案

### 6.1 更新清单与安装包镜像（默认，零运维）

`mirror` 分支存放 `update.json` 与安装器；jsDelivr 只用于分发 `update.json`（实测 `cdn.jsdelivr.net` 在部分大陆网络会被重置，`fastly.jsdelivr.net` / `gcore.jsdelivr.net` 通常可用；jsDelivr 对 `.exe` 文件返回 403，不能分发安装包）。

主程序启动「检查更新」时的清单尝试顺序（读取全部可用线路并选用版本号最高者，避免旧 CDN 缓存掩盖新版本）：

1. `config.ini [Update] Url=`（自定义优先，可填 Gitee/GitCode/自建地址）
2. 构建时 `-Mirror` 写入的 `CM_UPDATE_MIRROR`
3. `https://gh-proxy.com/https://github.com/<repo>/releases/latest/download/update.json`
4. `https://ghproxy.net/https://github.com/<repo>/releases/latest/download/update.json`
5. `https://fastly.jsdelivr.net/gh/<repo>@mirror/update.json`
6. `https://gcore.jsdelivr.net/gh/<repo>@mirror/update.json`
7. `https://github.com/<repo>/releases/latest/download/update.json`
8. `https://cdn.jsdelivr.net/gh/<repo>@mirror/update.json`
9. `https://raw.githubusercontent.com/<repo>/main/update.json`
10. `https://fastly.jsdelivr.net/gh/<repo>@main/update.json`
11. `https://gcore.jsdelivr.net/gh/<repo>@main/update.json`
12. `https://cdn.jsdelivr.net/gh/<repo>@main/update.json`

拿到清单后，更新窗口展示版本号、安装包大小与 `notes`（支持换行/条目，显示在可滚动区域）；点击「立即更新」后优先按 `mirrors`（gh-proxy.com / ghproxy.net 安装包镜像及 `-Mirrors` 追加地址）下载，再回退官方 `url`，逐个校验 `size` 与 `sha256`。窗口会显示四步状态、进度条、已下载/总量、实时网速与预计剩余时间，并支持取消下载与失败重试。校验通过后点击「开始安装」，以 `--update` 启动安装器；安装器显示安装进度、安装完成与正在重启软件，保留原安装目录、开机自启与增强显示状态，原子替换主程序并自动重启；随后新启动的主程序读取 `%APPDATA%\CursorMotion\update_complete.txt` 显示「更新完成」托盘气泡。旧版安装器的更新器只传 `--update` 时，安装器同样会根据自身所在 `%APPDATA%\CursorMotion\Update` 目录自动识别为更新并显示安装进度窗口。

**缓存刷新**：jsDelivr 对分支文件有 CDN 缓存。刚推送 mirror 分支后如果读取到旧版，可访问以下地址强制刷新（返回 JSON 结果），或等待实时线路（gh-proxy.com / ghproxy.net）优先返回最新 Release：

```
https://purge.jsdelivr.net/gh/<user>/CursorMotion@mirror/update.json
```

### 6.1.1 自动检查更新与兼容性约定

- **自动更新（默认开启，仅检查与通知）**：由 `[Update] AutoUpdate=1` 控制（旧配置缺省开启），可在设置「系统」页关闭；每次启动约 8 秒后检查一次，运行期间每 7 天检查一次，失败按 5 分钟→30 分钟→2 小时→6 小时退避重试。发现新版本用托盘气泡通知，点击气泡直接用缓存清单打开更新窗口；不会自动下载或安装。同一版本只提醒一次，记录在 `%APPDATA%\CursorMotion\update_state.ini` 的 `NotifiedVersion`；当前版本追上或用户手动检查后清除/更新该记录。手动「检查更新」始终可用。
- **协议只增不减**：`src/update.cpp` 的 `BuildManifestUrlsFor()` 是唯一候选线路来源；v1.0.3 起的所有清单 URL、`schema=2` 字段（version / notes / setup / sha256 / size / url / mirrors / page）、资产命名（`CursorMotionSetup-vX.Y.Z.exe` / `update.json`）与孤儿 `mirror` 分支契约为兼容基线，后续只允许在末尾追加候选，不得删除、改名或修改字段含义。
- **旧版 v1.0.0–v1.0.2 认识的四条线路全部保留并补齐**：`cdn.jsdelivr.net/...@mirror/update.json`（维护 mirror 分支 + purge）、`github.com/.../releases/latest/download/update.json`（每次上传 + 保留旧 Release 资产）、`cdn.jsdelivr.net/...@main/update.json` 与 `raw.githubusercontent.com/.../main/update.json`（由 `main` 根目录 `update.json` 提供）。只要网络能访问其中任一旧线路，旧版即可通过自带检查更新升级到新版；若网络层面同时封锁 `github.com`、`raw.githubusercontent.com`、`cdn.jsdelivr.net`，旧二进制无法联网获取清单，需要一次性手动安装新版（或给旧版 `[Update] Url=` 配置可达的 HTTPS 清单地址）。

### 6.2 Gitee / GitCode / 自建 OSS（可选补充）

1. 在 Gitee 或 GitCode 建同名仓库（GitCode 支持从 GitHub 一键导入），把 `update.json` 与安装器上传到该仓库的 Release 或 `mirror` 分支（保持文件名一致）。
2. 打包时把这些直链写入清单，例如：
   ```powershell
   .\tools\package_release.ps1 -Repo 你的用户名/CursorMotion `
       -Mirrors @('https://gitee.com/你的用户名/CursorMotion/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe',
                 'https://gitcode.com/你的用户名/CursorMotion/releases/download/vX.Y.Z/CursorMotionSetup-vX.Y.Z.exe')
   ```
   重新打包后，`update.json` 会合并 gh-proxy.com / ghproxy.net 与这些镜像地址；同时把新 `update.json` 同步到对应仓库。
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
# 2. 完整构建并跑自测 / 预览 / 设置快照 / 更新源检查
.\build.ps1 -Repo YanceyW/CursorMotion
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
.\dist\CursorMotion.exe --update-selftest https://gh-proxy.com/https://github.com/你的用户名/CursorMotion/releases/latest/download/update.json
```

- 源码包完整性：解压 `release\CursorMotion-vX.Y.Z-source.zip` 后单独运行 `.\build.ps1 -SkipSetup` 应能编过（证明 `assets/cursors/*.svg`、`tools/` 都在包内）。
- 发布后核验：GitHub Release 资产齐全（setup / portable / source / backup / update.json / SHA256SUMS.txt / INSTALL.txt）；主程序与安装器当前未做 Authenticode 签名（UIAccess 副本由安装器按需本机自签）；PE 版本信息 ProductName/ProductVersion/FileVersion/OriginalFilename 正确；`update.json` 的 `version`、`size`、`sha256` 与实际安装包一致，`mirrors` 含 gh-proxy.com / ghproxy.net 地址，`mirror` 分支包含相同 `update.json`；建议在打包工作区用 `tools\verify_release.ps1 -IncludeRelease` 复核，并对可访问的清单执行一次 `--update-selftest`。
- 用户升级路径：已安装官方构建（内嵌真实更新源）的旧版本，点击「检查更新」→ 确认 → 下载校验 → 自动启动安装器并重启，无需手动改配置或重新下载；更早的占位源版本需手动安装一次官方安装包，之后即可一键更新。

## 8. 常见问题

| 现象 | 处理 |
|---|---|
| `gh` 未安装 / 未登录 | `winget install GitHub.cli` 后 `gh auth login`；或按第 4 节手动发布 |
| `git push` 失败 | 检查网络/代理与 GitHub 凭据；`git remote -v` 确认 `origin` |
| jsDelivr 读到旧 update.json | 调 purge 地址刷新缓存；更新器会优先尝试 gh-proxy.com / ghproxy.net 实时清单并选最高版本，也可确认 `mirror` 分支文件已更新（`git ls-remote origin mirror`） |
| 应用内检查更新失败但浏览器能打开 GitHub | 大陆网络优先走 gh-proxy.com / ghproxy.net / fastly.jsdelivr.net；确认 `update.json` 里 `mirrors` 非空且包含可访问的镜像地址 |
| 下载完成但校验失败 | 确认 `package_release.ps1` 重新生成的 `update.json` 与 `mirror\` 是同一次打包产物；重新推送 `mirror` 分支 |
| 下载地址返回 403 | jsDelivr 会拒绝 `.exe`（HTTP 403）；确认安装包 `mirrors` 使用 gh-proxy.com / ghproxy.net 或自定义 `-Mirrors` 地址 |
