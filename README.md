# 日迹 · Riji

**常驻内存只有几 MB 的 Windows 原生待办 × 备忘录 × 月历回看桌面小工具。**

单文件绿色版（约 700 KB）· C++20 / Win32 / GDI+ · 本机 SQLite · 不联网、不上传、无账号、无后台服务。

[English](README.en.md) · [使用说明](使用说明.md) · [更新日志](CHANGELOG.md) · [路线图](docs/ROADMAP.md) · [参与贡献](CONTRIBUTING.md)

![日迹 今天页](docs/screenshots/01-today.png)

---

## 为什么是「日迹」

市面上待办 / 便签类应用很多，但大多需要账号、依赖云端，或者用 Electron / Qt 写成——常驻内存动辄上百 MB。日迹只做一件事：**安静地待在你的 Windows 桌面上，把你今天该做的事和过去做过的事记清楚**。

- **极小**：单个 exe 约 700 KB；主窗口打开约 40 MB 工作集，关窗缩到托盘后 **约 3 MB**（私有内存约 5.5 MB）。
- **纯本地**：数据默认存在软件目录的 `数据\riji.db`，也可改到任意文件夹；程序里没有任何联网请求。
- **零依赖**：直接调用系统自带 `winsqlite3.dll`，不需要安装 .NET / Python / WebView / 数据库。
- **能贴桌面**：挂件可以在「始终置顶」和「贴到桌面（像壁纸一样待在桌面层）」之间切换，并兼容 Wallpaper Engine。
- **月历回看**：蓝点＝那天有待办、绿点＝那天完成过待办、橙点＝那天写过备忘录；点日期看当天完整记录。

## 功能一览

### 今天：当天待办 + 已完成

输入一句话按回车即添加；点圆圈完成——文字变浅、划上删除线并记下完成时间。没做完的不会消失，第二天起作为「已过期」排在最上面，直到完成、改期或删除。

![今天页](docs/screenshots/01-today.png)

### 月历：回看每一天

- 三色打点：**蓝**＝当天新增或安排在这天的待办，**绿**＝当天完成过待办（含跨日补完），**橙**＝当天写过备忘录。
- 点任意日期，右侧分四组列出：当天待办 / 当天新增安排到别日 / 当天跨日补完 / 当天备忘录，并可直接勾选或取消。
- 支持 `‹` `›` 翻月、「回到今天」、滚轮浏览。

![月历页](docs/screenshots/02-calendar.png)

### 备忘录：长期目标与不着急的事

纯文本、可换行、可置顶、可编辑删除。适合记录长期目标、读书摘录、想法清单；按创建日在月历打橙点。

![备忘录页](docs/screenshots/03-memos.png)

### 桌面挂件：始终置顶 / 贴到桌面

只显示今天未完成和已过期未完成的待办，直接在挂件上勾选完成。

- **始终置顶**：浮在所有普通窗口上方，随时能看见。
- **贴到桌面**：像壁纸一样待在桌面壁纸层，普通窗口自然盖住它；不占任务栏、不进 `Alt+Tab`；切换壁纸或重启后自动重新贴合。
- 支持拖动、缩放、滚轮滚动、右键菜单，透明度 40%–100% 可调。

<img src="docs/screenshots/07-desktop-widget.png" width="380" alt="桌面挂件">

### 全局快捷录入：任何程序里都能记一笔

默认按 `Ctrl + Alt + Space`，屏幕上方弹出小输入框；输入内容后按回车，直接加入「今天」的待办。主窗口藏在托盘里也能用。快捷键可在「设置 → 快捷录入」里按任意组合键重新设置。

<img src="docs/screenshots/08-quick-capture.png" width="620" alt="全局快捷录入">

### 外观：预设主题 + 自定义主色 + 明暗模式

- 5 套预设主题：暖纸、海盐蓝、抹茶绿、樱粉、夜墨。
- 自定义主色：系统取色器任选颜色，整套界面围绕它重新配色。
- 明暗模式：浅色 / 深色 / 跟随系统。

![外观设置](docs/screenshots/04-settings-appearance.png)

![深色主题](docs/screenshots/06-dark-theme.png)

### 与 Wallpaper Engine 配合（不依赖）

没安装 Wallpaper Engine 也不影响任何功能；安装后可以在设置里使用：

