# BodyOS SDK

The BodyOS software development kit (SDK) for developers: on B-core Pi 1 (CM5 compute box), use `bodyos-daemon` to read exoskeleton sensor data, send control requests, and integrate third-party sensors and external devices.

Chinese version: [README.zh.md](./README.zh.md)

## Repository contents

| Path | Description |
| --- | --- |
| `include/bodyos/` | Public C++ headers: `app/`, `common/`, `ipc/`, `az/az_driver_config.hpp` |
| `examples/cpp/` | Five official C++ examples, a standalone `CMakeLists.txt`, and the `find_package_smoke` minimal integration check |
| `examples/python/` | Five official Python examples |
| `packaging/` | SDK install, upgrade and dependency-check scripts (also shipped inside the SDK package) |
| `NEWS` | Release notes |

Runtime components (`bodyos-daemon`, static libraries `lib/*.a`, CMake package files, Python SDK, systemd units and hardware profiles) are distributed as prebuilt SDK packages via [GitHub Releases](../../releases); no binaries are committed to this repository. The internal implementation of the daemon and drivers is not open source. `include/bodyos/common/version.h` is generated at build time and shipped with the SDK package, not stored here.

## Quick start

1. Download `bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz` and its `.sha256` file from [Releases](../../releases), then verify:

   ```sh
   sha256sum -c bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz.sha256
   ```

2. Install on the device (defaults to `/opt/bodyos/`, `current` points to the active version):

   ```sh
   tar xzf bodyos-sdk-vX.Y.Z-0x<adler32>.tar.gz
   cd bodyos-sdk-X.Y.Z
   sudo ./bodyos_sdk_install.sh
   ```

   Upgrade, rollback and uninstall are covered in the [SDK Deployment Guide](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Packaging.en.md).

3. Build the C++ examples (requires an installed SDK):

   ```sh
   sudo apt install cmake g++ pkg-config zlib1g-dev libsystemd-dev
   cmake -S examples/cpp -B build-examples -DCMAKE_PREFIX_PATH=/opt/bodyos/current
   cmake --build build-examples -j
   ```

   Minimal integration check: `cd examples/cpp/find_package_smoke && bash verify.sh` (requires `bodyos-daemon` to be running).

4. Run a Python example (requires an installed SDK, a running `bodyos-daemon`, and access to the sockets under `/run/bodyos/`):

   ```sh
   python3 examples/python/sensor_read_record.py -t 10 -i 100
   ```

## Documentation

Full bilingual documentation: <https://ascentiz.github.io/bodyos-docs/> (source: [ascentiz/bodyos-docs](https://github.com/ascentiz/bodyos-docs)).

- [SDK Developer Guide](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/README.en.md)
- [C++ API Reference](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/C++_API_Reference.en.md)
- [Python API Reference](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Python_API_Reference.en.md)
- [Examples Guide](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Examples_Guide.en.md)
- [Tools Guide](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Tools_Guide.en.md)
- [SDK Deployment Guide](https://github.com/ascentiz/bodyos-docs/blob/main/docs/api/Packaging.en.md)

## License

Use and redistribution of the BodyOS SDK are governed by the SDK license agreement; third-party notices are provided in the SDK package.
