# Features

## Purpose
维护纯 C++ Windows 图形终端，在独立会话中运行本地和远程命令行程序。

## Status Rules
implemented 表示实现已入库，验收结果以对应提交的 Windows CI 和人工检查为准。deferred 表示暂缓。

## Current Capabilities

### 标签分组、终端链接、目录树和配置迁移 · implemented
- `tab_manager` 与 `workspace` 支持命名逻辑组和独立颜色，按同组轮换，兼容旧会话与工作区。组名参与窗格和最近关闭搜索。
- `terminal_links` 按软换行和单元格宽度定位 HTTP(S) 与本地路径。Ctrl 单击时重新解析，文件交给内置预览器，远程窗格禁用本地路径。识别常见诊断行号并在非分页文件中标记目标行。Ctrl+J 支持本页跳行。
- `folder_tree` 使用独立、可取消的单层枚举，最多 32 层和 2 万个可见节点。类型筛选保留目录和预览，浏览器关闭后清除。后续关注慢盘和映射驱动器的响应。
- `config_transfer` 与 `settings` 共用校验和原子写入。导入保留上一份配置，迁移前应核对自定义命令、连接和路径。
- 主窗口拆分为 `window_events`、`window_input`、`window_render`、`window_tabs` 和 `window_actions`，入口仅处理进程和窗口启动、消息循环。

### 终端菜单、标签整理与文件布局记忆 · implemented
- src/menus.cpp 与 src/browser_menu.cpp 复用 Win32 原生菜单。Shift+右键和 Shift+F10 打开终端菜单，普通右键默认仍快速复制或粘贴。src/terminal_edit.cpp 在确认后由窗口复核粘贴目标。src/chrome.cpp 增加回到最新输出按钮。src/panes.hpp 对分屏按坐标命中，各自累计高精度滚轮增量，不切换输入焦点。
- src/tab_manager.cpp 管理访问顺序、固定边界、组内移动、分隔线重置和关闭计划。关闭左侧、右侧或其他标签会排除当前和固定标签，确认后再次比对所有待关闭窗格标识。最近关闭仍保留十条布局。src/launcher.cpp 管理程序启动与分屏树重建。
- src/browser_layout.cpp 将六种排序、侧栏宽度和显隐保存到本地 FileBrowser.toml，按字段合并跨进程修改。src/local_state.hpp 统一目录收藏和布局文件的互斥写入。Ctrl+F9 恢复默认，损坏或未知版本的记录保留原样。
- tests/tab_tests.cpp 使用真实窗口、菜单、确认框和终端输出验证交互。tests/gui_tests.cpp 另启进程检查布局读写、关闭持久化和重置。tests/core_tests.cpp 检查菜单状态、写锁、无效文件和旧配置。

### 文件排序、阅读布局和常用位置 · implemented
- src/file_list.cpp 通过 Win32 目录枚举在后台读取大小和修改时间，按名称、大小或时间双向排序，文件夹优先，最多 20,000 项。切换排序时复用内存数据，按路径保留选中项，无需重新加载文档或图片。再次打开排序窗口时选中已用规则。当天时间显示时分，跨年显示年月。
- src/browser_navigation.cpp 管理异步导航与历史提交。src/browser_sidebar.cpp 绘制窄屏和宽屏工具栏、元数据、收藏按钮和可拖动侧栏。F9 切换列表，双击分隔线恢复默认。宽度和排序可按用户偏好跨窗口保存。
- src/locations.cpp 按用户保存 128 条以内的主动收藏，统一目录末尾分隔符和大小写匹配，跨窗口写入时加锁、重新读取并原子替换。src/workspace_ui.cpp 集中窗口保存请求、导出、文件选择和工作区列表。选择命名工作区时在独立窗口恢复，不影响现有会话。
- tests/core_tests.cpp 检查同值排序、大小写、时间、锁冲突和损坏文件保护。tests/gui_tests.cpp 在两个 Windows 环境中检查选中状态、跨进程收藏、侧栏拖动、中文筛选和命名工作区多窗口启动。

