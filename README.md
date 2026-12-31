# CursorMotion 灵动鼠标

Windows 系统级「灵动鼠标指针」托盘应用：全套 **16 种纯平 2D 圆润光标**（SVG 单一矢量源，白轮廓 + 主题色内芯），叠加零延迟指针、指针摆头、微弧拖尾、45 款可选特效（移动拖尾 / 光晕呼吸 / 点击 / 晃动聚光 / 拖拽 / 滚轮提示）；全新四页自绘设置界面与实时预览。C++20 原生实现（Direct2D + DirectWrite + DirectComposition），单文件零运行时依赖，安装即开机自启；可选 **UIAccess 增强显示**将覆盖层提升到 band 2；无法覆盖的更高 band 界面（如开始菜单、Windows 搜索、任务栏应用缩略图）自动切换运行时生成的主题系统箭头兜底；内置**检查更新**（GitHub Releases + jsDelivr 国内镜像 + SHA-256 校验）。

![主题预览](docs/images/preview.png)

## 亮点

- **全套 16 种 E 风格纯平 2D 圆润光标**：默认箭头保留经典造型并全部圆角平滑；其余 15 种由圆角多边形、圆头胶囊与连续贝塞尔构成，统一「白色外轮廓（可见约 1.9 DIP）+ 主题色内芯」，**无阴影、无渐变、无高光、无细描边**。尺寸对齐系统默认，双向/调整系列（SizeNS/WE/NWSE/NESW）更瘦，四向移动 `SizeAll` 改为四向移动箭头；程序图标与默认指针同源。
- **SVG 是唯一矢量源**：16 个光标定义在 `assets/cursors/*.svg`，构建时自动嵌入，运行时用 Direct2D 直接解析路径绘制（无位图、无第三方 SVG 库）。风格规范见 [docs/CURSOR_STYLE_GUIDE.md](docs/CURSOR_STYLE_GUIDE.md)。
- **指针尖端零延迟**：指针尖端严格绘制在真实光标位置（`GetCursorPos`）；位置弹簧只作用于延迟拖尾、弹性残影与拖拽残影，指针摆头也只绕固定尖端旋转、不改变热点位置。默认帧率**跟随显示器刷新率**（可手动固定 60/120/144/240 fps）。
- **指针摆头（默认开启）**：仅默认箭头；尖端随指针移动，箭尾因惯性滞后并向顶点后方（运动反方向）甩动，累计绕尖端的角速度，再由角弹簧 + 阻尼自然回正。水平右移时箭头向右偏、左移时向左偏，停止后轻微回弹；按 DIP 位移施加冲量，手感不受刷新率与 DPI 影响，不设角度上限；幅度跟随全局特效强度（轻/标准/强）。
- **滚轮提示（5 款样式）**：圆环（默认）/胶囊/纯箭头/迷你滚轮/分段条，固定在指针右上方；多数样式显示方向与 1~3 档数量，圆环只显示圆环与方向箭头；下滚 3 下再上滚 1 下显示 **1 个向上提示**；支持横向滚轮，0.75 秒后淡出。
- **晃动聚光（防误触 + 线性动画）**：按显示器对角线归一化，要求有界轨迹、最小折返幅度和足够有效反转（或同向绕圈），默认「低」灵敏度；按住鼠标/拖拽/滚轮期间不统计。触发后从指针中心线性展开，退出时原地线性淡出、半径不回跳；提供双环/星环（默认）/准星/雷达/星芒/涟漪 6 款样式。
- **45 款可选特效**：移动拖尾 11 款、光晕呼吸 8 款、点击特效 9 款、晃动聚光 6 款、拖拽特效 6 款、滚轮提示 5 款；点击星光、拖尾星屑、光晕星环/星轨、聚光星环等均使用真正的星形。默认：移动拖尾=流光，光晕呼吸=星轨，点击=烟花，晃动聚光=星环，拖拽=牵引线，滚轮=圆环；微弧拖尾关闭，特效强度为「强」。效果色默认跟随主题，也可自定义 `#RRGGBB` 与全局强度；粒子池有固定上限，按距离发射，不随帧率膨胀。
- **指针避让（默认开启）**：鼠标变为 I 形文本指针时，自动在 0.10 秒内线性淡化光晕、拖尾、粒子等附加特效，方便选择文本；变为手形可交互指针（悬停按钮/链接等）时同样淡化其它特效，避免遮挡点击位置。指针本体始终保持清晰，两个开关可在设置「外观 → 指针避让」中独立关闭。
- **自绘四页设置 + 实时预览**：特效/配色/外观/系统四页，6 类样式卡片、指针摆头与微弧拖尾开关、取色器与 `#RRGGBB` 输入；右侧实时预览支持「全部」与 6 类单独循环演示，左浅右深背景同时检查可读性，效果关闭时也能单独预览（「全部」包含指针摆头，单类预览保持隔离）。设置窗口全局唯一，重复打开只会激活已有面板；「保存」仅保存并保持面板打开，由右上角关闭按钮关闭。
- **发布与签名**：暂不接入 SignPath，继续沿用此前的发布方式——GitHub Release 主程序与安装器不做 Authenticode 签名；安装时按需生成的 UIAccess「增强显示」副本仍使用仅本机信任的自签证书签名。安装包哈希发布在 `SHA256SUMS.txt` 与 `update.json`。
- **应用自绘光标自动让位**：浏览器中键自动滚动、画笔等应用直接绘制、不在 16 个系统槽位内的光标保持原生显示；覆盖层立即停止发射并清除全部拖尾/粒子/聚光等附加特效，避免叠在无法替换的图标上。
- **UIAccess 增强显示（可选）**：将本机自签名的 `uiAccess="true"` 副本安装到 `C:\Program Files\CursorMotion`，覆盖层获得 band 2，可绘制在 band ≤2 的系统界面之上；开始菜单（band 6）、Windows 搜索（band 13）、任务栏应用缩略图（band 7）等更高 band 界面无法被任何普通覆盖层越过，自动切换为按当前主题与 DPI 运行时生成的系统箭头兜底（其它光标槽位恢复原版系统光标，不叠加附加特效），离开后恢复覆盖层自绘并重新隐藏系统光标。界面中统一称为「增强显示」，不展示安装细节与技术术语。
- **内置更新器（国内可用）**：设置「系统」页与托盘菜单均可点「检查更新」，在图形化更新窗口中依次查看检查更新 → 下载安装包 → 校验文件 → 开始安装四个阶段：支持可滚动更新说明、下载进度/已下载大小/总量/实时网速/预计剩余时间与取消下载；校验通过后可点「开始安装」，安装器显示安装进度与完成提示并自动重启，启动后托盘气泡确认更新完成。更新清单依次尝试自定义地址、内置镜像、gh-proxy.com / ghproxy.net 实时加速的 GitHub Release 清单、fastly / gcore jsDelivr `@mirror` 镜像、GitHub 官方与 raw 兜底；下载优先使用清单 `mirrors`（gh-proxy.com / ghproxy.net），逐个校验大小与 SHA-256，保留原设置。发布时 CI 自动维护孤儿 `mirror` 分支（`update.json` 供 jsDelivr 分发），见 [docs/PUBLISHING.md](docs/PUBLISHING.md)。
- **无键盘热键**：所有开关都在设置窗口与托盘右键菜单完成，不占用/不冲突任何快捷键。

