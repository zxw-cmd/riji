# Riji (日迹)

**A tiny, native Windows desktop companion for daily todos, long-term memos and a calendar look-back.**

Single portable exe (~700 KB) · C++20 / Win32 / GDI+ · local SQLite · no network, no account, no background service.

[简体中文](README.md) · [Changelog](CHANGELOG.md) · [Roadmap (zh)](docs/ROADMAP.md) · [Contributing](CONTRIBUTING.md)

![Riji Today page](docs/screenshots/01-today.png)

---

## Why Riji?

Most todo and sticky-note apps require an account, sync to the cloud, or ship an Electron/Qt runtime that idles at hundreds of megabytes. Riji does one thing well: **it sits quietly on your Windows desktop, keeps today's tasks in front of you, and lets you look back at what you actually did.**

- **Tiny footprint**: one ~700 KB exe; ~40 MB working set with the main window open, **~2–3 MB** when closed to the tray while the desktop widget stays visible.
- **Local-first**: data lives in `数据\riji.db` next to the exe (or any folder you choose). The code makes no network requests.
- **Zero runtime dependencies**: uses the built-in `winsqlite3.dll`; no .NET, Python, WebView or bundled database.
- **Lives on your desktop**: the widget can float above all windows or sit *on the desktop layer* like a wallpaper, and cooperates with Wallpaper Engine.
- **Calendar look-back**: blue dot = a todo was created/planned that day, green = a todo was completed that day, amber = a memo was written that day. Click a date to see everything that happened.

## Features

### Today — open todos and completed ones

Type a line and press Enter. Click the circle to complete a todo: the text fades, gets a strikethrough and records the completion time. Unfinished items do not disappear — from the next day on they stay at the top marked as **Overdue N days**, until completed, rescheduled or deleted.

### Calendar — look back at every day

- Three dot colours: **blue** = todo planned/created that day, **green** = todo completed that day (including late completions), **amber** = memo written that day.
- Click any date to see four groups on the right: todos planned that day, todos created that day for another day, todos completed later than planned, and full memo text. Todos can be checked/unchecked directly from the detail pane.
- Month navigation (`‹` `›`), "Back to today", wheel scrolling.

![Calendar page](docs/screenshots/02-calendar.png)

### Memos — long-term goals and non-urgent notes

Plain multi-line text, pin to top, edit and delete. Memos are marked on the calendar on their creation date.

![Memos page](docs/screenshots/03-memos.png)

### Desktop widget — always on top or on the desktop layer

Shows only unfinished todos for today and overdue ones; check them off directly on the widget. The card stays minimal: no in-card controls or ▲▼ buttons.

- **Always on top**: floats above normal windows.
- **On desktop**: sits on the desktop layer (above the wallpaper and desktop icons, below normal windows); normal windows naturally cover it; does not appear in the taskbar or Alt+Tab; check-off, drag, double-click to open the app and right-click menu all work directly; re-attaches after wallpaper changes or restarts.
- **Complete and undo instantly**: click the circle to complete (0.8 s green check + strikethrough, then a 1.2 s fade). Click the same circle again within about 2 seconds to undo without a popup; a quick double-click on the circle also undoes and does not open the app.
- **Adjustable row count**: 5 rows by default, adjustable to 3–8 in *Settings → Desktop widget → Widget rows*. Width is fixed and height follows the row count.
- **Wheel to browse**: when open todos exceed the row count, scroll over the widget; a 2 px scroll indicator appears on the right and the footer switches between “还有 N 项 · 滚轮查看” and “滚轮向上查看 · 双击打开”.
- **Hold Ctrl to click through**: with the pointer over the widget, hold `Ctrl` (hover first or press `Ctrl` first — either order works) to let clicks pass through to the window underneath; the card shows an orange dashed border and “Ctrl 穿透中 · 松开恢复操作”, and returns to normal when `Ctrl` is released. Works in both layers.
- **Long-text tooltip**: truncated todos show their full text in a bubble after hovering for about 0.4 s.
- **Move & lock**: drag an empty area of the card; the right-click menu can “锁定位置” (lock position; checking, double-click, right-click and Ctrl pass-through still work) or “重置到右上角” (reset to top-right).
- **Right-click menu**: open app / always on top / on desktop / lock position / reset to top-right / pause·play·next wallpaper / hide widget / settings… / quit.
- Opacity 40%–100%; **lock-screen privacy**: the main window and widget hide automatically when Windows locks or the console disconnects, and restore to their previous visibility after unlock without changing your widget setting.