### 分页设置和本地目录继承 · implemented
- src/preferences.cpp 管理外观、启动与输入、快捷键三页的同一份草稿。保存时检查范围并定位错误字段，取消时丢弃草稿。src/dialog_style.cpp 为设置、连接、改名和各类查找窗口共用按钮、分栏列表、系统高对比度颜色和画刷管理。
- src/appearance.cpp 使用独立的 Screen 和 Renderer 预览配色、ANSI 色条、字体、行高、边距和光标，不启动会话。缓存光标的两种画面，设置或 DPI 改变时重绘。src/settings.cpp 保留 TOML 自定义色，对原始 UTF-8 字节范围按倒序批量修改，再从临时文件重新读入并校验。
- src/key_editor.cpp 筛选并编辑两组共 31 项字母按键。src/dialog_filter.cpp 复用选择器和按键页的上下键、翻页、全选和输入法组合处理。src/shortcuts.cpp 只在组内交换和检查冲突。src/main.cpp 可让加号和本地启动菜单继承当前目录，默认关闭，内置远程连接不传递目录。
- tests/core_tests.cpp 覆盖新旧配置、范围、注释、分组冲突和字体回退。tests/gui_tests.cpp 在两个 Windows 运行器上检查独立预览、取消、跨页定位、重置、保存重开和新标签路径。真实桌面输入法、高对比度与混合 DPI 仍需实机检查。

### 命令入口、主题化查找和按需恢复 · implemented
- src/commands.cpp 将固定组合键与 src/shortcuts.hpp 的可配置绑定汇入可用命令列表。src/menus.cpp 创建独立启动菜单和分组主菜单。src/chrome.cpp 让标签关闭绘制和命中共用坐标。
- src/picker.cpp 为命令、窗格、关闭历史、文件、页内文字和地址选择提供原生 Win32 列表。保留完整行文本，按主题绘制分列结果、当前选择和空状态。高对比度使用系统色。名称查找支持不分大小写的多词交集，正文仍依照原文匹配。
- src/panes.cpp 管理分屏树、快照和每窗口最近 10 个关闭标签。Ctrl+Alt+H 按名称和本地目录筛选，恢复前重新按编号定位，成功后移除该项。窗口关闭即清空历史，远程会话仍需手动重连。

### 浏览路径与前进后退 · implemented
- src/navigation.hpp 维护有限的目录导航记录，src/browser.cpp 处理地址输入、Alt 方向键、侧键和工具栏。只在 src/preview.cpp 后台枚举成功后提交导航，保留原来的选中文件、页码与源码模式。每个方向最多 32 条，退出预览清空，不保存图片缩放和滚动位置。
- tests/core_tests.cpp 验证命令、原生菜单和目录历史边界，tests/gui_tests.cpp 驱动深浅色查找、恢复非最近项、过期选择、无效路径、跨目录往返和日志刷新。仍需桌面高对比度和混合 DPI 验证。

### 标签管理、窗格定位与布局恢复 · implemented
- src/main.cpp 和 src/chrome.cpp 提供右键菜单、双击改名、固定分组、组内排序和查找窗格。选择器按窗格编号重新定位，忽略在对话框打开期间已经退出的目标。
- 放大时保留原分屏几何信息供方向键导航，隐藏窗格继续处理输出，免去不必要的重绘。复制布局和在当前目录新建标签均启动独立会话，复制目录使用现有 Windows 目录跟踪机制。
- src/workspace.cpp 用可选字段保存名称、固定和放大状态，按固定分组还原时同步调整活动索引。tests/core_tests.cpp 覆盖旧格式、中文及代理对边界，tests/gui_tests.cpp 覆盖分屏复制、命名工作区、多窗口恢复、撤销关闭和失效选择。WSL 仍使用启动目录，远程连接须手动重连。