## 效果一览

| 效果 | 说明 | 可单独开关 |
|---|---|---|
| 全套 E 风格圆润光标 | 16 种系统光标全部自绘：纯平白轮廓 + 主题色内芯（极简白主题反转为深轮廓白芯）；无阴影/渐变/高光；手型为多圆角并集，四向移动/双向/定位针/人像统一风格；非箭头保持热点精确 | — |
| 圆润指针 | 保持双路径经典造型 → Chaikin 平滑 + 圆角；纯平白轮廓 + 主题蓝芯；按压缩放/拖拽轻微拉伸/指针摆头均以热点（尖端）为锚点 | — |
| 指针摆头 | 默认开启，仅默认箭头；尖端随位移牵引，箭尾因惯性滞后并向顶点后方甩动，按力臂叉积累计角速度，再由角弹簧 + 阻尼自然回正；右移向右偏、左移向左偏，停止后轻微回弹；含按住/拖拽、不设角度上限，幅度随特效强度变化 | ✓ |
| 微弧拖尾 | 默认关闭；开启后让所选移动拖尾沿柔和弧线路径发射/绘制（星屑、火花、残影等样式保持不变，不再出现额外的流光或第二个指针轮廓）；关闭移动拖尾时单独显示微弧曲线 | ✓ |
| 指针避让 | I 形文本指针或手形可交互指针出现时，光晕/拖尾/粒子/聚光等附加特效在 0.10 秒内线性淡出至约 10% 不透明度，指针本体不淡化；文本选择与可交互控件两个开关独立控制 | ✓（2 项独立开关） |
| 点击特效 | 四键按压回弹（0.84× / 0.89×，松开过冲）；9 款：经典/星光/烟花（默认）/气泡/声波/花瓣/彩屑/冰晶/爱心。所有样式共用固定 256 粒子池与 3 档强度 | ✓（9 选 1） |
| 长按光环 | 任一按键按住时指针热点周围显示主题色细环（静态绘制，不增加空闲重绘），松手由涟漪扩散接管 | ✓ |
| 拖拽特效 | 按住移动时沿速度方向轻微拉伸（尖端仍精确贴合）、松开弹性复位；6 款：残影/星屑/火花/气泡/丝带/牵引线（默认） | ✓（6 选 1） |
| 移动拖尾 | 11 款：流光（默认）/丝带/星屑/烟花/气泡/残影/电弧/萤火/花瓣/彩屑/冰晶。所有系统光标类型可用 | ✓（11 选 1） |
| 光晕呼吸 | 8 款：柔光/脉冲/星环/极光/日冕/星轨（默认）/光波/六边环；静置后平滑呼吸，速度越快越亮；关闭时渐隐不硬切 | ✓（8 选 1） |
| 晃动聚光 | 屏幕对角线归一化：0.9s 窗口内总路程 ≥ `max(480 DIP, 0.24×对角线)`、有效折返 ≥ 3/4 次（或同向绕圈）且轨迹有界；按住鼠标/拖拽/滚轮期间抑制。进入 0.24s 线性展开（起点半径 6 DIP → 28 DIP），点击取消时半径冻结并 0.16s 线性淡出；6 款：双环/星环（默认）/准星/雷达/星芒/涟漪；灵敏度低（默认）/标准/高 | ✓（6 选 1 + 灵敏度） |
| 滚轮提示 | 5 款：圆环（默认）/胶囊/纯箭头/迷你滚轮/分段条；固定在指针右上方，下滚/上滚显示方向与档位，横滚显示左/右方向（圆环仅显示圆环+方向箭头）；换向/停顿（>0.55s）重新计数；0.75s 后淡出；贴近屏幕边缘自动夹入显示器内 | ✓（5 选 1） |
| 光标形态弹入 | 光标类型切换（箭头↔文本↔手型等）带 0.11 秒 0.94×→1× 线性缩放；隐藏/显示切换（None）不触发 | — |
| 主题与特效配色 | 5 套主题控制光标本体；效果色默认跟随主题，也可在「配色」页自定义主色与点缀色（取色器 + `#RRGGBB` + 交换/恢复主题色），另有轻/标准/强 3 档强度（默认强） | ✓ |

## 全套 E 风格光标

![极光蓝全套光标](docs/images/kinds_aurora.png)

![极简白全套光标](docs/images/kinds_minimal.png)

![程序图标](docs/images/icon.png)

16 种光标：箭头 `Arrow`、文本 `IBeam`、手型 `Hand`、忙碌 `Wait`、后台忙碌 `AppStarting`、十字 `Cross`、向上 `Up`、竖直调整 `SizeNS`、水平调整 `SizeWE`、对角调整 `SizeNWSE` / `SizeNESW`、四向移动 `SizeAll`、禁止 `No`、帮助 `Help`、定位 `Pin`、用户 `Person`。