<img src="docs/screenshots/07-desktop-widget.png" width="380" alt="Desktop widget">

### Global quick capture — with a customizable shortcut

Press `Ctrl + Alt + Space` (default) in any app: a small input box appears at the top of the screen. Type and press Enter — the todo is added to **Today** immediately, even while the main window is hidden in the tray. Change the shortcut in *Settings → Quick capture* by pressing any modifier + key combination.

<img src="docs/screenshots/08-quick-capture.png" width="620" alt="Quick capture dialog">

### Appearance — preset themes, custom accent, light/dark

- 5 built-in themes: Warm Paper, Sea Salt, Matcha, Sakura, Ink Night.
- Custom accent colour via the system colour picker.
- Light / Dark / Follow system.

![Appearance settings](docs/screenshots/04-settings-appearance.png)

![Dark theme](docs/screenshots/06-dark-theme.png)

### Wallpaper Engine integration (optional)

Everything works without Wallpaper Engine. When it is installed:

- **Desktop coexistence**: when enabled, desktop mode keeps the widget on the desktop layer (above the wallpaper, below normal windows) with direct check-off, dragging and right-click menu; when disabled, desktop mode falls back to always-on-top. The widget card covers desktop icons underneath its position — drag it to an empty area if needed.
- **Wallpaper control**: pause / play / next wallpaper from the widget's context menu or Settings (uses Wallpaper Engine's own CLI, spawns no background process).
- **Wallpaper colour pick**: sample the current wallpaper once to generate a matching theme (off by default; no screenshots are taken while off).

### Custom data location

By default data is stored in `<exe folder>\数据\riji.db`. Use *Settings → Data → Change location…* to enter any folder path and migrate your data there, or *Restore default location* at any time. If migration fails (e.g. the target folder already has a `riji.db`, or is not writable), the original location is kept and a message is shown.

![Quick capture and data settings](docs/screenshots/05-settings-quick-data.png)

## Measured memory usage

Measured on a 2560-class display at 200% Windows scaling, using Task Manager's working-set figures:

| State | Working set | Private memory |
| --- | --- | --- |
| Main window open (Today / Calendar / Settings) | ~40 MB | ~18 MB |
| Closed to tray (widget still visible) | **~2–3 MB** | **~5.5 MB** |
| Started with `--autostart` (widget + tray only) | ~22 MB | ~4.5 MB |

Why so small: native Win32 windows and GDI+ drawing on an off-screen bitmap; the canvas is released and the working set trimmed when the main window hides; no resident background polling (only a short 40 ms check while the pointer hovers the widget for Ctrl pass-through), no WebView, no extra runtime. **≤ 30 MB resident memory** is a hard project constraint for every new feature.

## Download and run

1. Grab the latest `Riji-v1.3.1-win64.zip` from **Releases** (a `.sha256` file is provided).
2. Extract anywhere (e.g. `D:\Apps\Riji`) and run `Riji.exe`.
3. The binary is not code-signed; if Windows SmartScreen warns, click *More info → Run anyway*.
4. On first launch Riji creates `数据\riji.db` next to the exe and shows the desktop widget. Clicking × only hides the window to the system tray; use **tray → Quit** to exit.

Requirements: Windows 10 1809+ / Windows 11, x64.

> A source build is named `日迹.exe`; the release archive names the same binary `Riji.exe`.

## Quick usage

| Action | How |
| --- | --- |
| Add a todo | Type in the bar at the top of Today, press Enter; click the date chip to schedule it for another day |
| Complete / undo | Click the circle before a todo; click again to undo. On the widget, click the same circle again within ~2 s to undo |
| Edit / reschedule / delete | Hover a row → `⋯` button on the right |
| Look back | Sidebar → Calendar → click a date |
| Widget wheel | Scroll over the widget when open todos exceed the shown rows (5 by default, 3–8 adjustable) |
| Widget Ctrl pass-through | Hold `Ctrl` with the pointer over the widget to click through, release to restore |
| Widget | Right-click for open / layer / lock position / reset to top-right / wallpaper controls / hide / settings / quit |
| Quick capture | `Ctrl + Alt + Space` → type → Enter (Esc cancels) |
| Start with Windows | Settings → Startup & tray (off by default; per-user Run entry only) |

