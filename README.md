# BridgeRPC

以 Echo 服务为示例的 C++17 RPC 学习项目，使用 muduo、Protobuf 和 ZooKeeper，面向 Linux 与 WSL。

客户端可通过固定 IPv4 地址或 ZooKeeper 服务发现执行同步调用。服务端按 Protobuf 描述符分发请求，支持 TCP 分帧、结构化错误和注册会话恢复。默认调用预算为 3000 ms，可逐次设置，覆盖内置服务发现与 TCP 收发。 [架构与设计边界](docs/architecture.md) · [十天交付总览](docs/roadmap.md)

## 最小构建

在 Linux 或 WSL 的仓库根目录运行。需要 C++17 编译器、CMake 3.16 或更新版本，以及匹配的 `protoc` 和 Protobuf C++ 开发库。Ubuntu 24.04 对应的软件包为 `protobuf-compiler`、`libprotobuf-dev`。

```bash
cmake -S . -B build/basic -DCMAKE_BUILD_TYPE=Debug
cmake --build build/basic --parallel 2
./build/basic/bin/bridgerpc_bootstrap
./build/basic/bin/protobuf_roundtrip
cmake -E chdir build/basic ctest --output-on-failure
```

最小程序打印 `BridgeRPC 0.1.0`。Protobuf 示例打印服务名 `bridgerpc.example.EchoService`、方法名 `Echo` 以及相同的请求和响应载荷。可让 VSCode C++ 扩展读取 `build/basic/compile_commands.json`。开启 muduo 后使用 `build/compile_commands.json`。

## 固定地址 Echo

先准备 muduo，并按网络说明配置和构建 `build/`，启用 `-DBRIDGERPC_ENABLE_MUDUO=ON`。 [网络构建步骤](docs/network.md#构建与运行)

在第一个终端启动服务端，监听 `127.0.0.1:19306`。

```bash
./build/bin/rpc_echo_server 19306
```

在第二个终端调用。成功时打印 `Echo response: hello BridgeRPC`。用 Ctrl+C 结束服务端。

```bash
./build/bin/rpc_echo_client --timeout-ms 1200 127.0.0.1 19306 'hello BridgeRPC'
```

也可运行 `cmake -E chdir build ctest --output-on-failure -R '^rpc_echo_cli$'` 自动启动服务端并核对同一条命令。执行测试前释放回环端口 19306。 [客户端接口与错误状态](docs/client.md)

## 服务发现与压测

- 在完整构建中同时开启 `-DBRIDGERPC_ENABLE_MUDUO=ON` 和 `-DBRIDGERPC_ENABLE_ZOOKEEPER=ON`。服务端和客户端的 `--zk` 参数使用同一个已运行的 ZooKeeper 地址。 [依赖、启动命令和会话行为](docs/zookeeper.md)
- 在 muduo 构建中加上 `-DBRIDGERPC_BUILD_BENCHMARKS=ON` 可运行并发 Echo 验证。Release CI 记录回环吞吐量和延迟，运行环境、每组样本和测量边界见对应记录。 [压测复跑方法](docs/benchmark.md) · [12 月 9 日实测](docs/daily/2026-12-09.md)

## 目录

```text
.
├── CMakeLists.txt
├── proto/
│   ├── CMakeLists.txt
│   ├── echo.proto
│   └── rpc_envelope.proto
├── include/bridgerpc/
│   ├── client/rpc_channel.h
│   ├── discovery/              # 实例地址与 ZooKeeper 接口
│   ├── protocol/frame_codec.h
│   ├── rpc_controller.h
│   ├── rpc_deadline.h
│   └── server/                 # RpcProvider 与 muduo 适配器接口
├── src/
│   ├── client/                  # 同步调用和 TCP 等待
│   ├── discovery/zookeeper_registry.cc
│   ├── protocol/frame_codec.cc
│   ├── rpc_controller.cc
│   └── server/                 # 注册、分发与 TCP 收发
├── cmake/                       # muduo、ZooKeeper 开发库查找
├── examples/
│   ├── CMakeLists.txt
│   ├── bootstrap/main.cc
│   ├── echo/                   # 独立的 Echo 客户端与服务端
│   ├── protobuf/roundtrip.cc
│   └── muduo/loopback.cc
├── benchmarks/                 # 多客户端 Echo 验证和回环压测
├── tests/
│   ├── CMakeLists.txt
│   ├── protobuf_contract_test.cc
│   ├── frame_codec_test.cc
│   ├── rpc_provider_test.cc
│   ├── rpc_channel_test.cc
│   ├── rpc_protocol_test.cc
│   ├── rpc_timeout_test.cc
│   ├── zookeeper_registry_test.cc
│   ├── run_fixed_echo.sh
│   └── run_zookeeper_ci.sh
├── docs/
│   ├── architecture.md
│   ├── protobuf.md
│   ├── network.md
│   ├── provider.md
│   ├── client.md
│   ├── zookeeper.md
│   ├── benchmark.md
│   ├── roadmap.md
│   └── daily/
└── .github/workflows/build.yml
```

## 开发记录

- [十天交付总览与剩余工作](docs/roadmap.md)
- [网络分帧与错误码](docs/network.md) · [Protobuf 接口](docs/protobuf.md) · [RpcProvider 服务分发](docs/provider.md)
- [Linux CI 运行记录](https://github.com/cld-919/BridgeRPC/actions) · [每日总结](docs/daily/)

## 参考

BridgeRPC 沿用参考项目的 RPC 学习路径，按阶段编写实现并验证。对应模块与取舍见架构说明。 [EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC) · [BridgeRPC 架构](docs/architecture.md)
