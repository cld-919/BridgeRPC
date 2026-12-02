# BridgeRPC

基于 C++、muduo、Protobuf 和 ZooKeeper 的分布式 RPC 通信框架。

## 当前进度

工程骨架已完成。本次接入 Protobuf Echo 请求响应、服务定义、C++ 代码自动生成，
并新增序列化示例与消息契约测试。Linux CI 同时验证 Debug 和 Release。
RPC 网络调用、muduo 通信及 ZooKeeper 注册发现将在后续阶段逐步实现。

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

## 目录

```text
.
├── CMakeLists.txt
├── proto/
│   ├── CMakeLists.txt
│   └── echo.proto
├── examples/
│   ├── CMakeLists.txt
│   ├── bootstrap/main.cc
│   └── protobuf/roundtrip.cc
├── tests/
│   ├── CMakeLists.txt
│   └── protobuf_contract_test.cc
├── docs/
│   ├── architecture.md
│   ├── protobuf.md
│   ├── roadmap.md
│   └── daily/
└── .github/workflows/build.yml
```

## 开发计划

- [架构与模块规划](docs/architecture.md)
- [Protobuf 接口与构建说明](docs/protobuf.md)
- [十阶段开发清单](docs/roadmap.md)
- [每日上传总结](docs/daily/)

## 参考

架构与学习参考：[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
本仓库按阶段编写实现、补充测试和改进，完成范围见每日记录。
