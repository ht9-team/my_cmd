# My Cmd

[![Windows](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml/badge.svg)](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml)

基于 C++20、Win32 和 ConPTY 的 Windows 单文件终端。使用 Direct2D / DirectWrite 绘制窗口内容，支持本地和 SSH 会话、可拖动分屏、中文输入、历史搜索、ANSI 颜色及文件传输。

![Windows CI 窗口中的分屏、搜索匹配和状态栏](docs/search.png)

## 下载和启动

从 [GitHub Releases](https://github.com/ht9-team/my_cmd/releases/latest) 下载 [my_cmd.exe](https://github.com/ht9-team/my_cmd/releases/latest/download/my_cmd.exe)，双击即可进入命令提示符。Windows x64 原版和 `my_cmd-upx.exe` 压缩版均为单文件。升级时可以保留已有的 `settings.toml`，0.2 的 `tools` 目录不再需要。目标平台为 Windows 10 1809 或更高版本的 x64 系统。程序未签名，可用 `Get-FileHash .\my_cmd.exe` 核对发布页中的 `SHA256SUMS`。

使用标题栏下方的加号打开新标签，点击下拉按钮或右击标签栏可选择 Windows PowerShell、PowerShell 7 或 WSL。后两者需要系统已安装相应程序。也可从现有终端指定首个会话，后续新建的会话仍使用配置中的默认命令。

```powershell
.\my_cmd.exe
.\my_cmd.exe powershell.exe -NoLogo
.\my_cmd.exe -- cmd.exe /K ver
.\my_cmd.exe wsl.exe -d Ubuntu
```

关闭窗格会结束关联会话及其作业中的子进程，请先保存工作。有多个会话时关闭整个窗口需要确认。命令以状态 0 退出后窗格自动关闭，非零退出码保留在屏幕上，可按 Enter 关闭。

## 25 套配色

按 **Ctrl+Shift+K** 或点击右上角的调色板，进入配色图库。点击色卡或用方向键选择，按空格查看当前终端内容，Enter 或双击保存，Esc 放弃。小窗口下可以滚轮或翻页键浏览。切换配色会更新界面和历史输出的 16 种 ANSI 颜色，保留程序设置的 RGB 真彩色。

![25 套配色的实际窗口截图](docs/themes.png)

[查看实际分屏内容的浅色预览](docs/light.png)。预览时仍可按方向键比较各套配色，切换不会重启当前会话。

包含 Campbell、One Dark、Dracula、Nord、Tokyo Night、Catppuccin Mocha 和 Latte、Gruvbox 深浅色、Solarized 深浅色、Monokai、GitHub 深浅色、Rosé Pine、Kanagawa、Everforest、Ayu Mirage、Night Owl、Material Ocean、Violet Haze、Ubuntu、High Contrast、One Light 和 My Cmd。也可以在 `settings.toml` 设置 `theme = 'Nord'`。设置 `theme = ''` 或删除该项后，启用自定义的 `background`、`foreground` 和 `accent`。若目录只读，选择仅对本次运行生效。

## 图片和文字剪贴板

- **复制图片**　用鼠标选中文字后按 `Ctrl+Alt+C`，即可粘贴到画图、文档或聊天窗口。复制的是当前可见选区的渲染图，保留配色和字号。没有选区时会复制整个活动窗格。剪贴板同时提供 PNG 和 Windows 位图。
- **粘贴图片**　在本地窗格按 `Ctrl+Alt+V`，将剪贴板中的 PNG 或位图保存为 `%TEMP%\MyCmd-{GUID}.png`，再插入带双引号的完整路径。程序不发送回车，不会自动上传或直接在终端显示图片。内置 SSH / SFTP 窗格会拦截本机图片路径。从本地 shell 手动启动的 ssh 等程序无法自动识别。临时图片会保留供调用程序读取，用完后可自行删除。
- **复制文字**　按 `Ctrl+Shift+C` 复制选区，无选区时复制光标所在行。有选区时也可以按 `Ctrl+C`。没有选区的 `Ctrl+C` 会传给前台程序。开启 `copy_on_select` 后，自动复制文字会保留选区，方便接着按 `Ctrl+Alt+C` 复制同一段内容的图片。
- **粘贴文字**　`Ctrl+Shift+V` 和 `Shift+Insert` 优先粘贴文字，只有图片时粘贴图片路径。多行文字或超过 5120 个 UTF-16 单元时先显示预览。使用 `Ctrl+Alt+L` 可将多行文字合并为单行后粘贴。本地普通屏幕也支持 `Ctrl+V`，在内置远程会话和备用屏幕中会传给前台程序。配置 `ctrl_v_paste = false` 可在所有会话中保留该按键。

## 搜索与选择

按 Ctrl+Shift+F 在当前窗格查找，包括已经滚出屏幕的文本。拖选文字后打开搜索可带入选区。Enter 向上查找，Shift+Enter 向下查找，Alt+C 或 Aa 切换大小写匹配。Esc 退出搜索。结果仍然选中，便于复制。双击选择单词，三击选择一行。

## 操作

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+Shift+T / Ctrl+Shift+W | 新建标签 / 关闭当前窗格 |
| Ctrl+Tab / Ctrl+Shift+Tab | 后一个 / 前一个标签 |
| Ctrl+1 至 Ctrl+9 | 直接选择对应标签，标签栏也支持滚轮切换和拖动排序 |
| Ctrl+Shift+空格 | 打开操作菜单 |
| Ctrl+Shift+S | 打开 SSH / SFTP 连接窗口 |
| Ctrl+Shift+K | 配色图库及实时预览 |
| Ctrl+Alt+C / Ctrl+Alt+V | 复制为图片 / 粘贴图片路径 |
| Ctrl+Alt+L | 将多行文字粘贴为单行 |
| Ctrl+Shift+F | 在当前窗格搜索历史 |
| Alt+方向键 | 切换到相邻窗格 |
| Alt+Shift+方向键 | 调整分屏比例，也可拖动分隔条，双击恢复均分 |
| Ctrl+, / Ctrl+Shift+R | 编辑 / 重新加载配置 |
| F11 | 切换全屏 |
| Ctrl+Shift+D / Ctrl+Shift+E | 向右 / 向下分屏 |
| Ctrl+Shift+P | 循环切换窗格，也可直接点击 |
| Ctrl+Shift+A | 选择当前窗格的可见屏幕 |
| 鼠标左键拖选，Ctrl+Shift+C | 选择并复制 |
| Ctrl+Shift+V / Shift+Insert | 粘贴，包含换行或超过 5120 个 UTF-16 单元时先预览确认 |
| 右击终端 | 有选区时复制，其他情况粘贴 |
| 滚轮 / Shift+PageUp、PageDown | 浏览滚动历史 |
| Ctrl+滚轮 / Ctrl 加减号 / Ctrl+0 | 缩放 / 恢复字号 |
| 按住 Shift 拖选或滚动 | 临时接管启用鼠标上报的终端程序 |

## 配置

首次启动使用内置默认值。按 `Ctrl+,` 可在 EXE 同目录创建并编辑 [settings.toml](settings.toml)，已有文件会原样打开。创建配置时所在目录需要可写。保存后按 `Ctrl+Shift+R`。主题、字体和复制设置即时生效，默认命令和历史容量在新窗格生效。设置 copy_on_select = true 后选中文字会自动复制。配置中的 shell 可以启动程序，仅使用可信配置。优先使用等宽字体，找不到指定字体时回退到 Consolas。历史行数按窗格分别计算。

## 构建与验证

[GitHub Actions](.github/workflows/windows.yml) 在 Windows Server 2022 上使用 MSVC 和 CMake 构建 x64 Release。推送 main、提交 PR、推送版本标签或手动触发均可启动。终端和 GUI 使用 C++20。toml++ 3.4.0 和 PuTTY 0.85 客户端源码已纳入 [third_party](third_party/README.md)，检出后构建应用无需联网下载依赖。PuTTY 使用上游 C 代码，三个工具共用 SSH 引擎。静态链接两套依赖和 MSVC 运行库，保留对 Windows 系统 DLL 的调用。

CI 执行终端核心测试，启动真实 Win32 窗口和 ConPTY 测试标签、分屏、搜索、中文输入输出与剪贴板，并上传窗口截图到 `win32-previews`。打包检查只允许一个 EXE 和预期的系统 DLL。随后在单独目录中重命名程序，检查内置客户端和许可证，并通过 127.0.0.1 临时服务验证主机指纹、交互式 SSH、PTY 尺寸、SFTP 连接对话框以及文件往返一致性。测试阶段会下载 AsyncSSH，Python 和 AsyncSSH 均不参与产品构建和运行。

版本标签触发双平台构建及回环测试。通过后发布原版、UPX 版和 SHA-256 清单。Linux x64 附件通过 musl-gcc 静态编译同一份 PuTTY 客户端代码，只提供命令行远程工具。可以执行以下命令。

```sh
chmod +x my_cmd-linux-x64-musl
./my_cmd-linux-x64-musl --help
./my_cmd-linux-x64-musl --ssh -P 2222 dev@example.org
./my_cmd-linux-x64-musl --sftp dev@example.org
```

## 兼容范围

支持常用 VT/ANSI 控制序列、16/256 色与真彩色、备用屏幕、括号粘贴和常用鼠标上报。未实现完整 xterm 协议、图片协议或复杂字形簇宽度计算。普通屏幕和历史会按记录的软换行重排，备用屏幕的布局由前台程序负责。中文输入法候选框、字体回退及多显示器 DPI 建议在实际桌面环境检查。

## SSH 与文件传输

按 Ctrl+Shift+S 打开远程连接窗口，填写主机、端口、用户名，或选择 settings.toml 中配置的连接。首次连接请先用可信渠道核实主机指纹。可以在配置中指定 SHA256 主机指纹和 PPK 文件路径。密码和私钥口令由 PuTTY 交互提示，不写进配置或命令行。PuTTY 的主机密钥缓存使用当前 Windows 用户的注册表。

    .\my_cmd.exe --ssh dev@example.org:2222
    .\my_cmd.exe --sftp dev@example.org
    .\my_cmd.exe --ssh Lab

最后一条命令使用自定义的 Lab 配置。支持 `user@[IPv6]:port`。在 SFTP 会话内可输入 `help`、`ls`、`get` 或 `put`。

### 命令行工具

在 My Cmd 默认的 CMD 窗格里可以直接使用 `plink`、`pscp`、`psftp`。这三个别名仅对当前控制台的交互式 CMD 生效。程序不会更改系统 PATH。

```bat
plink -V
pscp -P 2222 report.txt dev@example.org:/tmp/
psftp -P 2222 dev@example.org
```

其他 shell 和脚本可直接使用同一程序的 `--plink`、`--pscp`、`--psftp` 子命令，其余参数沿用 PuTTY 语法。My Cmd 属于 Windows GUI 程序，部分 shell 可能提前返回。在 CMD 脚本里可以使用 `start "" /b /wait` 等待程序退出。以下示例可在 CMD 中运行。

```bat
start "" /b /wait ".\my_cmd.exe" --plink -V
start "" /b /wait ".\my_cmd.exe" --pscp -P 2222 report.txt dev@example.org:/tmp/
start "" /b /wait ".\my_cmd.exe" --psftp -P 2222 dev@example.org
start "" /b /wait ".\my_cmd.exe" --licenses
```

每个远程会话都在独立进程中运行同一个 EXE，系统的 cmd.exe 负责提供控制台。程序无需释放临时工具文件。配置模板及两个依赖的许可都在 EXE 的资源中，`--licenses` 可输出完整许可。

## 交互设计参考

- [Windows Terminal 搜索](https://learn.microsoft.com/windows/terminal/search) 的窗格内查找、查找方向和大小写切换。
- [Windows Terminal 分屏](https://learn.microsoft.com/windows/terminal/panes) 的焦点移动和键盘调节比例。
- [Windows Terminal 交互设置](https://learn.microsoft.com/windows/terminal/customize-settings/interaction) 的选中复制、长文本与多行粘贴提醒。
- [PuTTY 官方手册](https://www.chiark.greenend.org.uk/~sgtatham/putty/0.85/htmldoc/) 的主机指纹、PPK 及文件传输操作。
