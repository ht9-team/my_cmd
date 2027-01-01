# My Cmd

[![Windows](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml/badge.svg)](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml)

基于 C++20、Win32 和 ConPTY 的 Windows 单文件终端。使用 Direct2D / DirectWrite 绘制窗口内容，支持本地和 SSH 会话、可拖动分屏、中文输入、历史搜索、ANSI 颜色、文件传输、文件预览及多窗口恢复。

![Windows CI 窗口中的分屏、搜索匹配和状态栏](docs/search.png)

## 下载和启动

从 [GitHub Releases](https://github.com/ht9-team/my_cmd/releases/latest) 下载 [my_cmd.exe](https://github.com/ht9-team/my_cmd/releases/latest/download/my_cmd.exe)，双击启动，首次使用默认进入命令提示符。Windows x64 原版和 `my_cmd-upx.exe` 压缩版均为单文件。升级时可以保留已有的 `settings.toml`，0.2 的 `tools` 目录不再需要。目标平台为 Windows 10 1809 或更高版本的 x64 系统。程序未签名，可用 `Get-FileHash .\my_cmd.exe` 核对发布页中的 `SHA256SUMS`。

使用标题栏下方的加号打开新标签。旁边的下拉箭头可选择 CMD、Windows PowerShell、PowerShell 7 或 WSL，也能打开 SSH、SFTP 和已配置的连接。标签栏空间不足时，箭头变为查找窗格按钮。此时从右上角的“…”进入“新建终端与连接”。PowerShell 7 和 WSL 需要系统已安装相应程序。也可从现有终端指定首个会话，后续新建的会话仍使用配置中的默认命令。

```powershell
.\my_cmd.exe
.\my_cmd.exe powershell.exe -NoLogo
.\my_cmd.exe -- cmd.exe /K ver
.\my_cmd.exe wsl.exe -d Ubuntu
```

关闭窗格会结束关联会话及其作业中的子进程，请先保存工作。有多个会话时关闭整个窗口需要确认。命令以状态 0 退出后窗格自动关闭，非零退出码保留在屏幕上，可按 Enter 关闭。

## 标签与窗格

[固定标签](docs/pinned.png) · [临时放大单个窗格](docs/zoomed.png) · [查找窗格](docs/pane-picker.png) · [最近关闭的标签](docs/recent-tabs.png)

右击标签可打开该标签的操作菜单。按 **Ctrl+Alt+F** 列出当前窗口的所有窗格，输入组名、标记颜色、标签名、程序标题或本地目录即可筛选。前面的数字表示标签和窗格序号，圆点标记当前窗格。打开时会选中当前窗格，直接按 Enter 可留在原处。可以输入多个关键词，例如 `构建 portable`。按 ↑ / ↓ 选择，Enter 跳转。标签栏放不下所有标签时，加号旁的叠窗按钮也能打开列表。

| 操作 | 使用方式 |
| --- | --- |
| 切回上次使用的标签 | **Ctrl+F6** 在最近使用的两个标签之间切换。移动或固定标签后仍可切回。 |
| 移动标签 | **Ctrl+Shift+PageUp / PageDown** 左移或右移一位，仅限同一固定分组。 |
| 批量关闭 | 右击标签，选“整理标签”，按左侧、右侧或其他标签批量关闭。菜单显示可关闭数量，确认前会列出受影响的标签数与窗格数。当前标签和固定标签始终保留。 |
| 重置分隔线 | 在“标签与窗格”中选“重置全部分隔线”，退出放大状态，把当前标签中的每条分隔线移回各自中点。 |
| 重命名 | [双击标签](docs/rename.png)或按 **Ctrl+Alt+N**。名称最多 64 个 UTF-16 单元，清空后恢复自动标题。 |
| 分组和颜色 | 在[标签编辑器](docs/rename.png)中输入或选择组名，可另选七种颜色标记，留空组名移出分组。**Ctrl+Shift+F6** 按标签顺序[循环切换同名组](docs/managed-tabs.png)，保留原有排列和固定状态。 |
| 固定 | **Ctrl+Alt+P** 把标签移到左侧固定组，再按一次取消。两组内部均可拖动排序。固定标签隐藏关闭按钮，忽略中键关闭，仍可通过菜单或快捷键关闭。 |
| 放大窗格 | **Ctrl+Alt+Z** 放大当前窗格，再按一次恢复原分屏比例。放大时可用 Alt+方向键或 Ctrl+Shift+P 切换窗格，其他会话继续运行。新建分屏时自动还原。 |
| 复制布局 | **Ctrl+Alt+D** 在新标签按原目录、分屏比例和焦点启动独立会话。副本默认不固定。遵循会话恢复规则，不重放命令、进程状态或远程连接。 |
| 使用当前目录 | **Ctrl+Alt+Y** 复制当前窗格的 Windows 目录，或右击标签选择“在当前目录新建标签”。内置远程连接禁用这两项，WSL 使用启动时的 Windows 目录。 |

批量关闭会结束相应会话，确认框默认选“否”。**Ctrl+Alt+H** 可以找回最近 10 个已关闭标签的布局和目录，运行中的命令和未保存内容无法找回。

自定义名称、组名、颜色、固定顺序和窗格放大状态会随会话、命名工作区及撤销关闭一起恢复。旧版记录仍可直接打开。名称会写入本地 TOML，分享工作区前请检查标签名和路径。

## 从终端打开网页和文件

按住 **Ctrl** 并将鼠标移到目标上，确认下划线和状态栏中的地址后单击。HTTP 和 HTTPS 链接交给默认浏览器。驱动器路径和相对路径在内置浏览器中打开，文件不会作为命令执行。相对路径以该窗格此刻的 Windows 工作目录为准。含空格的路径请保留成对引号，例如 `"docs\使用 说明.md"`。识别 `src/main.cpp:42:7` 或 `src\main.cpp(42,7)` 时会在非分页文本中定位并高亮第 42 行。列号不参与跳转，Markdown 会切到源码。

内置远程连接只识别网页。备用屏幕和启用鼠标上报的程序继续接收鼠标操作。普通文本识别每条逻辑行最多处理 8192 个 UTF-16 单元。

## 文件浏览与图片渲染

按 **Ctrl+Shift+B** 或点击工具栏的文件夹图标，从当前本地窗格的工作目录开始浏览。单击文件即可预览，双击或按 Enter 进入文件夹，Backspace 返回上一级。按 **Ctrl+O** 选择文件（内置远程会话和全屏备用屏幕将此键交给前台程序，设置 `ctrl_o_preview = false` 可在其他终端也透传），也可以把文件或文件夹拖到窗口中。**Ctrl+Enter** 在当前浏览目录新建终端标签，Esc 回到原会话。

**目录树和筛选**　**F6** 在列表和以当前目录为根的[目录树](docs/folder-tree.png)之间切换。用 ↑ ↓ 选择，← → 折叠或展开，空格切换展开状态，双击或 Enter 进入目录。只读取展开的一层。**Ctrl+Shift+Enter** 在选中目录开终端。右键可复制带双引号的路径。

**Ctrl+T** 切换全部类型、图片、Markdown、文本与日志、源码与配置、仅文件夹。筛选始终保留子目录和正在阅读的预览，Ctrl+P 只搜索可见项目。筛选在切换目录时保留，关闭浏览器或按 Ctrl+F9 清除。

**调整文件列表**　拖动分隔线可以[加宽列表](docs/wide-sidebar.png)，双击恢复自动宽度。按 **F9** 或点击左上角侧栏按钮可以[收起列表阅读](docs/reading.png)，重新展开时仍选中当前文件。[窄窗口](docs/compact-viewer.png)会自动简化工具栏。重新打开浏览器时，默认从当前用户的 `%LOCALAPPDATA%\MyCmd\FileBrowser.toml` [恢复排序、宽度和显隐](docs/restored-sidebar.png)。宽度按与 DPI 无关的像素保存，窗口变窄时自动限制。按 **Ctrl+F9** 恢复名称升序、自动宽度和可见侧栏。在“设置 → 启动与输入”取消“记住文件排序与侧栏布局”后，布局只在本窗口保留，已有记录不会被删除。

**文件右键操作**　右击列表项会先选中它，再显示相应操作。可以复制名称、完整路径、当前目录、原文或图片，也可以打开终端、切换收藏、排序和重置布局。按 **Shift+F10** 或菜单键可对当前选中项操作。

**排序和文件信息**　点击列表上方的排序按钮或按 **Ctrl+S** 打开[排序选择器](docs/file-order.png)，可以按名称、修改时间、大小升序或降序排列。再次打开时自动选中当前排序。文件夹始终在前面。排序保留当前文件、日志页、Markdown 显示方式和图片缩放。侧栏足够宽时显示[文件大小](docs/by-size.png)。按修改时间排序时，当天显示时分，同年其他日期显示月日，其他年份显示年月。鼠标移到文件上，底部显示文件名、大小和本地修改时间。文件发生变化后按 F5 刷新。

**收藏目录**　点击地址栏右侧的星标或按 **Ctrl+D** 收藏当前目录，再按一次取消。按 **Ctrl+G** 或点击“收藏”可搜索并打开目录。从终端的“更多操作”或命令面板也能进入“收藏目录”。选“移除收藏…”可以清理失效路径，只删除收藏记录。最多保留 128 条，写入当前用户的 `%LOCALAPPDATA%\MyCmd\Favorites.toml`，不自动记录浏览历史。收藏记录含本地路径，分享前请检查。

**切换目录**　点击[顶部路径](docs/address.png)或按 **Ctrl+L**，粘贴绝对路径，或输入相对当前目录的路径，如 `docs\说明.md`。可直接打开文件，也可以从列表中选上级目录。带空格的路径允许保留两端的双引号。

| 快捷键 | 文件预览中的操作 |
| --- | --- |
| Alt+← / Alt+→ | 后退或前进，也可使用工具栏箭头和鼠标侧键 |
| Alt+↑ / Backspace | 返回上级目录并选中刚才的文件夹 |
| F5 | 重新读取目录和文件，保留可用的页码和 Markdown 源码模式 |

[查看进入子目录后的导航栏](docs/nested.png)。前进和后退按目录记录，切换同一目录里的文件不会产生新记录。返回时会尝试恢复选中文件、日志页码和 Markdown 显示模式。预览关闭后清空导航记录，图片缩放和滚动位置不保存。

![GitHub 风格的 Markdown 预览](docs/markdown.png)

| 内容 | 使用方式 |
| --- | --- |
| Markdown | 按 F4 切换排版与[源码](docs/source.png)。支持标题、列表、粗体、斜体、删除线、引用、代码块、表格、任务列表和链接样式。 |
| [图片](docs/image.png) | 支持 PNG、JPEG、BMP、GIF、TIFF、ICO 等 Windows WIC 可解码的文件。滚轮以指针位置缩放，加减键以中心缩放，拖动平移。按 1 查看原始像素，双击或按 0 适应窗口。动图或多页文件取首帧。WebP 取决于系统解码器。 |
| [文本和源码](docs/text.png) | 显示行号并自动折行。支持 TXT、日志、配置和源代码，识别 UTF-8、带 BOM 的 UTF-16、GB18030 和系统代码页。 |
| 复制 | Ctrl+C 复制原文或完整图片，默认 Ctrl+Shift+C 复制选中项路径。复制路径和退出浏览器分别跟随“复制文字”和“浏览当前目录”的快捷键设置。按 F5 重新加载。 |

**快速定位**　按 **Ctrl+P** 或点击文件列表上方的放大镜，输入文件名或目录名的一部分，支持用空格分隔多个关键词。按 ↑ / ↓ 选择，Enter 或双击打开。范围限当前目录，列表显示前 200 项，可继续输入缩小范围。

**转到行**　在文本、源码或分页日志中点击“转到行”或按 **Ctrl+J**，输入本页行号，核对内容后按 Enter 跳转。Esc 清除行高亮。大文件仅按本页行号定位，点击终端输出中的全局行号时会提示已分页。

**查找文字**　按 **Ctrl+F** 或点击预览标题旁的放大镜，可按行、段落或表格单元格查找，也可勾选“区分大小写”。Markdown 默认查找排版后的文字，按 F4 切到源码后可查找标记。选择结果后按 F3 / Shift+F3 循环跳转，Esc 清除高亮，再按 Esc 返回终端。结果窗口显示前 200 处，F3 可遍历前 10,000 处。大文件只查找当前页，翻页时清除结果。

查看 Windows 实际截图　[表格定位](docs/found-table.png) · [日志高亮](docs/found-log.png) · [原始尺寸](docs/actual-size.png)

Markdown 使用 MD4C 的 GitHub 方言。独立成段的[本地插图](docs/embedded.png)可在文档中显示，仅加载本机固定磁盘上文档所在目录及其子目录中的相对路径。不会执行 HTML、打开链接或下载外部资源。文档内最多显示 16 幅插图，合计最多 16,777,216 像素。

文件列表、文本解析、图片和 Markdown 插图在后台加载。快速切换文件时只显示最后选中的内容。预览缓存最多保留 16 张、合计 64 MiB 的解码图片，按 F5 可强制刷新。

**大文件翻页**　超过 1 MiB 或换行符达到 30,000 个时，按约 24 KiB 分页查看文本。Ctrl+PgUp / Ctrl+PgDn 或 F7 / F8 切换页面，Ctrl+Home / Ctrl+End 到第一页或最后一页。行号从本页起算，Ctrl+C 仅复制当前页。大 Markdown 文件按源码显示。优先沿行尾分页，超长行会分段。

**[代码高亮](docs/syntax.png)**　C/C++、Python、PowerShell、Shell、JS/TS、JSON、XML、YAML、TOML、INI 等按文件扩展名着色。Markdown 围栏代码块按语言标识着色。高亮基于词法规则，跨页的注释或字符串可能不能连续着色。

目录列表最多显示 20,000 项，超出时按枚举到的前 20,000 项排序，数量旁显示加号。直接打开文件会保留该文件的位置。单张图片文件限 128 MiB，宽高各不超过 16,384 像素，总像素数不超过 33,554,432。文件浏览器读取本机文件，不会列出 SSH 服务器上的文件。终端还可以显示下文介绍的字符缩略图。

```powershell
.\my_cmd.exe --view "D:\Projects\README.md"
.\my_cmd.exe --view "D:\Photos\photo.jpg"
.\my_cmd.exe --here "D:\Projects"
```

在默认 CMD 中还可以输入 `view README.md` 或 `view "D:\Photos\photo.jpg"`，在单独窗口查看文件。

## 在命令行显示图片

在默认 CMD 中执行 `imgcat "D:\Photos\photo.jpg"` 可把图片缩略图直接输出在命令行中，和文字一起滚动。需要查看原始像素时，用 `view "D:\Photos\photo.jpg"` 打开图片预览。在其他本地终端中也能使用以下命令。

```powershell
.\my_cmd.exe --imgcat "D:\Photos\photo.jpg"
```

`imgcat` 使用系统 WIC 读取不超过 32 MiB、总像素数不超过 33,554,432 的图片，输出 ANSI 真彩色上下半块。每个字符单元表示两个色块，最多 160 列、64 行，透明度按黑色底合成。需要可写的控制台。

下图为 Windows 实测的 `imgcat docs\themes.png` 输出。要看清色卡上的文字，可以用 `view docs\themes.png` 打开[原图](docs/themes.png)。

![在 CMD 中用 imgcat 输出 25 套配色的字符缩略图](docs/inline.png)

终端解析器支持 iTerm2 OSC 1337 的单段 `File=inline=1` 子集，接受 PNG、JPEG 和 BMP，整数宽高按字符格限制，不写入磁盘。编码后的序列内容最多 2 MiB，图片最多 4,194,304 像素。部分 Windows ConPTY 版本会过滤此序列，本地 `imgcat` 直接输出 ANSI 颜色，不依赖协议透传。

## 保存和恢复多个窗口

默认每个窗口每 4 秒检查一次自身状态，在关闭整个窗口或收到 Windows 关机通知时再次保存。每个进程单独记录标签顺序、分屏方向和比例、活动标签和窗格、窗口位置及各窗格工作目录。重启电脑后，**第一次无参数打开 My Cmd** 会自动恢复这些窗口。已有 My Cmd 运行时，再次启动会打开新窗口。

| 操作 | 结果 |
| --- | --- |
| Ctrl+Alt+S | 立即保存所有可响应的 My Cmd 窗口 |
| Ctrl+Alt+R | 打开尚未运行的已保存窗口，不重复打开正在使用的窗口 |
| 关闭整个窗口 | 保留窗口记录，下次可以恢复 |
| 关闭单个标签或输入 exit | 移除对应会话。关闭最后一个标签会删除该窗口的记录 |
| `my_cmd.exe --new` | 从新窗口开始，跳过本次自动恢复 |
| `my_cmd.exe --restore` | 主动恢复已保存的窗口 |

每个窗口的记录位于 `%LOCALAPPDATA%\MyCmd\Sessions`，其中含有本地目录名。要关闭默认自动保存与恢复，在 `settings.toml` 中设置 `restore_sessions = false` 后重新启动。关闭自动保存后，手动保存只写入一次。每份快照保留同名 `.bak` 备份，主文件损坏时自动恢复，写入失败时状态栏会提示并在下一轮自动保存时重试。清空记录前请关闭所有 My Cmd，再删除该目录中的窗口 TOML 与 BAK 文件。系统注册与会话记录分别管理。

恢复会重新启动 shell，不恢复进程内存、正在运行的命令、终端输出、密码或未保存的编辑。CMD 和内置 PowerShell 启动项会跟踪本地目录。PowerShell 在提示符出现时同步文件系统位置，WSL 仅记录启动时的 Windows 目录。无法识别的程序和远程会话回退到本地 CMD，需手动重连。目录离线时临时使用可用目录，原路径保留至下次启动重试。磁盘重新接入后也可从“会话与系统集成 → 在新标签重试原目录”打开，原窗格继续运行。交互式 PowerShell 支持 `-NoLogo`、`-NoProfile`、`-NoExit` 的组合，恢复时使用内置启动项。单份记录上限为 2 MiB、128 个标签、256 个窗格，每标签最多 16 个窗格，单次最多额外启动 32 个窗口。

## 命名工作区与撤销关闭

通过“更多操作 → 会话与系统集成”管理多个项目的窗口布局。选择[工作区列表](docs/workspace-list.png)，或在命令面板搜索 `workspace list`，可按名称或路径快速筛选。列表包含配置的默认工作区以及 `%LOCALAPPDATA%\MyCmd\Workspaces` 下的 TOML 文件，显示前 200 个匹配项。选择“浏览其他工作区文件…”或按 Ctrl+Alt+O 可打开其他位置的文件。程序在确认打开时检查工作区格式。

打开工作区会创建新窗口，现有窗口继续运行。工作区文件只在主动保存时更新，可按项目取名或复制到另一台电脑。它包含本地目录路径，分享前请检查。

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+Alt+W | 将当前桌面的 My Cmd 窗口另存为一份 TOML，默认位置为 `%LOCALAPPDATA%\MyCmd\Workspaces` |
| Ctrl+Alt+O | 打开已保存的工作区，按原来的目录、标签、焦点和分屏启动 |
| Ctrl+Alt+T | 恢复本窗口最近关闭的整个标签，最多保留 10 条记录 |
| Ctrl+Alt+H | 按名称和各窗格的本地目录筛选最近关闭的标签，显示窗格数和焦点目录。只移除成功恢复的记录 |

工作区最多包含 32 个窗口、合计 256 个窗格，文件上限 8 MiB。导出前会立即保存各窗口的会话，遇到无响应窗口时取消导出。启动工作区和撤销关闭均使用会话恢复的规则，不重放历史命令。单独关闭的分屏不进入标签历史。最近关闭列表只保存在当前窗口的内存中，关闭窗口后清空。

```powershell
.\my_cmd.exe --export-workspace "D:\Projects\开发.toml"
.\my_cmd.exe --workspace "D:\Projects\开发.toml"
```

命令行导出要求目标文件尚不存在，图形界面可确认覆盖。可在 `settings.toml` 设置 `default_workspace = 'D:\Projects\开发.toml'`。第一次无参数启动时优先恢复上次会话，无可恢复记录时才打开此工作区。相对路径按程序目录解析。使用 `--new` 跳过两种恢复方式。

## 注册和取消 Windows 集成

注册和撤销均使用 Windows 注册表事务。检测到残缺或路径过期时，可在菜单选择“修复系统注册”，或重新执行 `--register`。

将 EXE 放在固定位置，打开 **更多操作 → 会话与系统集成**，选择“注册右键菜单和运行命令”。也可运行以下命令，按需选择其中一条。

```powershell
.\my_cmd.exe --register
.\my_cmd.exe --unregister
```

注册后可以在资源管理器的文件夹、目录空白处和驱动器上选择“在此处打开 My Cmd”，在常见图片、TXT、日志和 Markdown 文件上选择“使用 My Cmd 预览”，也可以按 Win+R 输入 `my_cmd.exe`。Windows 11 上部分菜单位于“显示更多选项”。

注册只写入当前用户的 `HKCU\Software\Classes` 和 `App Paths`，无需管理员权限，不修改默认文件关联、PATH 或开机启动项。移动 EXE 后可重新注册。选择“取消系统注册”将移除带有 My Cmd 归属标记的注册项。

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

## 搜索、选择和导出

按 Ctrl+Shift+F 在当前窗格查找，包括已经滚出屏幕的文本。拖选文字后打开搜索可带入选区。Enter 向上查找，Shift+Enter 向下查找，Alt+C 或 Aa 切换大小写匹配。Esc 退出搜索。结果仍然选中，便于复制。双击选择单词，三击选择一行。

**Ctrl+Alt+A** 复制当前窗格仍保留的全部文字。**Ctrl+Alt+E** 保存为无 BOM 的 UTF-8 文本，打开保存窗口时就确定了导出内容。自动折行会拼回一行，实际换行保留为 CRLF，去除末尾空行。输出不含颜色和控制序列。使用备用屏幕的全屏程序仅导出其当前屏幕。

每次最多复制或导出 33,554,432 个 UTF-16 单元。已清除、被覆盖或超出历史容量的输出无法找回。日志可能包含路径、命令参数和程序回显的敏感信息，分享前请先检查。

## 操作

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+Shift+T / Ctrl+Shift+W | 新建标签 / 关闭当前窗格 |
| Ctrl+Tab / Ctrl+Shift+Tab | 后一个 / 前一个标签 |
| Ctrl+1 至 Ctrl+9 | 直接选择对应标签，标签栏也支持滚轮切换和拖动排序 |
| Ctrl+Shift+空格 | 打开操作菜单 |
| Ctrl+Shift+S | 打开 [SSH / SFTP 连接窗口](docs/connection.png) |
| Ctrl+Shift+K | 配色图库及实时预览 |
| Ctrl+Alt+C / Ctrl+Alt+V | 复制为图片 / 粘贴图片路径 |
| Ctrl+Alt+L | 将多行文字粘贴为单行 |
| Ctrl+Alt+A / Ctrl+Alt+E | 复制全部输出 / 导出 UTF-8 文本 |
| Ctrl+Shift+F | 在当前窗格搜索历史 |
| Alt+方向键 | 切换到相邻窗格 |
| Alt+Shift+方向键 | 调整分屏比例，也可拖动分隔条，双击恢复均分 |
| Ctrl+, / Ctrl+Shift+, | 打开图形设置 / 编辑 settings.toml |
| Ctrl+Shift+J | 打开命令面板 |
| Ctrl+Shift+R | 重新加载设置 |
| F11 | 切换全屏 |
| Ctrl+Shift+D / Ctrl+Shift+E | 向右 / 向下分屏 |
| Ctrl+Shift+P | 循环切换窗格，也可直接点击 |
| Ctrl+Shift+A | 选择当前窗格的可见屏幕 |
| 鼠标左键拖选，Ctrl+Shift+C | 选择并复制 |
| Ctrl+Shift+V / Shift+Insert | 粘贴，包含换行或超过 5120 个 UTF-16 单元时先预览确认 |
| 右击终端 | 默认有选区时复制，其他情况粘贴。可在“启动与输入”中改为打开菜单 |
| Shift+右击 / Shift+F10 / 菜单键 | 打开终端菜单，可复制选区或当前行、粘贴为单行、搜索输出和调整分屏 |
| Ctrl+Shift+Home / End | 跳到保留历史开头或最新输出。回看历史时也可以点击状态栏[“回到最新输出”](docs/history-start.png) |
| 滚轮 / Shift+PageUp、PageDown | 浏览滚动历史。鼠标滚轮操作指针下的窗格，键盘焦点保持原处 |
| Ctrl+滚轮 / Ctrl 加减号 / Ctrl+0 | 缩放 / 恢复字号 |
| 按住 Shift 拖选或滚动 | 临时接管启用鼠标上报的终端程序 |

## 配置

按 **Ctrl+,** 打开设置。`right_click_menu` 默认关闭，开启后普通右键也会显示菜单。前台程序启用鼠标上报时，普通右键仍交给它，按住 Shift 可使用本地菜单。`remember_browser_layout` 默认开启，布局文件只保存界面状态，不写入文件名或浏览路径。

[外观](docs/preferences.png)、[启动与输入](docs/settings-startup.png)、[快捷键](docs/settings-keys.png)和配置迁移各有独立页面。各页共用一份草稿，切换页面保留修改。点“保存设置”只写入改动的字段并立即重载当前窗口。其他窗口可手动重载。点“取消”或按 Esc 放弃整份草稿。

| 页面 | 可以做什么 |
| --- | --- |
| [配置迁移](docs/settings-transfer.png) | 导出已保存的 TOML，保留注释和连接配置。导入先校验并显示命令摘要，确认后放弃未保存的编辑，在程序目录保留一份 `settings.toml.bak`，可点击“恢复备份”。只导入可信配置，默认命令会影响新会话。相对路径按程序目录解析。导出前请检查主机名、命令和路径。 |
| 外观 | 在 25 套配色和 `settings.toml` 自定义颜色之间切换。调整字体、字号、行高、内边距、光标和彩色表情，查看[终端草稿](docs/settings-preview.png)和[浅色外观](docs/settings-light.png)。空间充足时底部显示 16 色 ANSI 色条。预览不会创建进程。“恢复默认外观”只重置此页。 |
| 启动与输入 | 选择或输入默认命令，留空启动内置 CMD。浏览或清空默认工作区，设置会话恢复、目录继承、历史行数、自动复制、右键菜单、文件布局记忆和 Ctrl+V、Ctrl+O 的行为。 |
| 快捷键 | 按命令名、分类、英文标识或组合键搜索，例如 `窗格 ctrl+alt`。用 ↑ / ↓ 选择，Page Up / Down 翻页，Enter 转到字母编辑框。支持禁用、恢复单项或重置全部。 |

`line_height` 默认 132，范围 100 到 200，表示字号的百分比。实际行高至少容纳字体本身。每个窗格的内边距 `padding` 默认 13，范围 0 到 40，按 Windows 显示比例缩放。预览中若提示字体不可用，终端将使用 Consolas。

勾选“新标签跟随当前本地目录”或设置 `inherit_directory = true` 后，按 Ctrl+Shift+T、点击加号或从菜单启动本地终端时会使用当前窗格的 Windows 目录。默认关闭。内置远程连接不传递目录，WSL 和无法跟踪工作目录的程序使用启动目录。恢复工作区、复制布局和从文件浏览器新建标签仍使用各自指定的路径。

光标默认是常亮竖线。可把 `cursor_shape` 设为 `'bar'`、`'block'` 或 `'underline'`，启用 `cursor_blink` 后使用 Windows 的闪烁间隔。前台程序可以通过控制序列指定光标样式。彩色表情由 DirectWrite 和已安装的字体提供，可用 `color_emoji = false` 关闭彩色绘制。

**Ctrl+Shift+J** 打开[命令面板](docs/commands.png)。输入中文名称、分类、快捷键或英文标识（如 `new_tab`、`workspace`、`ssh`）筛选。用空格组合条件，例如 `复制 目录` 或 `窗格 ctrl+alt`。按 ↑ / ↓ 选择，Page Up / Page Down 翻页，Enter 执行，Esc 取消。面板隐藏当前不可用的操作。命令、窗格、关闭历史和预览中的查找窗口随终端配色变化。正文查找仍按连续文字匹配，保留空格。

可修改 **31 项快捷键**，其中 Ctrl+Shift 组有 14 项，Ctrl+Alt 组有 17 项。两组可使用同一字母。在图形设置中选择同组已占用的字母会交换两项绑定。原来未绑定时，另一项将改为未绑定。命令面板、菜单和工具栏提示会同步更新。

[配置模板](settings.toml) 列出了全部 `key_` 字段和默认字母。在 TOML 的第一个表之前修改，同组字母必须唯一，空字符串表示取消绑定。例如把命令面板改为 Ctrl+Shift+P，把切换窗格改为 Ctrl+Shift+J，另将放大窗格设为 Ctrl+Alt+B。

```toml
key_palette = 'P'
key_next_pane = 'J'
key_zoom_pane = 'B'
```

按 **Ctrl+Shift+,** 可在 EXE 同目录创建并编辑 [settings.toml](settings.toml)，已有文件会原样打开。创建配置时所在目录需要可写。保存后按 `Ctrl+Shift+R`。主题、字体、光标、复制设置和历史容量会更新当前窗口的所有窗格，默认命令在新窗格生效。每个窗格的 `scrollback` 可设为 0 至 20,000 行，调小后会立即移除较早的历史，调大无法恢复已移除的内容。设置 `copy_on_select = true` 后选中文字会自动复制。配置中的 shell 可以启动程序，仅使用可信配置。优先使用等宽字体，找不到指定字体时回退到 Consolas。

## 构建与验证

[GitHub Actions](.github/workflows/windows.yml) 在 Windows Server 2022 上使用 MSVC 和 CMake 构建 x64 Release。推送 main、提交 PR、推送版本标签或手动触发均可启动。终端和 GUI 使用 C++20。MD4C 0.5.2、toml++ 3.4.0 和 PuTTY 0.85 客户端源码已纳入 [third_party](third_party/README.md)，检出后构建应用无需联网下载依赖。PuTTY 使用上游 C 代码，三个工具共用 SSH 引擎。静态链接这三套依赖和 MSVC 运行库，保留对 Windows 系统 DLL 的调用。

两台 Windows 运行器都会检查原生右键菜单、批量关闭与恢复、跨进程浏览布局、历史跳转、设置分页、预览像素、取消草稿、快捷键交换、目录继承和重启后的配色。CI 还验证双进程与分屏恢复、工作目录、注册和取消注册、Markdown 与图片预览，并执行终端核心测试。随后启动真实 Win32 窗口和 ConPTY 测试标签、分屏、搜索、中文输入输出与剪贴板，并上传窗口截图到 `win32-previews`。打包检查只允许一个 EXE 和预期的系统 DLL。随后在单独目录中重命名程序，检查内置客户端和许可证，并通过 127.0.0.1 临时服务验证主机指纹、交互式 SSH、PTY 尺寸、SFTP 连接对话框以及文件往返一致性。测试阶段会下载 AsyncSSH，Python 和 AsyncSSH 均不参与产品构建和运行。

Windows Server 2022 编译的同一份 `my_cmd.exe` 还会在 Server 2025 上运行，复测核心、ConPTY、中文剪贴板、预览和工作区。双窗口压力测试会交替创建横向和纵向分屏，核对每轮输出末行、原有 shell 环境变量及退出后的线程、句柄、GDI 对象计数。常规运行在 2022 上持续约 15 秒，在 2025 上持续约 60 秒。在 [Actions](https://github.com/ht9-team/my_cmd/actions/workflows/windows.yml) 选 Run workflow，可将 2025 的测试时长设为 1 至 120 分钟。手动运行只做验证。

**已知限制**　Windows Server 2022 的 CI 镜像上，单独创建并关闭空 ConPTY 后，[每次仍多出一个句柄](https://github.com/ht9-team/my_cmd/actions/runs/52746089097)。Server 2025 的同一对照测试未观察到增长。2022 的测试会记录原始计数，仅当两批各 12 次空 ConPTY 调用都恰好多出 12 个句柄时，才单列这部分系统开销并发出警告。2025 直接检查原始计数。频繁开关大量标签时，可保存会话、退出窗口并重新打开以释放进程资源。

发布时先等待 main 上的 Windows、兼容性和 Linux 测试全部通过。CI 比对两个 Windows 任务使用的原版 EXE，并为四份程序生成 SHA-256 清单。版本标签只会发布本仓库同一提交在 main 推送时验证过的文件，发布前会复核版本号、提交和全部校验值。若产物已过期，需重新运行对应的 main 推送任务。Linux x64 附件通过 musl-gcc 静态编译同一份 PuTTY 客户端代码，只提供命令行远程工具。可以执行以下命令。

```sh
chmod +x my_cmd-linux-x64-musl
./my_cmd-linux-x64-musl --help
./my_cmd-linux-x64-musl --ssh -P 2222 dev@example.org
./my_cmd-linux-x64-musl --sftp dev@example.org
```

## 兼容范围

支持常用 VT/ANSI 控制序列、16/256 色与真彩色、备用屏幕、括号粘贴、焦点和常用鼠标上报。支持 DEC 线框字符、制表位、重复字符、斜体、上划线、独立下划线颜色及单线、双线、波浪线、点线和虚线。具体效果也取决于 ConPTY 和前台程序传递的序列。图片协议限于上述单段 OSC 1337 子集，暂不支持 Kitty 和 Sixel。

普通屏幕和历史按软换行重排，备用屏幕的布局由前台程序负责。常见肤色、国旗、键帽和零宽连接符组合表情按整个字形处理，每组最多 64 个 UTF-16 单元。复杂字形的宽度可能与前台程序不同。中文输入使用系统预编辑，候选位置跟随活动窗格的光标。CI 通过合成 Win32 消息检查已提交的文字，真实输入法候选框、字体回退及多显示器 DPI 仍需在桌面环境检查。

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

每个远程会话都在独立进程中运行同一个 EXE，系统的 cmd.exe 负责提供控制台。程序无需释放临时工具文件。配置模板及三个依赖的许可都在 EXE 的资源中，`--licenses` 可输出完整许可。

## 交互设计参考

- [Windows Terminal 搜索](https://learn.microsoft.com/windows/terminal/search) 的窗格内查找、查找方向和大小写切换。
- [Windows Terminal 分屏](https://learn.microsoft.com/windows/terminal/panes) 的焦点移动和键盘调节比例。
- [Windows Terminal 交互设置](https://learn.microsoft.com/windows/terminal/customize-settings/interaction) 的选中复制、长文本与多行粘贴提醒。
- [PuTTY 官方手册](https://www.chiark.greenend.org.uk/~sgtatham/putty/0.85/htmldoc/) 的主机指纹、PPK 及文件传输操作。