### 预览查找与图片查看 · implemented
- src/picker.cpp 将原生命令面板的输入和列表复用于文件定位与正文查找。Ctrl+P 按当前目录内的名称查找，Ctrl+F 按文字查找当前页，可区分大小写。对话框显示前 200 项。
- src/document.cpp 在每个文本块或表格单元格内按 UTF-16 位置记录最多 10,000 处非重叠匹配。src/browser.cpp 用 DirectWrite 定位并高亮当前结果。F3 和 Shift+F3 循环跳转，换文件、切换源码和翻页时重置。长文本按批排版。
- 图片支持 1 键原始像素、0 键适应窗口和鼠标位置缩放。窗口打印单独创建位图，保留屏幕缓存。
- tests/core_tests.cpp 检查中文、补充字符、表格、大小写和结果数量。tests/gui_tests.cpp 驱动原生查找、文件定位、图片复位与跨页结果清理，截图供复核。

### 终端兼容性、输入与历史输出 · implemented
- src/screen.cpp 解析冒号与分号颜色、独立下划线颜色、DEC G0/G1 线框、制表位、REP、光标样式、焦点上报和部分模式查询。src/renderer.cpp 按像素对齐线框，支持三种光标、斜体、上划线、五种下划线和 DirectWrite 彩色字体。
- src/main.cpp 跟踪当前焦点，在组合期间使用系统预编辑，向输入法提供窗格范围和光标位置。tests/gui_tests.cpp 用合成消息和 ReadConsoleW 比对中文及补充平面字符。真实桌面输入法和混合 DPI 尚待验证。
- src/buffer.cpp 缩短空白较多的历史行，重载时按窗格更新上限。Ctrl+Alt+A 复制保留的文字，Ctrl+Alt+E 以 UTF-8 原子写入，均隔离备用屏幕。tests/core_tests.cpp 覆盖分块输入、组合表情、重排、历史裁剪、文件覆盖保护和五档 DPI 采样。
- .github/workflows/windows.yml 在 main 集中验证，生成带来源提交和 SHA-256 的归档。标签只发布本仓库相同提交的成功主分支推送产物，发布时再次核对四份程序。

### 跨版本验证与资源回收 · implemented
- .github/workflows/windows.yml 在 Windows Server 2022 编译，在 Windows Server 2025 复用同一份便携程序及测试驱动。发布需两个版本均通过。手动运行可指定 1 至 120 分钟。
- tests/gui_tests.cpp 在两个独立窗口交替分屏、输出、关闭窗格和标签，验证末行和原 shell 的状态。预热后允许每进程最多额外增加 6 个线程、24 个句柄和 8 个 GDI 对象，以容纳延迟初始化的系统缓存。结果只覆盖本次运行时段。
- tests/session_tests.cpp 对照测量原生线程、等待、独立进程和空 ConPTY。Server 2022 上两批各 12 次空 ConPTY 若均新增 12 个句柄，则保留原始总量和 CI 警告，单列实测系统增量。Server 2025 始终使用原始数值。应用不干预系统内部句柄。
- 修正 MD4C 在 UTF-16 模式下扫描强调文本内网址时的字符类型。缩略图按像素对齐色块边缘，imgcat 结束后恢复控制台输出模式。图片剪贴板省去一份临时 DIB，预览中的复制路径与关闭快捷键跟随用户配置。
- tests/core_tests.cpp 走实际 Direct2D 离屏渲染路径，在 100%、125%、150%、175%、200% 的缩放参数下逐像素验证相邻半块。跨显示器移动窗口的验证需真实桌面环境。

### 真彩色缩略图和多窗格性能 · implemented
- src/thumbnail.cpp 通过 WIC 缩放图像，src/tools.cpp 为默认 CMD 安装 imgcat，src/screen.cpp 解析单段 OSC 1337 inline 图片。src/renderer.cpp 用实色色块绘制上下半格，缩略图随历史滚动。ConPTY 可能过滤 OSC，因此本地命令使用 ANSI 输出。
- src/session.cpp 把每个会话的进程等待交给 Windows 线程池。src/main.cpp 按窗格编号定位输出，命中未过期时复用搜索结果，并在持续输出时定时刷新。
- tests/core_tests.cpp 覆盖单字节分段、超限恢复、颜色和两万行搜索。tests/gui_tests.cpp 验证真实终端图像输出及 13 个标签缩减后的线程回收。

