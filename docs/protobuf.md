# Protobuf 消息与构建说明

## 当前接口

`proto/echo.proto` 定义：

- 包名：`bridgerpc.example`。
- `EchoRequest` 与 `EchoResponse`：字段 `payload` 的编号均为 1，类型为 `bytes`。
- `EchoService.Echo`：输入 `EchoRequest`，输出 `EchoResponse`。

载荷采用 `bytes` 以保存任意二进制内容，包括嵌入的 NUL 字节。
字段编号是通信约定的一部分，后续新增字段应使用新的编号，避免改变已有字段的含义。

序列化示例演示 Echo 请求、响应和方法描述信息。TCP 示例用 `proto/rpc_envelope.proto` 定义的 `RpcRequest` 和 `RpcResponse` 携带序列化后的业务消息。错误帧用单独的 `RpcError` 携带 `RpcErrorCode`，成功响应的字段编号照旧。[网络与分帧说明](network.md)

## C++ 代码生成

CMake 通过 `FindProtobuf` 找到 `protoc`、头文件与运行库，
在 `proto/` 的构建目录中生成 `echo.pb.h/.cc` 和 `rpc_envelope.pb.h/.cc`，
再编译为 `bridgerpc_proto` 静态库。示例与测试链接该目标并继承其头文件搜索路径和依赖。

生成文件保存在 `build/proto/`，仓库仅维护 `.proto` 源文件和构建规则。
修改协议后重新构建即可触发生成，无需手动维护生成代码。

参考：
[CMake 3.16 FindProtobuf](https://cmake.org/cmake/help/v3.16/module/FindProtobuf.html)。

## Service / Stub 接口

为沿用参考项目的 `Service`、`RpcChannel` 和 `RpcController` 学习路线，
协议显式开启 `option cc_generic_services = true;`，生成服务类与方法描述信息。

这套 generic services 机制已被 Protobuf 官方标记为弃用；当前项目保留它用于学习
自定义 RPC 的调用与分发流程。后续若迁移，应评估专用代码生成插件，并同步调整框架接口。

参考：
[Protobuf C++ Generated Code Guide — Services](https://protobuf.dev/reference/cpp/cpp-generated/#services)。

## 编译器与运行库

`protoc` 和 C++ 运行库应使用匹配的版本。
CI 从同一 Ubuntu 软件源安装 `protobuf-compiler` 与 `libprotobuf-dev`，
每次构建同时生成并编译代码，并在日志中记录包版本。
不要复用另一个版本环境生成的 `.pb.cc/.pb.h`。

参考：
[Protobuf C++ runtime compatibility](https://protobuf.dev/support/cross-version-runtime-guarantee/#cpp-and-rust-specific-guarantees)。

## 验证

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
./build/bin/protobuf_roundtrip
cmake -E chdir build ctest --output-on-failure
```

契约检查覆盖请求和响应的固定字段编号、二进制载荷、空载荷、截断数据、
不完整长度编码、未知字段兼容和服务描述信息。检查不依赖 `assert`，
因此 Release 构建也会实际执行。