- **唯一矢量源**：`assets/cursors/*.svg`（由 `tools/gen_cursor_svg.py` 设计期生成）→ `build.ps1` 提取路径写入 `build/cursor_svg_data.inc` → 运行时 `Renderer::BuildGlyphGeometries()` 解析为 Direct2D 几何。
- **造型语言**：纯平 2D、白色外轮廓（`stroke 3.8` 圆头圆角 → 可见 ~1.9 DIP）+ 主题色芯；所有尖角做圆；箭头为 `outer/inner` 双层路径，其余为 `core`（+ 可选 `spin` 旋转弧带 / `hole` 镂空），详见 [docs/CURSOR_STYLE_GUIDE.md](docs/CURSOR_STYLE_GUIDE.md)。
- **程序图标**：`tools/make_icon.ps1` 直接读取 `assets/cursors/arrow.svg` 生成 9 档尺寸 `src/assets/app.ico`（圆角深蓝底 + 蓝色柔光 + 纯平白边蓝芯箭头）。

## 滚轮提示（5 款样式）

![滚轮四态](docs/images/preview_scroll.png)

- **固定位置**：指示器始终位于指针右上方，按样式显示方向与档位（圆环只显示圆环+方向箭头），不再随滚动方向上下/左右移动；贴近屏幕边缘时夹入显示器内。
- **5 款样式**：圆环（默认，圆环+方向箭头）、胶囊、纯箭头、迷你滚轮、分段条，可在设置「特效」页或托盘菜单切换。
- **计数正确**：向下滚 3 下再向上滚 1 下 → 立即变为 **1 个向上提示**（换向或停顿 >0.55 秒重新计数，同类手势最多 3 档）。
- **完整渐显**：渐显计时只在手势开始/换向时重置，连续滚动时稳定全亮，停止 0.75 秒后淡出。
- **横向滚轮**：倾斜滚轮 / 触控板横滑显示 1~3 个左/右方向提示。

## 指针可见性覆盖

- **普通模式（免管理员）**：桌面、普通窗口、任务栏、托盘溢出面板、托盘/右键/Win+X 菜单、置顶窗口上方：覆盖层自动重新置顶，始终显示主题指针与全部特效；覆盖层完全鼠标穿透。
- **高阶层级系统界面**（开始菜单、搜索、任务视图、Alt+Tab、通知中心、表情面板、全屏 UWP CoreWindow、任务栏应用缩略图、DWM 预览等）：当目标窗口 band 高于覆盖层（普通模式 band>1；UIAccess 模式 band>2）时，临时把系统光标切换为按当前主题与 DPI 运行时栅格化的主题箭头（只替换箭头槽位，其它 15 槽位恢复原版系统光标），保证指针可见可点击；这些界面不叠加摆头/拖尾/粒子等附加特效，离开后立即恢复覆盖层自绘与全部特效。栅格化失败时自动退回原版系统箭头。
- **UIAccess 增强覆盖（可选，安装器默认勾选）**：使用 Windows 官方机制把一个 `uiAccess="true"` 且经本机自签证书签名的副本安装到 `C:\Program Files\CursorMotion`；覆盖层获得 band 2，可绘制在 band ≤2 的系统界面之上（完整主题指针与特效），更高 band 的界面（如开始菜单、Windows 搜索、任务栏应用缩略图）使用上述主题系统箭头兜底。需一次 UAC 授权；自签证书（`CN=CursorMotion Local UIAccess`）仅添加到本机 `LocalMachine\My / Root / TrustedPublisher`，关闭增强覆盖或卸载时自动移除。

## 安装（傻瓜式）

1. 双击 `CursorMotionSetup-v*.exe`
2. 图形向导默认已勾选「开机自动启动」「安装完成后立即启动」「启用增强覆盖（UIAccess）」，直接点「安装」
3. 如勾选增强覆盖会弹出一次管理员授权（UAC）请点「是」；取消也不影响普通模式安装（之后可在设置里启用）
4. 完成后托盘出现指针图标，生效即用；重启电脑自动运行（写入 `HKCU\...\Run\CursorMotion`）

- 默认普通安装位置：`%LOCALAPPDATA%\Programs\CursorMotion`；增强覆盖副本：`C:\Program Files\CursorMotion`
- 同时创建开始菜单快捷方式、`HKCU\...\Uninstall\CursorMotion` 卸载项（Windows「设置 → 应用」可常规卸载）
- 静默安装（不弹 UAC，默认不启用 UIAccess）：
  - `CursorMotionSetup-v*.exe /S [--dir=路径] [--no-autostart] [--no-launch] [--uiaccess | --no-uiaccess]`
  - `CursorMotionSetup-v*.exe --uninstall /S`

设置窗口预览：

![设置窗口](docs/images/settings.png)

## 卸载

- Windows 设置 → 应用 → 已安装的应用 → CursorMotion 灵动鼠标 → 卸载
- 或再次双击安装器 → 「卸载」；或 `CursorMotionSetup.exe --uninstall`
- 卸载会：停止程序并恢复全部 16 个系统光标 → 清理 Program Files 增强覆盖副本与本机自签证书 → 删除自启项/快捷方式/注册项/安装目录
- 在设置中点击「增强覆盖：已启用（点击关闭）」可只移除增强覆盖并切回普通模式

## 检查更新（含中国大陆网络）

