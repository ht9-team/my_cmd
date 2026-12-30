# 源码来源

仅收录构建 Windows 客户端使用的源码、头文件、构建脚本与许可证。检出仓库后，CMake 从本目录编译依赖。无需子模块、预编译库或网络下载。

| 组件 | 上游源码包与版本 | 归档 SHA-256 | 许可 |
| --- | --- | --- | --- |
| toml++ | [v3.4.0](https://codeload.github.com/marzer/tomlplusplus/tar.gz/refs/tags/v3.4.0) | `8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155` | [MIT](tomlplusplus/LICENSE) |
| PuTTY | [0.85](https://the.earth.li/~sgtatham/putty/0.85/putty-0.85.tar.gz) | `13fd4db2936d03b73812a7bcc2a658e4dd29cc776a56c3670a7fc6f1a0ee8af8` | [MIT](putty/LICENCE) |

哈希针对完整的上游归档。首次导入提交保留所选文件的原始字节，后续适配可通过 Git 历史单独复核。升级时核对官方归档和许可证，更新客户端文件，检查接口变化，在 Windows CI 上运行单文件测试。