- **桌面共处**：贴到桌面时，挂件位于动态壁纸之上、桌面图标之下，不被动态壁纸盖住。
- **壁纸控制**：在挂件右键菜单或设置页暂停 / 继续 / 切到下一张壁纸（调用 Wallpaper Engine 自带命令，不常驻进程）。
- **壁纸吸色**：开启后点一下，从当前壁纸取一个最显眼的颜色生成整套配色（平时不截屏）。

### 数据位置可自定义

数据默认保存在 `<软件目录>\数据\riji.db`。在「设置 → 数据 → 更改位置…」输入任意文件夹路径即可把数据迁移过去；也可以随时「恢复默认位置」。迁移失败（例如目标文件夹已有 `riji.db`、无写入权限）会保留原位置并给出提示。

![快捷录入与数据设置](docs/screenshots/05-settings-quick-data.png)

## 内存实测

在 2560 级分辨率、Windows 200% 缩放的机器上，按任务管理器同口径读取：

| 状态 | 工作集（任务管理器「内存」） | 私有内存 |
| --- | --- | --- |
| 主窗口打开（今天 / 月历 / 设置页） | 约 40 MB | 约 18 MB |
| 关闭主窗口，缩到托盘（挂件继续显示） | **约 3 MB** | **约 5.5 MB** |
| `--autostart` 开机自启启动（仅挂件 + 托盘） | 约 22 MB | 约 4.5 MB |

为什么这么小：原生 Win32 窗口 + GDI+ 画在内存位图上；关闭主窗时主动释放离屏画布并收缩工作集；没有后台轮询、没有 WebView、没有额外运行时。**常驻内存 ≤ 30 MB** 是项目的硬红线，所有新功能都必须满足。

## 下载与运行

1. 到本仓库的 **Releases** 页面下载最新版 `Riji-v1.3.0-win64.zip`（并可用同目录的 `.sha256` 校验）。
2. 解压到任意文件夹（例如 `D:\Apps\Riji`），双击 `Riji.exe`。
3. 程序没有购买数字签名，Windows 若弹出「已保护你的电脑」，点「更多信息 → 仍要运行」即可。
4. 首次运行会在 exe 同目录生成 `数据\riji.db` 和桌面挂件；右上角 × 只是隐藏到系统托盘，**托盘右键 → 退出日迹** 才真正退出。

系统要求：Windows 10 1809 及以上 / Windows 11，x64。

> 源码构建出的本地文件名是 `日迹.exe`，Release 压缩包里叫 `Riji.exe`，是同一个程序（仅文件名不同）。

## 使用要点

| 操作 | 说明 |
| --- | --- |
| 添加待办 | 今天页顶部输入 → `回车`；点右侧日期胶囊可安排到别的日子 |
| 完成 / 取消 | 点待办前圆圈；再点一次取消 |
| 更多操作 | 鼠标悬停条目 → 右侧 `⋯`：编辑、改日期、删除 |
| 月历看历史 | 左侧「月历」→ 点日期；滚轮翻详情 |
| 挂件右键 | 打开主界面 / 层级切换 / 壁纸控制 / 隐藏挂件 / 设置 / 退出 |
| 托盘图标 | 双击打开主界面；右键退出 |
| 全局快捷录入 | 默认 `Ctrl + Alt + Space`，输入后 `回车` 加入今天；`Esc` 取消 |
| 开机自启 | 设置 → 启动与托盘（默认关闭；写入当前用户启动项，不写服务） |
| 壁纸取色后还原 | 设置 → 外观 → 恢复预设色 |

更完整的操作说明见 [使用说明.md](使用说明.md)。

## 数据与隐私

- **数据位置**：默认 `<Riji.exe 所在目录>\数据\riji.db`；可在设置里改到任意文件夹，位置记录在软件目录的 `riji.cfg` 中；恢复默认后该文件自动删除。
- **只读回退**：如果程序放在 `Program Files` 等不可写目录，会自动回退到 `%APPDATA%\日迹\riji.db`。
- **备份**：退出日迹后复制 `riji.db`（或整个数据文件夹）即可。
- **不上网**：没有账号、登录、云同步、统计上报，源码里不包含任何联网请求。Wallpaper Engine 联动只读取本机安装路径并调用本机 `wallpaper32.exe -control …`，不上传任何数据。
- **数据库结构**：SQLite 三张表 `todos`、`memos`、`settings`，标准 SQLite 文件可用任意工具查看。

## 从源码构建

