# 源码来源

本目录收录 Windows 终端和 Linux 命令行附件使用的源码、头文件、构建脚本与许可证。检出仓库后，CMake 从本目录编译依赖。无需子模块、预编译库或网络下载。

| 组件 | 上游源码包与版本 | 归档 SHA-256 | 许可 |
| --- | --- | --- | --- |
| MD4C | [0.5.2](https://codeload.github.com/mity/md4c/tar.gz/refs/tags/release-0.5.2) | `55d0111d48fb11883aaee91465e642b8b640775a4d6993c2d0e7a8092758ef21` | [MIT](md4c/LICENSE.md) |
| toml++ | [v3.4.0](https://codeload.github.com/marzer/tomlplusplus/tar.gz/refs/tags/v3.4.0) | `8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155` | [MIT](tomlplusplus/LICENSE) |
| PuTTY | [0.85](https://the.earth.li/~sgtatham/putty/0.85/putty-0.85.tar.gz) | `13fd4db2936d03b73812a7bcc2a658e4dd29cc776a56c3670a7fc6f1a0ee8af8` | [MIT](putty/LICENCE) |

哈希针对完整的上游归档。首次导入提交保留所选文件的原始字节，后续适配可通过 Git 历史单独复核。升级时核对官方归档和许可证，更新客户端文件，检查接口变化，在 Windows CI 上运行单文件测试。

## PuTTY 集成

Windows 源码的导入基线为 [f990919](https://github.com/ht9-team/my_cmd/commit/f990919)，Linux 附件在 [7bf65cd](https://github.com/ht9-team/my_cmd/commit/7bf65cd) 补齐 Unix 源码。保留上游 CMake 对编译器和平台的检测及 Release 断言。顶层、windows、unix 和 ssh 下的 CMakeLists.txt 选取客户端源文件，cmake/setup.cmake 在子项目目录定位文件。

- mycmd.c 和 mycmd.h 提供单次调用入口，分派 Plink、PSCP、PSFTP 的参数类型和文件传输回调。三个前端共用一个 SSH 引擎。每个会话启动同一 EXE 的新进程，以隔离上游全局状态和 exit 调用。
- windows/utils/cmdline_arg.c 从工具选项开始解析宽字符参数。windows/plink.c 和 windows/handle-io.c 在终端内适配 UTF-8、VT 输入与 PTY 尺寸更新。
- 登录、主机密钥验证和协议实现沿用上游。请保留两个许可证资源及入口 `--licenses`。

Linux 命令行附件从同一份 PuTTY 0.85 归档补入 unix、charset 及配套的 CMake 文件。Unix 入口共用客户端分派和协议实现，不依赖 GTK 或动态 GSSAPI。UPX 是打包工具，CI 核验工具归档后用于生成可选压缩版，未作为产品依赖纳入仓库。

## Markdown 解析

从官方 MD4C 0.5.2 归档提取 md4c.c、md4c.h 和 LICENSE.md。唯一的本地补丁在 `md_analyze_marks`，用上游已有的 `_T("*_~")` 宏为自动链接扫描提供与 UTF-16 匹配的字符类型。MSVC 将此处原先的 C4133 指针类型警告视为编译错误。

使用 UTF-16 模式编译为静态库，按 GitHub 方言解析事件。排版和绘制由 C++ 与 DirectWrite 完成。未嵌入网页、脚本引擎或 HTML 渲染器。
