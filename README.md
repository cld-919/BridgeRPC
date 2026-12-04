# BridgeRPC

基于 C++、muduo、Protobuf 和 ZooKeeper 的分布式 RPC 通信框架。

## 当前进度

已实现 TCP 分帧和 RpcProvider。服务端根据请求中的 Protobuf 服务全名与方法名分发调用。muduo 回环示例把两条 Echo 请求交给已注册的服务，验证响应顺序和二进制载荷。Linux CI 验证 Debug 和 Release。
下一阶段接入固定地址的同步 RpcChannel 和 RpcController，随后接入 ZooKeeper 注册发现。

验证结果以 [Actions 运行记录](https://github.com/cld-919/BridgeRPC/actions) 和 [每日总结](docs/daily/) 为准。

## 构建与运行

依赖：支持 C++17 的编译器、CMake 3.16 及以上版本、匹配的 Protobuf 编译器和 C++ 开发库。
Ubuntu / Debian 环境所需的 Protobuf 软件包为 `protobuf-compiler`、`libprotobuf-dev`；
Linux CI 会自动安装它们。用户环境按需自行准备。

以下命令在 Linux 或 WSL 终端中运行：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
./build/bin/bridgerpc_bootstrap
./build/bin/protobuf_roundtrip
cmake -E chdir build ctest --output-on-failure
```

Protobuf 示例预期包含：

```text
Service: bridgerpc.example.EchoService
Method: Echo
Request payload: hello BridgeRPC
Response payload: hello BridgeRPC
```

构建产物保存在 `build/`，生成的 Protobuf C++ 文件位于 `build/proto/`。
编译命令数据库位于 `build/compile_commands.json`，可供 VSCode 的 C++ 工具读取。
使用 `-DBUILD_TESTING=OFF` 可关闭测试目标。

### muduo TCP 示例

在 Linux 或 WSL 中准备 muduo 后，用 `-DBRIDGERPC_ENABLE_MUDUO=ON` 构建 `muduo_loopback`。
示例监听本机 `127.0.0.1:39303`，两次 Echo 完成后自动退出。第一个参数可指定其他端口。
构建步骤、帧格式和验证方法见 [网络与分帧说明](docs/network.md)。服务注册和调用过程见 [RpcProvider 说明](docs/provider.md)。

## 目录

```text
.
├── CMakeLists.txt
├── proto/
│   ├── CMakeLists.txt
│   ├── echo.proto
│   └── rpc_envelope.proto
├── include/bridgerpc/
│   ├── protocol/frame_codec.h
│   └── server/                 # RpcProvider 与 muduo 适配器接口
├── src/
│   ├── protocol/frame_codec.cc
│   └── server/                 # 注册、分发与 TCP 收发
├── cmake/FindMuduo.cmake
├── examples/
│   ├── CMakeLists.txt
│   ├── bootstrap/main.cc
│   ├── protobuf/roundtrip.cc
│   └── muduo/loopback.cc
├── tests/
│   ├── CMakeLists.txt
│   ├── protobuf_contract_test.cc
│   ├── frame_codec_test.cc
│   └── rpc_provider_test.cc
├── docs/
│   ├── architecture.md
│   ├── protobuf.md
│   ├── network.md
│   ├── provider.md
│   ├── roadmap.md
│   └── daily/
└── .github/workflows/build.yml
```

## 开发计划

- [架构与模块规划](docs/architecture.md)
- [Protobuf 接口与构建说明](docs/protobuf.md)
- [TCP 帧格式与 muduo 回环示例](docs/network.md)
- [RpcProvider 服务注册与方法分发](docs/provider.md)
- [十阶段开发清单](docs/roadmap.md)
- [每日上传总结](docs/daily/)

## 参考

架构与学习参考：[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
本仓库按阶段编写实现、补充测试和改进，完成范围见每日记录。