需要 [MSYS2](https://www.msys2.org/) 的 UCRT64 工具链：

```powershell
pacman -S mingw-w64-ucrt-x86_64-gcc
```

然后在 PowerShell 中：

```powershell
# 在仓库根目录执行
pwsh -File .\源码\build.ps1
# 如工具链不在默认位置，可显式指定：
pwsh -File .\源码\build.ps1 -Toolchain "C:\msys64\ucrt64\bin" -ExeName Riji.exe
```

构建产物输出到仓库根目录（默认 `日迹.exe`，可用 `-ExeName` 改名）；中间文件放在系统临时目录并在结束后自动清理，不会污染仓库。

GitHub Actions（[.github/workflows/build.yml](.github/workflows/build.yml)）会在每次 push / PR 时自动安装工具链、编译、校验文件版本号并打包 `Riji-v1.3.0-win64.zip` 与 SHA-256 产物上传。

### 目录结构

```text
├─ 源码/
│  ├─ build.ps1               一键构建脚本（MSYS2 UCRT64）
│  └─ src/
│     ├─ main.cpp             入口、单实例、数据位置、自启、热键初始化
│     ├─ main_window.cpp      主窗口四页、设置、快捷录入弹窗、数据迁移入口
│     ├─ widget.cpp           桌面挂件（置顶 / 贴桌面 / 透明度 / 右键菜单）
│     ├─ theme.cpp            5 套主题 + 自定义主色 + 深色模式
│     ├─ db.cpp               winsqlite3 动态加载与数据读写
│     ├─ wallpaper.cpp        Wallpaper Engine 探测、控制与吸色
│     ├─ ui.cpp / util.cpp    绘图辅助与通用工具
│     └─ app.h / app.rc / app.manifest / app.ico
├─ docs/
│  ├─ screenshots/            演示数据截图（无个人路径）
│  ├─ design/ui-sketch.html   初版界面草图（纯本地，无外链）
│  ├─ PUBLISHING.zh-CN.md     发布到 GitHub 的步骤
│  ├─ release-notes-v1.3.0.md v1.3.0 发布说明
│  └─ ROADMAP.md              竞品对比与改进路线
├─ .github/                   Actions 构建、Issue / PR 模板
├─ 使用说明.md                面向使用者的完整说明
├─ 需求清单.md                需求、设计与验收记录
├─ CHANGELOG.md
├─ CONTRIBUTING.md
└─ LICENSE (MIT)
```

### 技术栈

- **语言**：C++20，纯 Win32 API + GDI+；不依赖 Qt / .NET / Python / WebView。
- **数据**：运行时 `LoadLibraryW("winsqlite3.dll")` 使用 Windows 自带 SQLite，单连接，内存缓存 + 即时落库。
- **渲染**：主窗 / 弹窗为离屏 32 位 DIB 画布 + GDI+ 抗锯齿；挂件用分层窗口逐像素 Alpha。
- **构建**：MSYS2 UCRT64 g++ 静态链接（`-static -static-libgcc -static-libstdc++ -s`），单文件 exe；`windres` 编译图标、清单与 `VERSIONINFO`。

## 已知限制与取舍

- **不做系统提醒 / 通知推送**：这是产品定位上的选择——保持「安静、不打扰」；如需提醒可使用「可选提醒」路线图条目来讨论。
- **没有账号与云同步**：数据只在你本机；想多机使用可以手动复制 `riji.db`。
- **Windows 专属**：依赖 Win32 与 `winsqlite3.dll`，没有跨平台计划。
- **暂无自动更新**：请关注 Releases 页面。
- 仅测试了单显示器与单实例；多显示器 / 混合 DPI 场景的挂件定位还在路线图中。

## 路线图与参与贡献

- 改进路线（竞品对比、P0/P1/P2 清单）：[docs/ROADMAP.md](docs/ROADMAP.md)
- 想提交代码或文档：先读 [CONTRIBUTING.md](CONTRIBUTING.md)。
- 遇到问题或有想法：欢迎通过 GitHub Issues 反馈（模板会提示需要哪些信息）。
- 维护者发布新版本：见 [docs/PUBLISHING.zh-CN.md](docs/PUBLISHING.zh-CN.md) 与 [docs/release-notes-v1.3.0.md](docs/release-notes-v1.3.0.md)。

## 声明

- 本项目与 Wallpaper Engine 的开发商（Wallpaper Engine / David Zhang 等）没有任何关联，也不包含其任何文件；联动功能仅调用你本机已安装的 Wallpaper Engine 自带命令行。
- 日迹按 MIT 许可证开源，按「现状」提供，不附带任何明示或暗示的担保。

## License

[MIT](LICENSE) © 2026 Riji contributors