- 仅当构建时通过 `-Repo 用户名/仓库名`（或 `-Mirror` / 运行时 `[Update] Url=`）写入真实更新源时，设置「系统」页才显示「检查更新」与「自动更新」；本地开发构建（占位 `OWNER/CursorMotion`）直接隐藏该入口，界面不出现任何 `config.ini`/GitHub 配置说明。`tools/package_release.ps1` 也会拒绝在未提供真实 `-Repo` 时打包发布包。
- **自动更新（默认开启，仅自动检查与通知）**：可在设置「系统」页「软件更新」卡片用开关启用或关闭（配置键 `[Update] AutoUpdate=1`，旧配置缺省视为开启）。开启后每次启动约 8 秒后检查一次，运行期间每 7 天检查一次；检查在后台线程进行，失败按 5 分钟→30 分钟→2 小时→6 小时退避重试，不弹错误窗口。发现新版本时用托盘气泡「发现新版本 vX.Y.Z」通知，点击气泡直接用已缓存的清单打开更新窗口查看说明并下载安装（不会自动下载或安装）；同一版本只提醒一次（记录在 `%APPDATA%\CursorMotion\update_state.ini`），用户手动检查过该版本后也不再重复提醒。关闭自动更新不影响手动「检查更新」。
- 点击「检查更新」后：
  - 依次尝试更新清单：`config.ini [Update] Url=`（自定义，仅支持 `https://`）→ 构建时 `-Mirror` → `gh-proxy.com` / `ghproxy.net` 加速的 `github.com/<repo>/releases/latest/download/update.json`（实时权威线路）→ `fastly.jsdelivr.net` / `gcore.jsdelivr.net` 的 `@mirror/update.json` → GitHub 官方 → `cdn.jsdelivr.net` `@mirror` → `raw.githubusercontent.com` → `fastly / gcore / cdn` 的 `@main/update.json` 兜底；会采用所有可用线路中版本号最高的清单，避免旧 CDN 缓存掩盖新版本；清单必须提供合法 `sha256`、正数 `size` 与 HTTPS 下载地址，下载前会校验字段并限制响应体积
  - 更新窗口顶部固定显示四步状态（检查更新 / 下载安装包 / 校验文件 / 开始安装）：发现新版本时显示版本号、当前版本、安装包大小与可滚动的更新内容；点击「立即更新」后先尝试清单 `mirrors`（打包时自动包含 gh-proxy.com / ghproxy.net 安装包地址，可再追加 Gitee/GitCode 等）再回退 `url`，下载安装包到 `%APPDATA%\CursorMotion\Update\`，实时显示进度条、已下载/总量、网速与预计剩余时间，并可随时取消下载
  - 下载完成后自动校验大小与 SHA-256；校验通过显示「更新已准备就绪」，点击「开始安装」后启动安装器并退出主程序。安装器更新界面先显示安装中，再显示安装完成与正在重启软件，随后自动启动新版本；新版本启动后托盘气泡提示「更新完成」。安装过程保留原安装目录、开机自启与增强显示设置。检查或下载失败时可直接重试、打开发布页手动下载或关闭
- 仓库/镜像配置：
  - 构建时 `.\build.ps1 -Repo 用户名/仓库名`（或 `-Mirror https://...`）写入默认更新源；CI 发布的包会自动写入当前 GitHub 仓库
  - 运行时可编辑 `%APPDATA%\CursorMotion\config.ini`：
    ```ini
    [Update]
    Repo=用户名/CursorMotion
    Url=https://gitee.com/用户名/CursorMotion/raw/main/update.json
    Page=https://github.com/用户名/CursorMotion/releases
    ```
- **中国大陆用户**：更新清单优先走 gh-proxy.com / ghproxy.net 加速的 GitHub Release 清单，再回退 fastly / gcore jsDelivr `@mirror`；安装包由 gh-proxy.com / ghproxy.net 下载并校验 SHA-256；也可用 `package_release.ps1 -Mirrors @(...)` 追加 Gitee / GitCode / 自建 OSS 下载地址。完整发布与镜像方案见 [docs/PUBLISHING.md](docs/PUBLISHING.md)。
- **更新协议兼容**：v1.0.3 起固定更新协议——已有候选线路、`schema=2` 清单字段、资产文件名与 `mirror` 分支契约不删除、不改名，未来只追加新线路；`main` 根目录同步 `update.json` 以补齐旧版检查的 `@main` / raw 线路。已安装 v1.0.0–v1.0.2 的用户只要网络能访问 GitHub 或 jsDelivr 的任一旧线路，仍可通过软件自带检查更新升级；若网络同时屏蔽 `github.com`、`raw.githubusercontent.com`、`cdn.jsdelivr.net`，则需一次性手动安装新版安装包。

## 发布（维护者）

推荐使用 GitHub Actions 发布（本地不手工组装发布物）：

```powershell
# 1. 同步提升两个版本号（必须一致）
#    src\common.h            kAppVersion  -> X.Y.Z
#    setup\setup_main.cpp    kSetupVersion -> X.Y.Z
# 2. 本地完整验证
.\build.ps1 -Repo 你的用户名/CursorMotion
.\dist\CursorMotion.exe --selftest
.\dist\CursorMotion.exe --render-preview build\preview.png
.\dist\CursorMotion.exe --render-settings build\settings.png
.\tools\package_release.ps1 -Repo 你的用户名/CursorMotion -SkipBuild -NoBackupCopy
# 3. 提交并打 tag 触发 CI
git add -A; git commit -m "release: CursorMotion vX.Y.Z"
git tag -a vX.Y.Z -m "CursorMotion vX.Y.Z"
git push origin main
git push origin vX.Y.Z
```

CI（`.github/workflows/release.yml`）会自动校验 tag 与 `kAppVersion` 一致、注入当前仓库更新源、构建未签名主程序与安装器、校验 PE 版本元数据与内嵌载荷、执行 `--selftest` / `--render-preview` / `--render-settings` / `--update-info`、打包、创建 GitHub Release 资产、推送孤儿 `mirror` 分支、把 `release\update.json` 同步到 `main` 根目录（供旧版 `@main` / raw 线路使用），并 purge jsDelivr 与校验线上清单。发布后核验 Release 资产、`update.json`、`main` 根清单与 `mirror` 分支，并运行 `CursorMotion.exe --update-selftest https://gh-proxy.com/https://github.com/<repo>/releases/latest/download/update.json`；已有官方版本的用户点击「检查更新」或等待自动检查即可升级。详细步骤（含 manual workflow_dispatch、镜像与缓存刷新、发布前检查清单）见 [docs/PUBLISHING.md](docs/PUBLISHING.md)。

## 使用

