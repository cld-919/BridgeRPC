# BridgeRPC

基于 C++、muduo、Protobuf 和 ZooKeeper 的分布式 RPC 通信框架。

## 当前进度

目前处于第 1 阶段：已建立 CMake 工程、最小可运行程序和 Linux 构建工作流。
RPC 调用、Protobuf 协议、muduo 通信及 ZooKeeper 注册发现将在后续阶段逐步实现。
验证结果以 [Actions 运行记录](https://github.com/cld-919/BridgeRPC/actions) 和 [每日总结](docs/daily/) 为准。

## 构建与运行

当前阶段仅依赖支持 C++17 的编译器和 CMake 3.16 及以上版本。
以下命令在 Linux 或 WSL 终端中运行：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
./build/bin/bridgerpc_bootstrap
```

预期输出：

```text
BridgeRPC 0.1.0
Build scaffold is ready. RPC modules are planned next.
```

构建产物保存在 `build/`，不写入源码目录。编译命令数据库位于
`build/compile_commands.json`，后续可供 VSCode 的 C++ 工具读取。

## 目录

```text
.
├── CMakeLists.txt
├── examples/
│   ├── CMakeLists.txt
│   └── bootstrap/main.cc
├── docs/
│   ├── architecture.md
│   ├── roadmap.md
│   └── daily/
└── .github/workflows/build.yml
```

## 开发计划

- [架构与模块规划](docs/architecture.md)
- [十阶段开发清单](docs/roadmap.md)
- [每日上传总结](docs/daily/)

## 参考

架构与学习参考：[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
本仓库按阶段编写实现、补充测试和改进，完成范围见每日记录。
