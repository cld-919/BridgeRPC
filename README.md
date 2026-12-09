# BridgeRPC

基于 C++、muduo、Protobuf 和 ZooKeeper 的分布式 RPC 通信框架。

## 当前进度

Protobuf Stub 可以通过固定地址或 ZooKeeper 服务发现调用独立运行的 Echo 服务。服务端发布临时实例节点，并在会话过期后重新发布。调用方通过 RpcController 读取失败状态和远端错误码。Linux CI 验证 Debug 和 Release。
同步调用默认有 3 秒总预算，可按调用调整。预算覆盖 ZooKeeper 查址、TCP 建连、发送和读取。集成测试覆盖多客户端并发调用。Release CI 记录固定地址 Echo 的回环测试数据，运行方法见 [集成测试与压测](docs/benchmark.md)。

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

### 同步 Echo 调用

开启 `-DBRIDGERPC_ENABLE_MUDUO=ON` 后，分别在两个终端运行以下命令。

```bash
./build/bin/rpc_echo_server 39303
```

```bash
./build/bin/rpc_echo_client --timeout-ms 1200 127.0.0.1 39303 'hello BridgeRPC'
```

客户端成功时打印 `Echo response: hello BridgeRPC`。完整构建步骤和错误状态的用法见 [同步客户端说明](docs/client.md)。

### ZooKeeper 服务发现

在 Linux 或 WSL 上启用 `-DBRIDGERPC_ENABLE_ZOOKEEPER=ON`，再用 `--zk` 为两个 Echo 程序指定同一个 ZooKeeper 地址。服务端从已注册的 Protobuf 服务中取得服务全名，客户端按该名称查询实例。构建步骤、运行命令和会话行为见 [ZooKeeper 使用说明](docs/zookeeper.md)。

### muduo TCP 回环示例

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

## 开发计划

- [架构与模块规划](docs/architecture.md)
- [Protobuf 接口与构建说明](docs/protobuf.md)
- [TCP 帧格式与 muduo 回环示例](docs/network.md)
- [RpcProvider 服务注册与方法分发](docs/provider.md)
- [RpcChannel 同步客户端与失败状态](docs/client.md)
- [ZooKeeper 服务注册、发现与会话](docs/zookeeper.md)
- [十阶段开发清单](docs/roadmap.md)
- [每日上传总结](docs/daily/)

## 参考

架构与学习参考：[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
本仓库按阶段编写实现、补充测试和改进，完成范围见每日记录。