For the full manual (in Chinese) see [使用说明.md](使用说明.md).

## Data & privacy

- **Location**: `<exe folder>\数据\riji.db` by default; can be changed to any folder in Settings (remembered in `riji.cfg` next to the exe; removed when restored to default).
- **Read-only fallback**: if the exe sits in a non-writable folder such as `Program Files`, data falls back to `%APPDATA%\日迹\riji.db`.
- **Backup**: quit Riji and copy `riji.db` (or the whole data folder).
- **No network**: no accounts, login, sync or telemetry; there are no network calls in the source. Wallpaper Engine integration only reads local installation paths and calls the local `wallpaper32.exe -control …`.
- **Schema**: three standard SQLite tables — `todos`, `memos`, `settings`.

## Build from source

Install [MSYS2](https://www.msys2.org/) and its UCRT64 GCC:

```bash
pacman -S mingw-w64-ucrt-x86_64-gcc
```

Then from the repository root in PowerShell:

```powershell
pwsh -File .\源码\build.ps1
# or specify the toolchain and output name explicitly:
pwsh -File .\源码\build.ps1 -Toolchain "C:\msys64\ucrt64\bin" -ExeName Riji.exe
```

The executable is written to the repository root; intermediate objects go to the system temp folder and are removed after the build.

GitHub Actions ([.github/workflows/build.yml](.github/workflows/build.yml)) installs the toolchain, builds, checks the `VERSIONINFO`, packages `Riji-v1.3.1-win64.zip` + SHA-256 and uploads them as artifacts on every push/PR.

### Project layout

```text
├─ 源码/
│  ├─ build.ps1               one-command build (MSYS2 UCRT64)
│  └─ src/
│     ├─ main.cpp             entry, single instance, data location, autostart, hotkey init
│     ├─ main_window.cpp      main window pages, settings, quick capture dialog, data migration UI
│     ├─ widget.cpp           desktop widget (topmost / desktop layer / opacity / menu)
│     ├─ theme.cpp            5 themes + custom accent + dark mode
│     ├─ db.cpp               dynamic winsqlite3 loading and data access
│     ├─ wallpaper.cpp        Wallpaper Engine detection, control and colour pick
│     ├─ ui.cpp / util.cpp    drawing helpers and utilities
│     └─ app.h / app.rc / app.manifest / app.ico
├─ docs/
│  ├─ screenshots/            screenshots rendered with demo data (no personal paths)
│  ├─ design/ui-sketch.html   early UI sketch (self-contained, no external links)
│  └─ ROADMAP.md              competitor comparison and improvement roadmap (zh)
├─ .github/                   Actions workflow, issue and PR templates
├─ 使用说明.md                 full user manual (zh)
├─ 需求清单.md                 requirements and acceptance record (zh)
├─ CHANGELOG.md
├─ CONTRIBUTING.md
└─ LICENSE (MIT)
```

## Known limitations

- **No reminders / notifications** by design: Riji stays quiet. (Discussed in the roadmap.)
- **No account or cloud sync**: data stays on your machine; copy `riji.db` to move it.
- **Windows only** (Win32 + `winsqlite3.dll`).
- **No auto-update**: watch the Releases page.
- Only single-monitor and single-instance scenarios have been tested so far; multi-monitor / mixed-DPI widget placement is on the roadmap.

## Contributing

- Roadmap and competitor notes: [docs/ROADMAP.md](docs/ROADMAP.md)
- Before opening a PR, please read [CONTRIBUTING.md](CONTRIBUTING.md).
- Bugs and ideas: use the GitHub Issue templates.
- Maintainers publishing a release: see [docs/PUBLISHING.zh-CN.md](docs/PUBLISHING.zh-CN.md) and [docs/release-notes-v1.3.1.md](docs/release-notes-v1.3.1.md) (Chinese).

## Disclaimer

- This project is not affiliated with Wallpaper Engine and ships none of its files; the integration only invokes the locally installed Wallpaper Engine CLI.
- Riji is provided "as is", without warranty of any kind.

## License

[MIT](LICENSE) © 2026 Riji contributors