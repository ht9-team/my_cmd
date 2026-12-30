# My Cmd

[![Windows](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml/badge.svg)](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml)

基于 C++20、Win32 和 ConPTY 的 Windows 本地终端。使用 Direct2D / DirectWrite 绘制窗口内容，支持多个独立会话、分屏、中文输入、滚动历史和 ANSI 颜色。

## 下载和启动

在 [Windows Actions](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml) 选择最近一次成功运行，登录 GitHub 后从 Artifacts 下载 `my_cmd-windows-x64` 并解压。双击 `my_cmd.exe` 默认进入系统命令提示符。目标平台为 Windows 10 1809 或更高版本的 x64 系统，建议使用更新的 Windows 11。可执行文件未签名。

使用标题栏下方的加号打开新标签，点击下拉按钮或右击标签栏可选择 Windows PowerShell、PowerShell 7 或 WSL。后两者需要系统已安装相应程序。也可从现有终端指定首个会话，后续新建的会话仍使用配置中的默认命令。

```powershell
.\my_cmd.exe
.\my_cmd.exe powershell.exe -NoLogo
.\my_cmd.exe -- cmd.exe /K ver
.\my_cmd.exe wsl.exe -d Ubuntu
```

关闭窗格会结束关联会话及其作业中的子进程，请先保存工作。命令以状态 0 退出后窗格自动关闭，非零退出码保留在屏幕上，可按 Enter 关闭。

## 操作

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+Shift+T / Ctrl+Shift+W | 新建标签 / 关闭当前窗格 |
| Ctrl+Tab / Ctrl+Shift+Tab | 后一个 / 前一个标签 |
| Ctrl+Shift+D / Ctrl+Shift+E | 向右 / 向下分屏 |
| Ctrl+Shift+P | 循环切换窗格，也可直接点击 |
| Ctrl+Shift+A | 选择当前窗格的可见屏幕 |
| 鼠标左键拖选，Ctrl+Shift+C | 选择并复制，Ctrl+C 留给前台程序 |
| Ctrl+Shift+V / Shift+Insert | 粘贴，包含换行时先确认 |
| 右击终端 | 有选区时复制，其他情况粘贴 |
| 滚轮 / Shift+PageUp、PageDown | 浏览滚动历史 |
| Ctrl+滚轮 / Ctrl 加减号 / Ctrl+0 | 缩放 / 恢复字号 |
| 按住 Shift 拖选或滚动 | 临时接管启用鼠标上报的终端程序 |

## 配置

修改 EXE 同目录的 [settings.toml](settings.toml) 后重启生效。缺少文件时使用内置默认值。配置中的 shell 可以启动程序，仅使用可信配置。优先使用等宽字体，找不到指定字体时回退到 Consolas。历史行数按窗格分别计算。

## 构建与验证

构建入口为 [GitHub Actions 工作流](.github/workflows/windows.yml)。推送 main、提交 PR 或手动触发 Windows 工作流即可。Windows Server 2022 runner 使用 MSVC 和 CMake，从源码构建并静态链接 [toml++ 3.4.0](https://github.com/marzer/tomlplusplus/tree/v3.4.0)，源码归档的 SHA-256 固定在 CMakeLists.txt。终端核心由项目自行实现。运行依赖 Windows 系统组件，便携包附带 toml++ 许可证。

CTest 包含终端状态、UTF-8 分块、键盘编码及配置解析测试，并启动真实 Win32 窗口，通过 ConPTY 和 cmd.exe 验证交互、输出、标签、分屏及退出。打包后再次运行便携版 EXE，验证中文字符输入、回显、窗口标题与 Unicode 剪贴板。全部通过后上传便携包。

## 兼容范围

支持常用 VT/ANSI 控制序列、16/256 色与真彩色、备用屏幕、括号粘贴和常用鼠标上报。未实现完整 xterm 协议、图片协议或复杂字形簇宽度计算。缩窄窗口会裁剪当前屏幕右侧内容，历史文本不会重新折行。中文输入法候选框、字体回退及多显示器 DPI 建议在实际桌面环境检查。
