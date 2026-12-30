# SignPath Foundation 开源代码签名接入指南

CursorMotion 是公开的 MIT 开源项目。正式发布包计划通过 [SignPath Foundation](https://signpath.org/) 的免费开源代码签名服务签名；签名在 GitHub Actions 的 Windows runner 上由 SignPath.io 的 HSM 完成，可解决 Windows SmartScreen 的“未知发布者 / 无法识别的应用”问题（Edge 的“很少有人下载”下载信誉提示可能仍会短暂存在）。

> 当前状态：正式版本号已重置为从 **v1.0.0** 开始，旧版本 Releases/Tags 已清理；仓库内两阶段签名流水线、PE 版本元数据和校验脚本已准备好，但尚未向 SignPath 提交申请、也未配置 SignPath 凭据。当前 v1.0.1 仍为先行发布的未签名构建（便于申请审核与测试更新），SignPath 获批并配置好凭据后将改用签名包发布后续版本。签名工作流仍是发布流水线的强制步骤：没有配置 SignPath 凭据时，GitHub Actions 的 Release 工作流会直接失败，不会误发未签名安装包。日常本地构建仍可使用 `build.ps1` 生成未签名测试产物。

## 1. 两阶段签名流程

安装器 `CursorMotionSetup.exe` 以 RCDATA 资源（ID 301）内嵌主程序，因此必须按以下顺序构建：

1. `build.ps1 -Repo YanceyW/CursorMotion -SkipSetup` 只构建主程序 `dist\CursorMotion.exe`。
2. GitHub Actions 上传未签名主程序 artifact，由 SignPath 签名并下载签名后的 `CursorMotion.exe`。
3. `build.ps1 -Repo YanceyW/CursorMotion -SkipMain` 只重建安装器：windres 将已签名主程序嵌入安装器。
4. GitHub Actions 上传未签名安装器，由 SignPath 签名并下载签名后的 `CursorMotionSetup.exe`。
5. `tools/verify_release.ps1 -RequireSigned` 检查：
   - 两份 exe 的 PE 版本元数据（ProductName=`CursorMotion`、ProductVersion/FileVersion=当前版本、OriginalFilename）；
   - 两份 exe 的 Authenticode 状态为 `Valid`、签名者包含 `SignPath Foundation`（可通过 `SIGNPATH_EXPECTED_SIGNER` 覆盖）、存在时间戳证书；
   - 安装器 RCDATA 301 内嵌载荷的 SHA-256 等于已签名主程序。
6. `package_release.ps1 -SkipBuild` 重新计算 `update.json`、`SHA256SUMS.txt` 并生成 `release\mirror\`，随后再次运行 `verify_release.ps1 -RequireSigned -IncludeRelease` 校验发布目录、镜像和哈希一致。

UIAccess 增强显示的 Program Files 副本仍由用户本机自签证书在安装时重新签名（因为需要动态写入 `uiAccess="true"` 清单），与公开发布包签名互不影响。

## 2. 申请 SignPath Foundation（需项目维护者本人完成）

### 2.1 申请页面实际是什么

<https://signpath.org/apply> **不是 GitHub 登录页**，而是一个嵌入式 HubSpot 单步申请表（页面标题 *Apply for a free SignPath.io subscription*，底部有 reCAPTCHA 和隐私声明复选框）。当前表单没有要求上传文件，也没有单独的 License / Build System 说明文本框；申请提交后再由 SignPath 人工审核，账户名/通知邮箱取自表单里的 First Name、Last Name 和 Email。个人姓名、邮箱、验证码必须由维护者本人填写，不要代填或编造。

### 2.2 表单字段与可复制内容

下表按当前实际表单字段整理；项目类字段可直接复制，个人字段必须如实填写：

| 字段（页面原文） | 必填 | 建议填写 / 说明 |
|---|---|---|
| Project Name | 是 | `CursorMotion`（说明：Google 搜索该名称应能明确识别项目） |
| Repository URL | 是 | `https://github.com/YanceyW/CursorMotion` |
| Homepage URL | 是 | `https://github.com/YanceyW/CursorMotion` |
| Download URL | 否 | `https://github.com/YanceyW/CursorMotion/releases/latest`（说明：该页面必须提到项目使用 SignPath Foundation 进行代码签名；v1.0.0 Release 说明已包含该章节，见下方“申请前必须补齐”） |
| Privacy Policy URL | 否 | `https://github.com/YanceyW/CursorMotion/blob/main/docs/PRIVACY.md`（软件有网络更新检查，建议提供；仓库已添加该文档） |
| Wikipedia URL (optional) | 否 | 留空（无英文维基条目） |
| Tagline | 是 | `A lightweight Windows cursor utility that replaces system cursors and adds customizable trail, click, focus, drag, and scroll effects.` |
| Category | 是 | 下拉选择 `Graphics`（若更强调桌面效率类工具，也可选 `Productivity`；只能选一个） |
| Description | 是 | `CursorMotion is an open-source Windows desktop tray application written in C++20 with Direct2D and DirectComposition. It replaces the standard system cursors with a consistent vector-drawn cursor set and adds optional cursor trail, glow, click, focus, drag, and scroll effects. It runs locally, stores settings on the user's computer, includes a built-in verified updater, and optionally provides an enhanced-display mode for system surfaces. CursorMotion is distributed under the MIT license.` |
| Reputation | 是 | 如实填写。当前仓库很新，**没有第三方媒体报道/社区讨论时不要编造**；可用下面的诚实草稿并补充真实链接（见 2.3） |
| Maintainer Type | 否 | 下拉选择 `Individual maintainer(s)` |
| Build System | 是 | 下拉选择 `GitHub Actions`（对应 value `GitHub`） |
| First Name | 是 | 维护者本人名字（将用于创建 SignPath 用户账号） |
| Last Name | 是 | 维护者本人姓氏（将用于创建 SignPath 用户账号） |
| Email | 是 | 维护者本人邮箱（SignPath 账号与申请通知；若由公司赞助则需公司邮箱） |
| Company Name | 否 | 个人维护可留空 |
| Primary Discovery Channel | 是 | 按实际来源选择：`Organic search` / `AI / LLM tools` / `Developer platforms (e.g. GitHub)` / `Community platforms` / `Social media` / `Events` / `Referral` / `Direct contact` / `Other`（若通过 AI 助手检索发现，就选 `AI / LLM tools`） |
| Please specify the exact source (optional) | 否 | 可选，例如 `AI assistant web research`（按实际填写） |
| reCAPTCHA / dataPrivacy | 是 | 维护者本人勾选并提交 |

**Reputation 诚实草稿（请按实际增删，只保留真实信息）：**

```text
CursorMotion is a newly published open-source project (first public release in December 2026).
Public download counts, release history, and repository insights are available at:
- https://github.com/YanceyW/CursorMotion
- https://github.com/YanceyW/CursorMotion/releases
- https://github.com/YanceyW/CursorMotion/pulse
It has not yet received third-party media coverage or community discussion.
We are applying for SignPath Foundation code signing so users can verify that official
Windows binaries are built by the public GitHub Actions workflow from the MIT-licensed source.
[If you have real blog posts, videos, community posts, or media coverage, add links here.]
```

### 2.3 申请前必须补齐的条件与风险（依据 SignPath Foundation Terms）

SignPath 官方 [Terms](https://signpath.org/terms) 对免费 OSS 订阅和 SignPath Foundation 证书有明确要求，本项目需逐项满足：

- **许可证与项目性质**：OSI 认可的开源许可证（MIT）、无商业双许可、无专有组件；项目公开、活跃维护、已以要签名的形式发布、有功能说明和卸载方式；不含恶意/潜在不受欢迎程序（PUA）或 hacking 工具；如修改用户系统需事先告知（安装器会说明自启/增强显示等选项）。
- **代码签名政策（强制）**：项目主页和下载/发布页必须出现 “**Code signing policy**” 标题或链接，并包含：
  - 原句 `Free code signing provided by SignPath.io, certificate by SignPath Foundation`；
  - 团队角色和成员（本项目为单一维护者：Committers and reviewers / Approvers 均为 [YanceyW](https://github.com/YanceyW)）；
  - 隐私政策链接或指定原句（见 [docs/PRIVACY.md](PRIVACY.md)）。
  仓库的 [README](../README.md) 已加入该章节，`package_release.ps1` 生成的发布说明也包含该章节；`Download URL` 指向的 v1.0.0 Release 页面也已包含该章节，后续修改发布说明时请保留。
- **PE 版本元数据（强制）**：所有签名二进制必须通过 Artifact Configuration 的 metadata restrictions 强制校验 `product-name` 与 `product-version`，且同一构建内产品版本一致。仓库已：
  - 在 `build.ps1` 中从 `kAppVersion` / `kSetupVersion` 自动生成两个 exe 的 `VERSIONINFO`（ProductName=`CursorMotion`、ProductVersion/FileVersion=版本号、OriginalFilename 分别为两个 exe 名）；
  - 在 `signing/*-artifact-config.xml` 中加入 `<parameter name="version" required="true"/>` 及 `pe-file` 的 `product-name/product-version/file-version/original-filename` 限制；
  - `release.yml` 在 SignPath 请求中传入 `parameters: version: "<版本>"`，`tools/verify_release.ps1` 也会在本地/CI 校验这些版本字段。
- **团队与构建**：所有团队成员必须对 SignPath 和源码仓库启用 MFA；角色分为 Authors/Committers、Reviewers、Approvers（本项目均为仓库所有者 YanceyW）；每次发布都需要维护者在 SignPath 手动批准签名请求；OSS 构建的所有前置 job 必须运行在 GitHub-hosted runner 上；安装 SignPath GitHub App；使用 SignPath 的 GitHub.com trusted build system。
- **可验证信誉（本申请最大不确定性）**：Terms 明确说明对可下载执行的程序要求 “a certain verifiable reputation”，申请表的 `Reputation` 也是必填。截至本文件更新时，仓库创建时间很短（2026-12-30），公开数据有限（1 star、0 fork，正式发布从 v1.0.0 重新起算、下载量尚少），尚无第三方报道。请只补充真实的媒体报道、博客、视频、论坛/V2EX/Reddit 讨论、其他平台下载量或 GitHub insights 链接；**如果拿不出足够信誉证据，申请可能被拒**。若希望更快获得公开可信签名，可准备备选方案 Certum Open Source Code Signing（约 €25/年、1 年期，非买断），不要使用自签名冒充可信证书。

提交后等待 SignPath 人工审核和邮件通知；审核通过后会开通 Open Source Code Signing 订阅并创建账号。

## 3. 配置 SignPath 控制台

审核通过后，在 SignPath 控制台完成：

1. **安装 SignPath GitHub App** 到 `YanceyW/CursorMotion`，确保 GitHub.com trusted build system 可用。
2. 创建项目：
   - Project slug：`cursormotion`
   - Repository URL：`https://github.com/YanceyW/CursorMotion`
   - 关联 GitHub.com trusted build system。
3. 创建签名策略（Signing Policy）：
   - slug：`release-signing`
   - 使用 SignPath Foundation 提供的证书；启用 origin verification；采用每次发布需要维护者手动批准（approval）的策略。
4. 创建两个 Artifact Configuration（slug 必须与 `.github/workflows/release.yml` 一致）：
   - `cursormotion-main`：粘贴 `signing/main-artifact-config.xml`
   - `cursormotion-setup`：粘贴 `signing/setup-artifact-config.xml`

   两个配置都声明必填参数 `version`，从 ZIP artifact 根目录读取 `CursorMotion.exe` / `CursorMotionSetup.exe`，强制校验 `product-name="CursorMotion"`、`product-version`/`file-version` 等于传入的 `version`、`original-filename` 匹配，然后执行 `authenticode-sign`。GitHub Actions 使用 `actions/upload-artifact` 默认 ZIP 上传（与 XML 的 `<zip-file>` 匹配），并在签名请求中传入 `parameters: version: "<kAppVersion>"`。如果只把旧版 XML 粘进控制台，SignPath 会因为缺少 metadata restrictions 不符合 OSS 条件或签名失败。
5. 在 SignPath 用户设置中生成 API Token（具有 `release-signing` 策略的 submitter 权限）。
6. 每次发布工作流会在两个签名请求处等待人工批准，等待上限已设为 3600 秒；收到审批通知后需及时在 SignPath 控制台批准，否则 CI 会超时失败。

## 4. 配置 GitHub 仓库 Secret / Variable

在 `YanceyW/CursorMotion` 仓库的 **Settings → Secrets and variables → Actions** 中设置：

| 类型 | 名称 | 值 |
|---|---|---|
| Secret | `SIGNPATH_API_TOKEN` | 上一步生成的 SignPath API Token |
| Variable | `SIGNPATH_ORGANIZATION_ID` | SignPath Organization ID（控制台 URL/设置中查看） |
| Variable（可选） | `SIGNPATH_EXPECTED_SIGNER` | 期望的签名者主体子串；默认 `SignPath Foundation`，仅在证书主体不同时覆盖 |

## 5. 发布与替换已有版本

- **新版本发布**：正常推送版本 tag（如 `v1.0.1`，且 `src/common.h` 的 `kAppVersion` 与 `setup/setup_main.cpp` 的 `kSetupVersion` 必须一致）。`build.ps1` 会把同一版本写入两个 exe 的 PE `VERSIONINFO`，`release.yml` 将 `VERSION` 作为 SignPath `parameters.version` 传入，Release 工作流自动完成两阶段签名、签名校验、PE 元数据校验、自测、打包、创建 GitHub Release 并更新 `mirror` 分支。不要在没有配置好 SignPath 凭据/项目前推送发布 tag，否则工作流会在“Require SignPath credentials”步骤直接失败。
- **把 v1.0.0 未签名先行版替换为签名版**：
  1. 等 SignPath 审核通过并完成第 3、4 节配置（确保 `main` 是干净的单提交历史且已包含签名流水线）。
  2. 在 GitHub Actions 页面手动运行 `Release` 工作流：`tag=v1.0.0`、`replace_existing=true`（不要依赖重新推送已存在的 tag；tag push 在 tag 已存在时不会自动触发）。
  3. 分别在主程序与安装器的签名请求处到 SignPath 控制台手动批准（每步最长等待 3600 秒）。
  4. 工作流会以 `--clobber` 上传新的签名资产，删除同名 Release 中已过期的旧资产，重新生成包含 `Code signing policy` 的发布说明，并强制更新 `mirror` 分支（保留镜像分支，供 jsDelivr 更新使用）。
- 替换同一版本（1.0.0）后，已安装 v1.0.0 的用户不会收到同版本更新提示；如需让已安装用户升级，后续应发布新版本号（如 `v1.0.1`）。

## 6. 发布后本地验证

下载 GitHub Release 资产后可先检查签名与哈希：

```powershell
# 查看签名状态、签名者与时间戳
Get-AuthenticodeSignature .\CursorMotionSetup-v1.0.0.exe | Format-List Status, StatusMessage, SignerCertificate, TimeStamperCertificate
Get-AuthenticodeSignature .\CursorMotion-portable-v1.0.0.exe | Format-List Status, SignerCertificate, TimeStamperCertificate
# 查看 PE 版本元数据（应为 ProductName=CursorMotion、ProductVersion/FileVersion=当前版本）
(Get-Item .\CursorMotionSetup-v1.0.0.exe).VersionInfo | Format-List ProductName, ProductVersion, FileVersion, OriginalFilename
(Get-Item .\CursorMotion-portable-v1.0.0.exe).VersionInfo | Format-List ProductName, ProductVersion, FileVersion, OriginalFilename
Get-FileHash .\CursorMotionSetup-v1.0.0.exe -Algorithm SHA256
```

在维护者打包工作区（`dist\` 与 `release\` 已生成）中可执行完整一致性校验：

```powershell
# 校验 PE 版本元数据、签名、安装器内嵌主程序哈希，以及 release/mirror 清单一致性
.\tools\verify_release.ps1 -Root . -RequireSigned -IncludeRelease
```

`Status` 应为 `Valid`，签名者证书主体应包含 `SignPath Foundation` 且带时间戳。实际 SignPath Foundation 签名证书由公开受信任的 GlobalSign 代码签名 CA 签发（已在真实 SignPath 签名样本上验证 `Get-AuthenticodeSignature` 为 `Valid`），但 SmartScreen 的下载信誉仍由 Microsoft 独立评估。`update.json` 的 `sha256`/`size` 应与实际下载的安装器一致；`mirror` 分支安装器与 Release 安装器哈希应一致。

## 7. 已知限制与备选

- **Edge “很少有人下载”**：属于 Microsoft Defender 下载信誉提示，即使签名有效也可能在文件刚发布、下载量少时短暂出现，随信誉/下载量积累后消失；SmartScreen 的“未知发布者”会因受信任 Authenticode 签名解决，但不能保证下载时完全不出现任何信誉提示。不要通过自签名证书冒充可信签名。
- **发布者名称**：OSS 免费签名使用 SignPath Foundation 的证书，文件属性中发布者会显示 `SignPath Foundation`，而非个人名称。
- **申请可能被拒**：SignPath Terms 要求可下载执行的程序具有可验证信誉，当前项目非常新、公开使用证据有限；如无真实报道/社区讨论/下载量证据，审核可能不通过。备选方案：Certum Open Source Code Signing（约 €25/年，1 年期，非买断）或其他公开可信证书；Azure Artifact Signing 的 Public Trust 当前不覆盖中国大陆个人开发者；Microsoft Store 免费账户需要 MSIX/Store 分发，不能直接给 GitHub 下载的 exe 签名。
- **不要提交私钥/Token**：`SIGNPATH_API_TOKEN` 只存放在 GitHub Secrets；不要把证书私钥、API Token 或临时测试证书提交到仓库。
