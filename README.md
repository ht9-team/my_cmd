# My Cmd

[![Windows](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml/badge.svg)](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml)

基于 C++20、Win32 和 ConPTY 的 Windows 本地终端。使用 Direct2D / DirectWrite 绘制窗口内容，支持本地和 SSH 会话、可拖动分屏、中文输入、历史搜索、ANSI 颜色及文件传输。

![Windows CI 窗口中的分屏、搜索匹配和状态栏](docs/search.png)

## 下载和启动

在 [Windows Actions](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml) 选择最近一次成功运行，登录 GitHub 后从 Artifacts 下载 `my_cmd-windows-x64`。请完整解压并保留 tools 子目录。双击 my_cmd.exe 默认进入系统命令提示符。目标平台为 Windows 10 1809 或更高版本的 x64 系统，建议使用更新的 Windows 11。可执行文件未签名。

使用标题栏下方的加号打开新标签，点击下拉按钮或右击标签栏可选择 Windows PowerShell、PowerShell 7 或 WSL。后两者需要系统已安装相应程序。也可从现有终端指定首个会话，后续新建的会话仍使用配置中的默认命令。

```powershell
.\my_cmd.exe
.\my_cmd.exe powershell.exe -NoLogo
.\my_cmd.exe -- cmd.exe /K ver
.\my_cmd.exe wsl.exe -d Ubuntu
```

关闭窗格会结束关联会话及其作业中的子进程，请先保存工作。有多个会话时关闭整个窗口需要确认。命令以状态 0 退出后窗格自动关闭，非零退出码保留在屏幕上，可按 Enter 关闭。

## 搜索与选择

按 Ctrl+Shift+F 在当前窗格查找，包括已经滚出屏幕的文本。拖选文字后打开搜索可带入选区。Enter 向上查找，Shift+Enter 向下查找，Alt+C 或 Aa 切换大小写匹配。Esc 退出搜索。结果仍然选中，便于复制。双击选择单词，三击选择一行。鼠标选中后按 Ctrl+C 可复制，没有选区时 Ctrl+C 交给前台程序。

## 操作

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+Shift+T / Ctrl+Shift+W | 新建标签 / 关闭当前窗格 |
| Ctrl+Tab / Ctrl+Shift+Tab | 后一个 / 前一个标签 |
| Ctrl+1 至 Ctrl+9 | 直接选择对应标签，标签栏也支持滚轮切换和拖动排序 |
| Ctrl+Shift+空格 | 打开操作菜单 |
| Ctrl+Shift+S | 打开 SSH / SFTP 连接窗口 |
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

修改 EXE 同目录的 [settings.toml](settings.toml) 后按 Ctrl+Shift+R。主题、字体和复制设置即时生效，默认命令和历史容量在新窗格生效。设置 copy_on_select = true 后选中文字会自动复制。缺少文件时使用内置默认值。配置中的 shell 可以启动程序，仅使用可信配置。优先使用等宽字体，找不到指定字体时回退到 Consolas。历史行数按窗格分别计算。

## 构建与验证

构建入口为 [GitHub Actions 工作流](.github/workflows/windows.yml)。推送 main、提交 PR 或手动触发 Windows 工作流即可。Windows Server 2022 runner 使用 MSVC 和 CMake，从源码构建并静态链接 [toml++ 3.4.0](https://github.com/marzer/tomlplusplus/tree/v3.4.0)，源码归档的 SHA-256 固定在 CMakeLists.txt。终端核心由项目自行实现。运行依赖 Windows 系统组件，便携包附带 toml++ 许可证。

CTest 包含终端状态、UTF-8 分块、键盘编码及配置解析测试，并启动真实 Win32 窗口，通过 ConPTY 和 cmd.exe 验证交互、输出、标签、分屏及退出。打包后再次运行便携版 EXE，验证中文字符输入、回显、窗口标题与 Unicode 剪贴板。CI 还会打印普通、搜索和窄窗口视图到 win32-previews，检查四个 EXE 的直接依赖，并在 127.0.0.1 的临时测试服务上验证 SSH 中文交互、主机指纹、PTY 尺寸同步、原生 SFTP 连接对话框及文件传输。Python 和 AsyncSSH 仅用于 CI 测试，不会打入便携包。全部通过后上传程序。

## 兼容范围

支持常用 VT/ANSI 控制序列、16/256 色与真彩色、备用屏幕、括号粘贴和常用鼠标上报。未实现完整 xterm 协议、图片协议或复杂字形簇宽度计算。普通屏幕和历史会按记录的软换行重排，备用屏幕的布局由前台程序负责。中文输入法候选框、字体回退及多显示器 DPI 建议在实际桌面环境检查。

## SSH 与文件传输

按 Ctrl+Shift+S 打开远程连接窗口，填写主机、端口、用户名，或选择 settings.toml 中配置的连接。首次连接请先用可信渠道核实主机指纹。可以在配置中指定 SHA256 主机指纹和 PPK 文件路径。密码和私钥口令由 PuTTY 交互提示，不写进配置或命令行。PuTTY 的主机密钥缓存使用当前 Windows 用户的注册表。

    .\my_cmd.exe --ssh dev@example.org:2222
    .\my_cmd.exe --sftp dev@example.org
    .\my_cmd.exe --ssh Lab

最后一条命令使用自定义的 Lab 配置。支持 user@[IPv6]:port。下拉菜单也提供 SFTP 入口。打开本地命令行后可以使用随包提供的工具，例如在 SFTP 会话内输入 help、ls、get 或 put，或者在本地命令行执行以下命令。

    pscp -P 2222 report.txt dev@example.org:/tmp/
    psftp -P 2222 dev@example.org

请保留 tools 子目录。构建从 [PuTTY 0.85 官方归档](https://www.chiark.greenend.org.uk/~sgtatham/putty/0.85.html) 编译 Plink、PSFTP 和 PSCP，校验源码 SHA-256。三个控制台工具均独立静态链接，随便携包分发。Plink 的 Windows 前端包含本项目的 UTF-8、VT 输入和远端窗口尺寸适配。工具路径只对本程序及子进程生效，未修改系统 PATH。许可见打包文件 LICENSE-PuTTY.txt。

## 交互设计参考

- [Windows Terminal 搜索](https://learn.microsoft.com/windows/terminal/search) 的窗格内查找、查找方向和大小写切换。
- [Windows Terminal 分屏](https://learn.microsoft.com/windows/terminal/panes) 的焦点移动和键盘调节比例。
- [Windows Terminal 交互设置](https://learn.microsoft.com/windows/terminal/customize-settings/interaction) 的选中复制、长文本与多行粘贴提醒。
- [PuTTY 官方手册](https://www.chiark.greenend.org.uk/~sgtatham/putty/0.85/htmldoc/) 的主机指纹、PPK 及文件传输操作。
