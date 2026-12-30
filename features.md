# Features

## Purpose
维护纯 C++ Windows 图形终端，在独立会话中运行本地和远程命令行程序。

## Status Rules
implemented 表示实现已入库，验收结果以对应提交的 Windows CI 和人工检查为准。deferred 表示暂缓。

## Current Capabilities

### 文件预览、会话恢复与系统集成 · in progress
- 目标：从终端浏览目录，显示常见图片、文本和 GitHub 风格 Markdown，重启后恢复多窗口工作目录和布局。
- 计划：基于 WIC、DirectWrite、MD4C 源码和独立窗口记录实现。注册限定在当前用户，可撤销。
- 验证：Windows 实际预览、多个独立进程退出与恢复、缺失目录回退和注册清理。

### 主题图库 · implemented
- 在 25 套预设之间切换，色卡显示示例命令与 ANSI 色块。可在实际终端内容上预览，应用后保留配置文件的注释、字体与连接定义，取消则还原原有颜色。
- src/themes.cpp 和 src/gallery.cpp 提供色表与布局，src/renderer.cpp 在绘制时解析 ANSI 索引，src/settings.cpp 原子写入主题名。tests/core_tests.cpp 逐套验证配色和配置读写。
- Windows 实际截图见 [图库](docs/themes.png) 和 [浅色预览](docs/light.png)。在只读目录中使用时，主题选择仅在本次运行中生效。

### 图片和文字剪贴板 · implemented
- 可复制当前窗格或选区的渲染图片，支持 PNG 和 Windows 位图。粘贴图片时将 PNG 写入本机临时目录并插入带引号的路径。支持 Unicode 选区、光标行复制和多行合并粘贴。
- src/clipboard.cpp 通过 WIC 转换图片，src/main.cpp 处理快捷键与远程会话限制，src/keys.cpp 处理换行和控制字符。tests/gui_tests.cpp 在真实 ConPTY 会话中检查粘贴的数据、文件签名和图像尺寸。
- 内置远程窗格拒绝本机图片路径。从本地 shell 手动启动的远程客户端无法自动识别。临时 PNG 由使用者按需清理。

### 会话与输入 · implemented
- 目标与结果：支持本地 shell、独立标签和可嵌套的水平或垂直分屏，中文输入、拖选及可见屏幕复制、粘贴确认。
- 实现：src/main.cpp、src/session.cpp、src/keys.cpp。每个窗格独立使用 ConPTY，读写和关闭操作在后台执行。
- 风险与后续：在多种输入法及长时间输出场景下继续验证，检查子进程退出行为。

### 终端与显示 · implemented
- 目标与结果：提供颜色、光标、滚动历史、备用屏幕与可缩放等宽字体。
- 实现：src/screen.cpp 增量解析 UTF-8 与 VT，src/renderer.cpp 通过 DirectWrite 和 Direct2D 分段绘制。
- 风险与后续：复杂 emoji 的宽度可能与前台程序不一致，持续增加边界用例。

### 配置与交付 · implemented
- 目标与结果：从 settings.toml 读取主题、字体与默认命令，通过 Actions 下载 x64 便携包。
- 实现：src/settings.cpp、CMakeLists.txt、.github/workflows/windows.yml、tests/。从仓库内编译第三方源码，执行 CTest。
- 风险与后续：升级依赖时复核来源、哈希和许可，检查单文件包的动态依赖。

### SSH 与文件传输 · implemented
- 目标与结果：连接对话框、命令行和 TOML 配置共享主机、端口、用户名、PPK 路径和主机指纹，支持 SSH、SFTP 和命令行 PSCP。
- 实现：src/remote.cpp、src/connect.cpp、src/tools.cpp、third_party/putty/mycmd.c。上游 C 客户端静态链接到 C++20 应用，使用同一 EXE 的独立进程运行。
- 风险与后续：升级时检查前端补丁、许可、运行库依赖和交互式终端兼容性。

### 界面与易用性 · implemented
- 目标与结果：标签可排序，分隔条可拖动，状态栏显示缩放和活动信息。支持按单词与整行选择、查找历史和热加载配置。
- 实现：src/chrome.cpp 统一绘制和点击区域，src/buffer.cpp 将 UTF-16 匹配位置映射到双宽单元格，src/main.cpp 分派快捷键。
- 风险与后续：继续验证变更 DPI 时的编辑框及超长逻辑行。终端逻辑区和备用屏幕分离，重排不会改变全屏程序的字符网格规则。

## Planned Features
- deferred · 图片协议和复杂字形簇需要独立的布局与资源管理测试。

## Technical Principles
GUI、会话和终端核心均使用 C++20，系统 API 提供窗口、输入、绘制和伪控制台。第三方组件从固定版本源码构建并静态链接。

## Delivery Plan
Windows x64 构建及核心、GUI 集成测试在 GitHub Actions 执行。Windows 便携程序只需 my_cmd.exe，配置模板和许可证内嵌。发布时另附 Linux x64 musl 命令行客户端、两平台 UPX 版和 SHA-256 清单。

## Change Log
- 2026-12-30 初始实现，加入 Windows 构建与真实 shell 回归测试。
- 2026-12-30 增加便携包中文双向传输与剪贴板验证，避免每帧重复调整 Direct2D 目标大小。
- 2026-12-30 接入 PuTTY 工具和静态依赖检查，补充远程配置字段和选择即复制选项。
- 2026-12-30 增加仅绑定回环地址的 SSH 交互、窗口尺寸、错误主机指纹拒绝和 SFTP 往返测试。
- 2026-12-30 记录软换行，普通屏幕按逻辑行重排，搜索和复制保留双宽字符边界。
- 2026-12-30 标签栏引入原生矢量图标、未读标记、拖动排序、SSH 和搜索。底栏显示窗格尺寸和缩放；支持拖动分隔条、方向键调整、全屏和配置重载。CI 打印窗口留作视觉核对。
- 2026-12-30 修复远程尺寸定时器上下文，补充中文双向测试。窄标签显示简短会话名，将提升权限标记移至状态栏，增加多会话关闭确认。
- 2026-12-30 从 Win32 客户区像素核对分隔条拖动，使用 SFTP 配置对话框验证交互与退出，并附上真实搜索视图。
- 2026-12-30 将 PuTTY 与 toml++ 源码纳入仓库，三个远程工具合并到单一 EXE。增加空目录启动、内置命令、许可、重命名后远程连接以及运行目录检查。
- 2026-12-30 将 PSCP 和 PSFTP 的私有应答处理限定在各自源文件，扩展目录列表与强制 SCP 协议的二进制往返检查。
- 2026-12-30 为文件传输恢复上游独立的 SSH 协议列表与默认端口。内置命令退出时还原控制台输入模式和代码页，增加配置模板创建与保留已有配置的测试。
- 2026-12-30 为 Windows 单文件终端及 Linux musl 远程命令行附件加入原版、UPX 版、哈希校验和带标签的发布流程。
- 2026-12-30 增加 25 套主题、色卡与实时预览，支持选区或窗格复制为图片、本地粘贴 PNG 路径、复制光标行和合并多行粘贴。保留自动复制后的选区，防止接着复制图片时截取整个窗格。

- 2026-12-30 开始实现文件浏览、多窗口恢复和资源管理器集成。