### 图形设置、命令面板和快捷键 · implemented
- src/preferences.cpp、src/picker.cpp 和 src/app.rc 提供原生对话框。命令面板可按中文名称或英文标识筛选。src/shortcuts.hpp 维护 Ctrl+Shift 和 Ctrl+Alt 两组字母绑定，菜单与终端共用配置。
- src/settings.cpp 按字段更新 TOML，保留注释和连接定义。替换文件前重读并检查范围与按键冲突。写权限不足时保留旧文件，其他窗口需要主动重载。
- tests/core_tests.cpp 检查特殊字符、注释和快捷键冲突，tests/gui_tests.cpp 驱动原生设置与命令筛选并截图。

### 命名工作区与撤销关闭 · implemented
- src/workspace.cpp 将正在运行且已保存的窗口汇总到单个 TOML，读写校验限制在 32 个窗口、256 个窗格和 8 MiB 内。由 src/main.cpp 提供原生文件选择器、命令行导入导出、默认工作区和 10 个关闭标签的内存历史。
- 打开工作区保留现有进程。新的本地终端沿用快照恢复规则，远程连接和任意命令均不重放。已移动的路径需手动重试。
- tests/gui_tests.cpp 检查分屏撤销、双窗口导出、覆盖保护和默认启动。tests/core_tests.cpp 检查快照往返和无效输入。

### 后台预览、大文件与高亮 · implemented
- src/preview.cpp 每窗口在首次浏览时启动一个工作线程，只保留最新请求。后台枚举目录、WIC 解码、解析正文与相对插图，传递像素数据和文档，界面线程独占渲染资源。
- 图片按路径、修改时间、大小复用，最多 16 个条目和 64 MiB。src/browser.cpp 分批建立 DirectWrite 布局。切换文件会丢弃过期结果，已进入系统的阻塞 I/O 要等返回后才能处理新请求。
- src/document.cpp 根据字节位置分页，优先使用换行并保护 UTF-8 和 UTF-16 字符边界。src/highlight.cpp 支持常见源码、配置与 Markdown 围栏的基础词法高亮，跨页状态独立。
- tests/core_tests.cpp 验证中文、emoji 和长行可按页拼回。tests/gui_tests.cpp 覆盖快速切换、图片缓存回访、日志翻页与源码截图。

### 会话可靠性与快捷键 · implemented
- src/workspace.cpp 校验后原子更新主文件和备份。读取主文件失败时尝试备份，注册表使用 Windows KTM 事务成组更新，重新注册可修复缺项。
- src/main.cpp 保留离线目录，提供新标签重试，区分手动和自动保存。交互式 PowerShell 只重写已知选项，Ctrl+O 在远程和备用屏幕透传。
- tests/core_tests.cpp、tests/gui_tests.cpp 和 tests/integration.ps1 检查写入失败、损坏恢复、离线重试和注册冲突。磁盘长期不可写时仍需用户处理。

### 文件浏览与只读预览 · implemented
- src/browser.cpp 从活动目录、文件选择器、拖放或 --view 进入预览，支持切换目录、在此新建标签、复制和缩放。系统 WIC 解码图片，DirectWrite 按可见范围排版。
- src/document.cpp 解析 UTF-8、UTF-16、GB18030 和文本源码。MD4C 以 GitHub 方言识别表格、任务、引用、代码和行内样式。Markdown 只加载文档目录内的本地相对插图。
- tests/core_tests.cpp 和 tests/gui_tests.cpp 验证 Markdown 结构、中文文本、图片复制、目录交接及真实截图。动图仅首帧，暂不支持远程文件系统浏览和网页内容。