- **托盘图标**：左键双击 → 设置窗口；右键 → 菜单（启用灵动鼠标、移动拖尾/光晕呼吸/点击特效/晃动聚光/拖拽特效/滚轮提示的「关闭 + 样式单选」子菜单、微弧拖尾、指针摆头、光标主题子菜单、检查更新…、设置…、退出）。选择样式会自动启用对应效果并立即生效
- **设置窗口**：左侧 4 页导航（特效 / 配色 / 外观 / 系统）+ 右侧实时预览：
  - 特效：6 类样式卡片（开关 + 下拉 + 说明）、聚光触发灵敏度滑块（低/标准/高）、微弧拖尾开关、指针摆头开关（默认开启，切换时预览自动回到「全部」）；选择样式会自动启用对应效果
  - 预览：支持「全部 / 移动拖尾 / 光晕呼吸 / 点击特效 / 晃动聚光 / 拖拽特效 / 滚轮提示」；单类预览会循环演示该类事件（移动拖尾单类预览会体现微弧设置，其它单类预览不叠加指针摆头），效果关闭时仍可仅预览
  - 配色：跟随主题或自定义主色与点缀色（取色器 + `#RRGGBB` 输入 + 交换 + 恢复主题色）、特效强度滑块（轻/标准/强）
  - 外观：5 套主题、动画流畅度滑块（自动 / 60 / 120 / 144 / 240）、指针避让（文本选择时淡化特效 / 可交互控件时淡化特效，默认开启）
  - 系统：开机自启、增强显示、软件更新（检查更新、自动更新开关；仅构建时写入真实更新源才显示）、恢复默认、暂停并还原系统指针
  - 「保存」提交全部设置并热生效，面板保持打开并提示「已保存」；关闭时如存在未保存修改会提示保存/放弃/取消，保存失败会给出原因；同一时间只保留一个设置窗口；预览仅在设置窗口位于前台且可见时重绘；窗口可拖动边缘调整大小或最大化，宽度较窄时会折叠预览区以保证内容不重叠
- **配置文件**：`%APPDATA%\CursorMotion\config.ini`（首次运行自动生成）。旧版配置键完全兼容；开关与样式键：`Arc/PointerTilt/TrailStyle/GlowStyle/ClickStyle/FocusStyle/DragStyle/ScrollStyle/FocusSensitivity/EffectIntensity/PaletteMode/PrimaryColor/SecondaryColor/DimOnText/DimOnHand`（缺少 `PointerTilt` 的旧配置默认视为开启）
- **锁屏 / UAC**：自动暂停并在解锁回桌面后恢复

### 命令行（诊断 / 自动化）

| 参数 | 作用 |
|---|---|
| `--tray` | 正常托盘常驻（默认行为，自启动使用） |
| `--restore` | 立即恢复系统光标（`SPI_SETCURSORS` + 逐槽位兜底） |
| `--cursor-state [--out=文件]` | 输出 `arrow=blank/normal`、`session=locked/unlocked`，逐项列出 16 种系统光标的空白状态与 `hidden=N/16` |
| `--autostart` / `--no-autostart` | 写入/移除 HKCU Run 自启项 |
| `--selftest [--out=文件]` | 物理引擎、动画与状态机自测：零延迟/回弹/拖拽/滚轮/全部 45 款样式可见反馈/粒子池上限与排空/配色解析/新默认值/指针避让线性淡化/预览时间线/指针摆头（方向力矩、累积、回弹、60↔240Hz、DPI、无上限增长、瞬移保护、开关与设置联动）；聚光防误触（小抖动、拖拽、4K、150% DPI、灵敏度排序）、线性进入、退出半径冻结、点击取消等 100+ 断言 |
| `--benchmark [--out=文件]` | 默认渲染、最重样式组合与引擎更新耗时基准 |
| `--render-preview <out.png>` | 输出与实机相同的联络表：`_main`（5 主题 × move/drag/click/scroll/focus）、`_styles_{trail,glow,click,focus,drag,scroll}`（全部样式 × 5 主题，左浅右深）、`_stars_closeup`（星形特效 2× 放大）、`_tilt_states`（指针摆头：中立/右移右倾/回弹恢复/左移左倾）、`_focus_frames`（聚光进入/退出序列）、`_palette_custom`、`_scroll`、`_kinds_0..4`、`_scale` |
| `--render-settings <out.png>` | 输出设置界面 8 张快照：特效/配色/外观/系统、下拉展开、关闭效果仅预览、150% DPI、窄窗口 |
| `--update-info [--out=文件]` | 输出内嵌更新源（`repo=`、`mirror=`、`has_source=0/1`），不联网不弹窗 |
| `--check-update` | 直接打开图形化更新窗口检查并安装更新（诊断/手动入口） |
| `--overlay-selftest [--out=文件]` | 验证 GPU/DComp 覆盖层管线（输出 HARDWARE 或 WARP） |
| `--verify-live <目录>` | 实机端到端冒烟：子进程启动 → 置顶白色测试窗口 → 移动/点击/拖拽/滚轮下3→上1/横向滚轮/X1 → 截屏与基线做差 + **固定胶囊位置与方向 mask 断言** + 屏幕归一化晃动聚光（14 次 ±屏宽/12）→ 线性展开 → 持续显示 → 点击取消断言 + 跨进程点击穿透计数 → 退出恢复校验；锁屏时返回退出码 2 |
| `--update-selftest <清单URL> [--out=文件]` | 诊断：拉取/解析 `update.json`、显示版本与下载地址、下载并校验大小与 SHA-256 |
| `--uiaccess-install [--elevated]` | 安装/更新 UIAccess 增强覆盖（未提权时会请求 UAC；`--elevated` 供提权实例使用） |
| `--uiaccess-remove` | 关闭增强覆盖并切回普通模式（自动请求 UAC，清理 Program Files 副本与本地证书） |
| `--uiaccess-cleanup` | 仅清理增强覆盖文件与证书（安装器卸载时调用） |
| `--force-warp` | 强制 WARP 软件渲染（验证回退链路） |

## 实测指标（本机：Win11 Pro 10.0.26300 / 2560×1600 @150% 240Hz / Intel UHD 核显路径）

| 指标 | 实测 |
|---|---|
| 主程序 `CursorMotion.exe` | 884 KB（905,728 字节，LTO 静态单文件，仅依赖系统 DLL） |
| 安装器 `CursorMotionSetup.exe` | 1.2 MB（1,283,072 字节，内嵌主程序） |
| 重绘策略 | 连续光晕/星环上限 30fps；有限动画按活动帧率；静止且无连续动画跳过 D2D；锁屏/暂停 0 渲染；事件唤醒 ≤4ms |
| 软件光栅基准（本次） | 默认场景 0.215 ms/帧；重组合（极光 + 烟花拖尾 + 烟花点击，92 粒子）0.503 ms/帧；引擎更新 0.089 µs/次（600×420@96dpi，300 帧） |
| 自测 | `--selftest` ALL PASS（含 45 款样式可见反馈、指针避让线性淡出、指针摆头物理与设置联动、新默认值与预览时间线）；`--render-preview` 全部联络表（含 6 类样式、`stars_closeup` 与 `tilt_states`）正常；`--render-settings` 8 张界面快照与 `pointer-dim=OK`、`pointer-tilt=OK` 正常；`--benchmark` 退出码 0 |
| 私有内存 / 持续 CPU | 本次未重新实测百分比；基线仍为 D3D11 + D2D1 + DComp 设备，设置预览仅在前台且可见时定时重绘 |
| UIAccess 实机 | Program Files 副本 Authenticode 签名 Valid、进程 `TokenUIAccess=1`；开始菜单 / Windows 搜索 / Alt+Tab / 任务视图打开期间 `hidden=16/16` 且截屏可见主题指针绘制在系统界面之上 |
| 显示刷新率检测 | 本机 `EnumDisplaySettings` 返回 240Hz；默认跟随 |
| 崩溃安全 | 强制杀进程后系统箭头残留透明 → 再次启动自动 `SPI_SETCURSORS` 自愈并重接管；正常退出必恢复 |

