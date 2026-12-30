# Privacy Policy / 隐私政策

CursorMotion is an open-source, local Windows desktop utility. This policy explains what data the application processes.

## English

CursorMotion does not collect, store, transmit, sell, or share personal information. It has no telemetry, analytics, advertising, user accounts, or crash reporting, and it does not upload data in the background.

Local settings are stored only on the user's computer (`%APPDATA%\CursorMotion\config.ini`; downloaded updates and temporary status files stay under `%APPDATA%\CursorMotion\`). They are never sent to the developer.

Network access happens only when the user explicitly requests an update check (the tray menu "检查更新…", the update window, `--check-update`, or `--update-selftest`). The app downloads an update manifest from GitHub Releases or the jsDelivr mirror, and downloads the installer only after the user chooses to update. These requests contain only standard HTTP request data (such as IP address, request time, and `User-Agent: CursorMotion/<version>`); the developer does not receive or collect this data. GitHub and jsDelivr process requests under their own privacy policies:

- GitHub Privacy Statement: <https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement>
- jsDelivr Privacy Policy: <https://www.jsdelivr.com/privacy-policy>

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

Contact: open an issue at <https://github.com/YanceyW/CursorMotion/issues>.

## 中文

CursorMotion 是本地运行的开源 Windows 桌面工具，不收集、不存储、不上传、不出售也不共享任何个人信息；没有遥测、统计、广告、账号或崩溃上报，也不会在后台联网上传数据。

设置仅保存在本机 `%APPDATA%\CursorMotion\config.ini`，下载的更新与临时状态文件仅保存在 `%APPDATA%\CursorMotion\` 下，不会发送给开发者。

只有在用户主动请求更新检查（托盘菜单「检查更新…」、更新窗口、`--check-update` 或 `--update-selftest`）时才会联网：从 GitHub Releases 或 jsDelivr 镜像获取更新清单，并在用户确认更新后才下载安装包。请求只包含标准 HTTP 信息（如 IP 地址、请求时间与 `User-Agent: CursorMotion/<version>`），开发者不会接收或收集这些信息；GitHub 与 jsDelivr 按其各自隐私政策处理请求。

除非用户或安装/运行者明确请求，本程序不会向其他网络系统传输任何信息。
