# BodyOS SDK

BodyOS 面向开发者提供的软件开发工具包（SDK）：在 B-core Pi 1（CM5 算力盒）上通过 `bodyos-daemon` 获取外骨骼传感器数据、下发控制请求，并集成第三方传感器与外部设备。

English version: [README.en.md](./README.en.md)

## 仓库内容

| 路径 | 内容 |
| --- | --- |
| `include/bodyos/` | 公开 C++ 头文件：`app/`、`common/`、`ipc/`、`az/az_driver_config.hpp` |
| `examples/cpp/` | 5 个 C++ 官方示例、独立 `CMakeLists.txt` 与 `find_package_smoke` 最小接入验证 |
| `examples/python/` | 5 个 Python 官方示例 |
| `packaging/` | SDK 安装、升级、依赖检查脚本（随 SDK 包发布） |
| `NEWS` | 版本发布说明 |

运行时组件（`bodyos-daemon`、静态库 `lib/*.a`、CMake 包配置、Python SDK、systemd 单元与硬件档案等）以预编译 SDK 包的形式通过 [GitHub Releases](../../releases) 分发，不在本仓库提交二进制文件；daemon 与驱动层的内部实现不开源。`include/bodyos/common/version.h` 由构建时生成，随 SDK 包提供，不在本仓库中。

## 快速开始

1. 从 [Releases](../../releases) 下载对应版本的 SDK 包 `bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz` 及对应的 `.sha256` 文件，并校验：

   ```sh
   sha256sum -c bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz.sha256
   ```

2. 在设备上安装（默认部署到 `/opt/bodyos/`，`current` 指向当前版本）：

   ```sh
   tar xzf bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz
   cd bodyos-sdk-X.Y.Z
   sudo ./bodyos_sdk_install.sh
   ```

   升级、回滚与卸载见 [SDK 部署指南](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Packaging.zh.md)。

3. 编译 C++ 示例（需已安装 SDK）：

   ```sh
   sudo apt install cmake g++ pkg-config zlib1g-dev libsystemd-dev
   cmake -S examples/cpp -B build-examples -DCMAKE_PREFIX_PATH=/opt/bodyos/current
   cmake --build build-examples -j
   ```

   最小接入验证：`cd examples/cpp/find_package_smoke && bash verify.sh`（需 `bodyos-daemon` 正在运行）。

4. 运行 Python 示例（需已安装 SDK，且 `bodyos-daemon` 正在运行、当前用户可访问 `/run/bodyos/` 下的 socket）：

   ```sh
   python3 examples/python/sensor_read_record.py -t 10 -i 100
   ```

## 文档

完整中英文文档见文档站：<https://ascentiz.github.io/bodyos-docs/>（源码仓库：[ascentiz/bodyos-docs](https://github.com/ascentiz/bodyos-docs)）。

- [SDK 开发者手册](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/README.zh.md)
- [C++ API 完整参考](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/C++_API_Reference.zh.md)
- [Python API 完整参考](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Python_API_Reference.zh.md)
- [官方示例详解](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Examples_Guide.zh.md)
- [工具指南](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Tools_Guide.zh.md)
- [SDK 部署指南](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Packaging.zh.md)

## 许可

BodyOS SDK 的使用与再分发受 SDK 许可协议约束，第三方组件声明以 SDK 发布包内的说明为准。