> 注：完整 16 槽位恢复（含 IBeam/Pin/Person）、托盘溢出面板/菜单/Win+X 主题指针、高层界面主题箭头兜底、UIAccess 增强覆盖的实测记录见 `build\validation*\`（不随源码分发）。

## 技术架构

```
assets/cursors/*.svg  16 种光标的唯一矢量源（E 风格；data-layer = outer/inner/core/spin/hole/fill）
src/
├─ main.cpp        wWinMain、CLI 分发（自测/预览/更新自测/UIAccess 等）
├─ app.cpp         托盘常驻主控：单实例、锁屏/解锁、定时重申光标隐藏、退出清理（无全局热键）
├─ hook.h/.cpp     WH_MOUSE_LL 独立线程 + 无锁 SPSC 环形缓冲；Wheel / WheelH / XDown / XUp 等事件
├─ effects.h/.cpp  45 款样式枚举、显示名/说明、新默认值与 #RRGGBB 颜色解析
├─ engine.h/.cpp   物理与状态机：零延迟指针 + 延迟弹簧跟随（微弧拖尾/弹性残影）+ 按压回弹/拖拽拉伸/指针摆头角弹簧/
│                  样式化拖尾、点击、拖拽与滚轮提示（固定 256 池）/残影/滚轮状态机/屏幕归一化晃动聚光与线性时间线
├─ render.h/.cpp   Direct2D + DirectWrite 渲染器：解析嵌入的 SVG 路径几何（BuildGlyphGeometries）→
│                  白轮廓+主题色芯绘制 16 种光标；45 款特效样式（真星形/花瓣/彩屑/雪花/爱心等）、自定义效果色
├─ settings_ui.h/.cpp  自绘四页设置界面（Direct2D/DirectWrite 卡片、开关、下拉、离散滑块、取色器、实时预览画布）
├─ settings_preview.h/.cpp  PreviewRunner 预览时间线：全部/单类循环、拖拽/滚轮/聚光事件模拟
├─ settings_dlg.cpp  设置窗口宿主：单实例激活、模态循环、DPI、动作接线、UIA/更新入口、保存（不关闭）
├─ overlay.h/.cpp  D3D11(HARDWARE→WARP 回退) + D2D1 + DComp 单个 IDCompositionSurface/visual 透明覆盖层；
│                  每帧绘制后以一次 Commit 原子提交内容与重定位偏移，避免旧帧闪现；
│                  每帧 GetCursorInfo + 位图标记识别 16 种光标；应用自绘光标让位（暂停附加特效）；
│                  置顶窗重新置顶；窗口 band 比较 + 高层级主题系统箭头兜底；跟随刷新率
├─ cursor.h/.cpp   16 个系统光标槽位透明化 + 不可见位图标记；保存原始副本并完整恢复
├─ uiaccess.h/.cpp UIAccess 增强覆盖：Program Files 副本、资源清单嵌入（uiAccess="true"）、
│                  本机自签证书（PowerShell PKI）与 Authenticode 签名、自启/快捷方式、提权安装/卸载清理
├─ update.h/.cpp   图形化更新窗口（四阶段状态/可滚动说明/进度/网速/ETA/取消/重试）+ WinHTTP 拉取
│                  update.json（多源，含 jsDelivr @mirror）、版本比较、多镜像下载、大小/SHA-256 校验
├─ config.h/.cpp   UTF-16 INI 配置（互斥锁 + 版本号通知渲染线程热加载）
├─ autostart.h/.cpp HKCU Run 自启
├─ tray.h/.cpp     Shell_NotifyIcon + 弹出菜单（6 类特效子菜单、主题、检查更新、设置）
├─ preview.h/.cpp  --render-preview / --benchmark / --verify-live / --update-selftest / --update-info
├─ selftest.h/.cpp --selftest 断言
└─ app.rc / app.manifest（PerMonitorV2 DPI）
setup/             原生 exe 安装器（图形向导 + UIAccess 复选 + /S 静默 + 开始菜单 .lnk + Uninstall 注册 + 自清理）
tools/             gen_cursor_svg.py（SVG 设计期生成器）、make_icon.ps1（读取 arrow.svg 生成 app.ico）、
                   package_release.ps1（含 mirror 分支载荷）、publish_github.ps1（含自动更新 mirror 分支）
docs/              CURSOR_STYLE_GUIDE.md、PUBLISHING.md、INSTALL.txt 模板、截图与预览图
.github/workflows/release.yml   tag 触发构建 + 自测 + 打包 + GitHub Release + mirror 分支
build.ps1          构建脚本（生成 cursor_svg_data.inc + MinGW-w64 GCC 静态编译 + windres + patched specs）
```

关键设计点：

- **分辨率 / DPI**：app.manifest 声明 PerMonitorV2（启动再兜底 `SetProcessDpiAwarenessContext`），全链路物理像素；几何以 96-DPI DIP 定义 × 指针所在显示器 `GetDpiForMonitor`；跨屏/DPI/显示变化重建交换链并重新居中，多屏按 `MonitorFromPoint` + 物理工作区边界。
- **跟手（零延迟指针）**：指针（箭头及所有其它光标）严格绘制在 `GetCursorPos`/钩子给出的最新真实坐标上；按下/拖拽的缩放、轻微拉伸与指针摆头均以热点为锚点，局部原点始终映射到热点；位置弹簧只驱动延迟跟随者 `pos_`（微弧曲线与所选拖尾的弧线发射路径、拖拽残影），不会额外绘制第二个指针轮廓。
- **指针摆头**：仅 `CursorKind::Arrow`；每帧 DIP 位移牵引尖端，箭头重心因惯性滞后，等效惯性力方向与位移相反。以单位力臂 `L≈(0.557,0.830)` 求绕尖端力矩 `Ly·dx−Lx·dy`（右移为正/顺时针，左移为负/逆时针），累加到角速度后按 `k=80`、`ζ=0.72` 做 240Hz 子步角弹簧积分；`TiltAngle()` 直接输出弹簧角，不设角度或角速度硬上限；角弹簧-阻尼自然决定稳态角与回正，单帧位移超过 `320 DIP` 的光标瞬移直接忽略，避免跨屏/光标 warp 注入异常力矩。关闭开关只停止施力并自然回正；非箭头、`Reset`、`ClearTransient`、原生兜底与外部光标立即清零；`Busy()` 覆盖回弹收敛帧，收敛后仍可空闲跳过绘制。
- **帧率与重绘调度**：`MonitorCtx.refreshHz` 由 `GetMonitorInfoW(MONITORINFOEXW)` + `EnumDisplaySettingsW` 检测（上限 240Hz，无效回退 60）；`Config::fps=0` 跟随显示器，或固定 60/120/144/240。有限动画（按压/粒子/聚光展开）按活动帧率；连续动画样式（8 款光晕与部分聚光样式）上限 30fps；静止且无连续动画、光晕已淡出时跳过 D2D；锁屏/暂停 0 渲染。
- **全套光标接管与上下文**：16 槽位（14 个 `OCR_*` + Pin 32671 + Person 32672）透明化并在 (2,2) 像素写入 alpha=1 不可见标记；覆盖层 `GetCursorInfo().hCursor` + 句柄缓存 + 位图标记识别，支持应用复制句柄（WinForms 等）；识别为 `None`（应用自绘光标）时保持原生显示并暂停附加特效。
- **SVG 光标管线**：`assets/cursors/*.svg` → `build.ps1` 生成 `build/cursor_svg_data.inc`（`SvgCursorDef` 数组）→ `Renderer::Init` 中 `ParseSvgPath` 只支持绝对 `M/L/C/Z` → `ID2D1PathGeometry`（`D2D1_FILL_MODE_WINDING`）；非箭头先白填充 + 3.8 DIP 圆头描边再填主题色，`spin` 绕 `data-cx/cy` 旋转，`hole` 反向 winding 抵消成镂空。
- **滚轮状态机**：`scrollAxis_`（0 竖/1 横）+ `scrollDir_` + `scrollAcc_`(±3) + `scrollAge_` + `scrollShownAge_`；方向/轴变化或 `scrollAge_>0.55s` 重置累加并重置渐显；渲染为指针右上方固定胶囊（20×36 DIP），只按方向/数量画 1~3 个 chevron。
- **晃动聚光（防误触）**：0.9s 窗口、0.25s 静止重置；方向变化 >120° 且距上次折返累计位移 ≥ `max(56 DIP, 0.03×屏对角线)` 才记有效反转；总路程 ≥ `max(480 DIP, 0.24×对角线)`、净位移 ≤路程 35%、最大偏移 ≤对角线 22%；有效反转 ≥3/4 次（低/标准/高）或同向累计转角 ≥360° 触发。任意按键按住、释放/滚轮后 0.25s 内不统计；点击取消并冷却 0.6s。`FocusOpen` 0.24s 线性 0→1（几何 6→28 DIP），`FocusOpacity` 0.10s 线性淡入；取消/关闭时冻结 `FocusOpen` 并用 0.16s 线性淡出，不再用退出归零的 age 重置半径。
- **特效样式**：`effects.h/.cpp` 统一枚举与文案；引擎按**移动距离**而不是帧数发射粒子（星屑/火花/气泡/残影等），`CursorEngine` 对所有粒子执行 `exp(-drag·dt)` 阻尼与重力并强制 256 上限；拖尾/弧线/点击/拖拽在关闭后只停止发射并自然排空。`Renderer::ApplyEffectPalette` 只在效果主色/点缀色变化时重建渐变笔刷；光标 `ptrOuter/ptrInner` 始终取所选主题，不受特效配色影响。设置预览使用 `ID2D1DCRenderTarget` + 独立 `Renderer/CursorEngine`，60fps 计时器仅在窗口可见且父窗口未最小化时运行。
- **UIAccess**：签名的 Program Files 副本才被系统授予 UIAccess 令牌；`BeginUpdateResourceW` 替换 `RT_MANIFEST`（`uiAccess="true"`）→ PowerShell `New-SelfSignedCertificate` + 导入 Root/TrustedPublisher + `Set-AuthenticodeSignature`（校验 Valid）→ 原子替换；以 `explorer.exe` 启动以普通令牌获得 UIAccess；失败回滚不留下未签名 uiAccess 文件；卸载/关闭时删除副本并从三处证书存储移除证书。
- **高阶层级系统的主题箭头兜底**：用 `WindowFromPoint` + 动态 `GetWindowBand`（回退类名列表）比较目标 band 与覆盖层 band（普通模式 1 / UIAccess 模式 2）；目标更高时暂停自绘并临时恢复系统光标、替换 `OCR_NORMAL` 为按当前主题/DPI 运行时栅格化的箭头（`Renderer::CreateThemedArrowCursor` + `cursor::ShowThemedArrowCursor`，失败退回原版系统箭头），离开后调用 `cursor::HideSystemCursors` 恢复覆盖层；主线程周期重申会避让（`Overlay::NativeCursorMode()`）。
- **退出/恢复完整性**：首次接管前为 16 槽位保存 `CopyIcon` 原始副本；`RestoreSystemCursors` 在 `SPI_SETCURSORS` 后检查空白槽位并用副本或 `beam_r.cur` / `aero_*.cur` 补回，正常退出/`--restore` 后 `hidden=0/16`。
- **置顶穿透**：`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE`，跨进程鼠标完全穿透；指针附近置顶窗（托盘面板/菜单/置顶应用）60ms 节流检测并重新置顶。
- **更新器与镜像**：WinHTTP 自动代理 + 超时，下载支持进度回调与取消；手写扁平 JSON 解析（不引入第三方库）；CryptoAPI SHA-256；主程序自绘 D2D 更新窗口展示阶段/进度/速度/ETA 与更新说明，下载到 `%APPDATA%\CursorMotion\Update`，校验通过后以 `--update` 启动安装器；安装器更新模式显示安装进度/完成/重启提示，保留安装目录/自启/增强显示设置，原子替换主程序并自动重启，同时写入 `%APPDATA%\CursorMotion\update_complete.txt` 供新启动的主程序显示托盘气泡（兼容从 Update 目录自动进入更新模式的旧安装器）。`config.ini [Update]` 可覆盖 Repo/Url/Page；清单候选含 gh-proxy.com / ghproxy.net 加速的 GitHub Release 清单与 fastly / gcore jsDelivr `@mirror` 分支，采用版本号最高的清单；打包自动把 gh-proxy.com / ghproxy.net 安装包地址写入 `mirrors`，下载时优先使用镜像并逐个校验大小与 SHA-256。

## 已知边界

- **UAC 弹窗 / 锁屏 / Ctrl+Alt+Del 安全桌面**：Windows 隔离，普通程序无法绘制或替换，那里显示系统默认指针；回到桌面自动恢复灵动指针。
- **开始菜单 / 搜索 / 任务视图 / Alt+Tab / 通知中心 / 表情面板 / 任务栏缩略图**：高于覆盖层 band 的界面（普通模式 band>1，UIAccess 模式 band>2）使用运行时栅格化的主题系统箭头兜底，保证可见可点击，但不绘制摆头/拖尾/粒子等附加特效；离开这些界面后自动恢复覆盖层自绘与全部特效。Windows 11 实测开始菜单（band 6）、Windows 搜索（band 13）、任务栏缩略图宿主（`XamlExplorerHostIslandWindow`，band 7）与 DWM 缩略图辅助窗口（band 16）均高于 UIAccess 覆盖层 band 2，因此都走主题箭头兜底。
- **应用自绘光标**：浏览器/图片查看器中键自动滚动（圆环+上下箭头）、放大镜、Photoshop 画笔、WinForms 私有手型等由应用自己创建并直接绘制的 HCURSOR，不在 16 个系统槽位内，系统级光标方案无法替换；这些光标保持原生显示，覆盖层调用 `ClearTransient(false)` 并跳过全部附加特效绘制，避免遗留涟漪/粒子叠在原生光标上。`SizeAll` 四向移动箭头已覆盖标准系统槽位（32646）的移动/拖动场景。
- **独占全屏游戏**不显示覆盖层；无边框全屏正常（DWM 置顶）。
- 强制结束进程后系统箭头会停留在透明状态，直到下次启动应用（自动自愈）或注销/运行 `--restore`；正常退出不会出现。
- 增强覆盖使用本机自签证书；Windows Defender/SmartScreen 可能对未广泛信誉的自签程序提示，属正常现象；卸载会清理证书。高刷新率（如 240Hz）全特效移动时 CPU 占用高于 60/120fps。
- 独立显卡路径在本机实测更慢且更占内存，默认使用系统默认适配器；`--force-warp` 可验证纯软件回退。

## 代码签名说明

当前暂不接入 SignPath 等第三方代码签名服务，沿用此前发布方式：GitHub Release 中的主程序与安装器未做 Authenticode 签名；安装时按需生成的 UIAccess「增强显示」副本仍由本机自签证书（`CN=CursorMotion Local UIAccess`）签名，仅在本机受信任。发布包完整性由 `SHA256SUMS.txt` 与 `update.json` 中的 SHA-256 校验值保证。

## 开发构建

```powershell
cd CursorMotion
.\build.ps1                  # 产物输出到 dist\（CursorMotion.exe + CursorMotionSetup.exe，自动写入 PE VERSIONINFO）
.\build.ps1 -SkipSetup       # 只编主程序（两阶段签名第 1 步）
.\build.ps1 -SkipMain        # 只重建安装器，复用 dist\CursorMotion.exe（两阶段签名第 2 步）
.\build.ps1 -Repo YanceyW/CursorMotion   # 写入默认更新仓库
python tools\gen_cursor_svg.py          # 改完 gen_cursor_svg.py 后重新生成 assets\cursors\*.svg
powershell -File tools\make_icon.ps1    # 由 arrow.svg 重新生成 src\assets\app.ico
.\tools\verify_release.ps1 -IncludeRelease   # 校验签名、安装器内嵌主程序哈希及发布清单
.\tools\package_release.ps1 -Repo YanceyW/CursorMotion   # 生成 release\ 全部交付物（含 mirror\）与 Documents 备份
```

依赖：MinGW-w64 GCC（含 windres，实测 WinLibs GCC 16.2）、.NET System.Drawing（仅构建时生成 app.ico 用）、Windows PowerShell 5.1 PKI（UIAccess 本机自签签名）、Python 3（仅设计期重新生成 SVG 时需要，普通构建不需要）。构建脚本自动打补丁去掉 MinGW 默认 manifest。GitHub Actions 使用 MSYS2 UCRT64 的 `mingw-w64-ucrt-x86_64-gcc` 构建；正式发布由 CI 直接构建未签名主程序与安装器并打包发布，暂不接入 SignPath。风格与资产规范见 [docs/CURSOR_STYLE_GUIDE.md](docs/CURSOR_STYLE_GUIDE.md)，发布与镜像见 [docs/PUBLISHING.md](docs/PUBLISHING.md)。

## 灵感来源

最初灵感来自 [Shouzhuo-Cursor-Skill](https://github.com/Shouzhuo03/Shouzhuo-Cursor-Skill) 的灵动鼠标演示；滚轮方向提示、长按光环、双击回响、晃动聚光、形态过渡与速度光效等交互思路参考了 [ClickShow++](https://github.com/zhonglixun/ClickShowPlusPlus)、[FluidCursor](https://github.com/lyfiiu/FluidCursor) 与 [Microsoft PowerToys Mouse Utilities](https://learn.microsoft.com/en-us/windows/powertoys/mouse-utilities) 的公开介绍。本项目的全部代码、光标矢量图形与图标均为原创实现。
