# 发布到 GitHub 的步骤（以 v1.3.0 首次发布为例）

> 本文档记录首次发布流程；发布 v1.3.1 及后续版本时按第 7 节替换版本号与发布说明即可（最新说明见 `docs/release-notes-v1.3.1.md`）。

本文档写给第一次发布本仓库的维护者，按顺序照做即可。所有命令在项目根目录（`D:\app\备忘录项目`）的 PowerShell 中执行。

## 0. 发布前检查

- [ ] 仓库里的 `LICENSE` 版权署名目前是 `Riji contributors`，想改成你的名字 / ID 可直接编辑 `LICENSE`（以及 `源码/src/app.rc` 里的 `CompanyName` / `LegalCopyright`，重编一次即可）。
- [ ] 已退出正在运行的日迹。
- [ ] 执行 `git status` 后，**绝不能出现** `数据/`、`riji.db`、`riji.cfg`、`日迹.exe`、`Riji.exe`、`dist/`（`.gitignore` 已忽略它们；`dist/` 里的 zip 只在网页上传到 Release，不进 Git 仓库）。
- [ ] 截图（`docs/screenshots/`）使用演示数据，不含真实待办与个人路径。

## 1. 安装 Git 并初始化本地仓库

安装 [Git for Windows](https://git-scm.com/download/win)（或 GitHub Desktop，见下方备用方案），然后：

```powershell
cd D:\app\备忘录项目
git init -b main
git add .
git status
```

确认 `git status` 里列出的是源码、文档、截图、配置模板等，**没有** `数据/`、`*.db`、`*.exe`、`dist/`、`riji.cfg`。然后提交：

```powershell
git commit -m "chore: initial open-source release v1.3.0"
```

> 如果提示需要设置用户名邮箱：
> `git config --global user.name "你的名字"`、`git config --global user.email "你的邮箱"`。

## 2. 在 GitHub 创建空仓库

1. 登录 GitHub → 右上角 **+** → **New repository**。
2. Repository name 填 `riji`（或 `riji-desktop`，全小写）。
3. 选择 **Public**。
4. **不要**勾选 Add a README file / Add .gitignore / Choose a license（仓库里已有这些文件，勾了会冲突）。
5. 点 **Create repository**。

## 3. 推送代码

```powershell
git remote add origin https://github.com/<你的用户名>/riji.git
git push -u origin main
```

第一次 push 会弹出浏览器登录 GitHub（Git Credential Manager），授权即可。

**备选方式：**

- 已安装 [GitHub CLI](https://cli.github.com/)：`gh auth login` 后执行
  `gh repo create riji --public --source=. --remote=origin --push`，一步完成建库和推送。
- 不想敲命令：安装 GitHub Desktop → File → Add local repository 选择 `D:\app\备忘录项目` → Publish repository（取消勾选 Keep this code private）。

推送完成后打开 `https://github.com/<你的用户名>/riji` 检查：README 与截图正常显示、`LICENSE` 在右侧显示 MIT、`数据/` 等个人数据没有出现在仓库里。

## 4. 检查 GitHub Actions 自动构建

1. 进入仓库顶部的 **Actions** 标签页，等待 `Build` 工作流出现且变绿（约 1–3 分钟）。
2. 点进这次运行，底部 **Artifacts** 可下载 `Riji-v1.3.0-win64`（即 CI 重新编译并打包的 zip 和 `.sha256`），可与本地 `dist/` 里的包交叉验证。
3. 如果 Actions 失败：点开失败步骤看日志；常见原因是 `源码/build.ps1` 路径或版本校验，修正后 `git add . && git commit && git push` 即可重跑。

## 5. 打标签并创建 Release

```powershell
git tag -a v1.3.0 -m "v1.3.0"
git push origin v1.3.0
```

然后在网页上传发布包：

1. 仓库右侧 **Releases** → **Draft a new release**。
2. **Choose a tag**：选择刚推送的 `v1.3.0`（没有就选 Create a new tag）。
3. **Release title**：`v1.3.0 — 首个开源版本`。
4. **Describe this release**：复制 `docs/release-notes-v1.3.0.md` 的内容。
5. 把 `dist/Riji-v1.3.0-win64.zip` 和 `dist/Riji-v1.3.0-win64.zip.sha256` 拖进附件区域，等待上传完成。
6. 点 **Publish release**。

同样可以用 `gh` 一条命令替代：

```powershell
gh release create v1.3.0 dist/Riji-v1.3.0-win64.zip dist/Riji-v1.3.0-win64.zip.sha256 --title "v1.3.0 — 首个开源版本" --notes-file docs/release-notes-v1.3.0.md
```

发布后检查：Release 页面的两个附件可以下载；下载 zip 解压后里面有 `Riji.exe`、`README.md`、`README.en.md`、`LICENSE`、`使用说明.md`、`CHANGELOG.md`。

## 6. 填写仓库 About（简介与 Topics）

在仓库首页点 About 右侧的 ⚙️：

- **Description**：`3 MB 常驻的 Windows 原生待办 · 备忘录 · 月历回看桌面挂件，纯本地不联网`
- **Website**：留空即可
- **Topics**（逐个添加）：
  `windows` `todo` `memo` `desktop-widget` `win32` `cpp` `gdiplus` `sqlite` `wallpaper-engine` `local-first` `privacy` `lightweight` `portable`
- 可选：勾选 Releases、Packages（不需要）。

## 7. 后续版本怎么发

1. 更新版本号：`源码/src/app.rc`（`FILEVERSION` / `PRODUCTVERSION` / 字符串版本）、设置页「关于」文案、`README` 里的下载文件名、`.github/workflows/build.yml` 的 `$ver` 与版本校验、`CHANGELOG.md`。
2. 重新构建并打包 `dist/Riji-vX.Y.Z-win64.zip` 与 `.sha256`（本地命令见 `源码/build.ps1`）。
3. 提交、推 tag（`vX.Y.Z`）、按第 5 步创建 Release。

## 常见问题

- **`git push` 报 `src refspec main does not match any`**：还没有提交，或默认分支不是 `main`；执行 `git branch -M main` 后再 push。
- **`remote origin already exists`**：`git remote set-url origin https://github.com/<你的用户名>/riji.git`。
- **推上去的文件太大 / 包含 exe 或 db**：立刻 `git rm --cached <文件>` 并提交；如果已经推送到公开仓库，需重写历史（`git filter-repo`）或删库重建。**千万不要把真实 `riji.db` 推到 GitHub。**
- **墙内访问 GitHub 较慢**：可使用 GitHub 加速或代理，仅影响 `git push`，不影响日迹程序本身（它不联网）。
- **Actions 里中文路径报错**：确认 `build.yml` 使用的是 `shell: pwsh` 且命令为 `./源码/build.ps1`；GitHub 的 `windows-latest` runner 对 UTF-8 路径支持正常。