### 保存、恢复和系统集成 · implemented
- src/workspace.cpp 在用户目录内按窗口分开存储 TOML，文件锁防止重复打开，写入前比较内容，原子替换。src/main.cpp 记录标签顺序、窗格树、焦点与位置，关机时保留快照。关闭最后一个标签主动丢弃该窗口。
- src/session.cpp 从当前应用创建的本地 x64 shell 获取工作目录，使用 CreateProcessW 工作目录参数启动。系统接口不可用时保留最后已知路径。自定义命令不重放，远程会话不自动连接，WSL 仅记录 Windows 启动目录。
- 可注册当前用户的资源管理器菜单和 App Paths 并撤销。tests/integration.ps1 与 tests/gui_tests.cpp 检查注册归属和清理、多个进程独立恢复、已删除目录与中文工作目录。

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
- planned · 补充桌面 Windows 10/11 的中文输入法、混合 DPI、多显示器和长时间运行验证。
- deferred · 更多图片协议、完整像素级嵌入和复杂字形簇需要独立的布局与资源管理测试。

## Technical Principles
GUI、会话和终端核心均使用 C++20，系统 API 提供窗口、输入、绘制和伪控制台。第三方组件从固定版本源码构建并静态链接。

## Delivery Plan
Windows x64 构建及核心、GUI 集成测试在 GitHub Actions 执行。Windows 便携程序只需 my_cmd.exe，配置模板和许可证内嵌。发布时另附 Linux x64 musl 命令行客户端、两平台 UPX 版和 SHA-256 清单。

## Change Log
- 2027-01-01 v0.17.0 增加标签分组和颜色、终端链接与源码行号定位、按需目录树、文件类型筛选与设置迁移，拆分主窗口模块。
- 2027-01-01 v0.16.0 增加终端与文件右键菜单、批量整理标签、上次使用的标签、历史两端跳转和浏览布局持久化。
- 2027-01-01 v0.15.0 新增文件元数据与六种排序、侧栏宽度和阅读模式、共享目录收藏和命名工作区快速选择。
- 2027-01-01 v0.14.0 增加分页设置、独立终端预览、行高和内边距、新标签目录继承与 31 项快捷键编辑，统一原生对话框配色。
- 2027-01-01 v0.13.0 重组命令和菜单、分离窗格与选择器模块，增加按名称恢复关闭标签、路径跳转与目录历史。
- 2026-12-31 v0.12.0 支持标签命名与固定、窗格查找与放大、复制分屏布局和当前目录操作，保留旧会话兼容性。
- 2026-12-30 v0.11.0 支持按文件名定位、查找当前页、表格和源码高亮跳转、图片原始尺寸和鼠标位置缩放。
- 2026-12-30 v0.10.0 增加终端样式、组合字符、光标和输入法处理、滚动历史压缩及文本导出，发布复用同一提交的已测文件。
- 2026-12-30 v0.9.1 修复 UTF-16 Markdown 链接、图片渲染和预览快捷键，增加双窗口资源回收与跨系统验证。
- 2026-12-30 v0.9.0 添加终端字符缩略图、线程池等待、搜索缓存与 CI 性能记录。
- 2026-12-30 v0.8.0 加入图形设置、命令面板、快捷键冲突处理和按字段写回。
- 2026-12-30 v0.7.0 增加命名工作区、默认启动项、跨窗口导出和撤销关闭标签。
- 2026-12-30 v0.6.0 接入后台文件浏览、图片缓存、分页阅读和语法高亮。
- 2026-12-30 v0.5.1 增加会话备份、离线目录重试、事务式系统注册及 Markdown 位图复用。
- 2026-12-30 启动会话可靠性修订并记录后续预览、工作区与性能计划。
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
- 2026-12-30 接入静态 MD4C、原生图片和文件预览。加入窗口级会话恢复、关机保护、目录跟踪和当前用户注册管理。
