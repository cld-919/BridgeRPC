# 固定地址同步 RPC

`RpcChannel` 实现 Protobuf 的通用 Channel 接口。调用 `EchoService::Stub::Echo` 时，Stub 把方法描述符、请求和响应传给 Channel。Channel 从描述符中获取服务全名和方法名，序列化请求，连接构造时指定的 IPv4 地址及端口。每次调用建立一条 TCP 连接，收到完整响应并解码后关闭连接。

发送循环处理短写和 `EINTR`。接收时先读取并验证四字节长度，再检查类型并按声明长度读齐载荷。连接错误、提前断开、帧错误和解析错误会通过 `RpcController` 返回。只有成功解码才更新调用方的响应对象。[Linux send](https://man7.org/linux/man-pages/man2/send.2.html) · [Linux recv](https://man7.org/linux/man-pages/man2/recv.2.html)

传入非空完成回调时，Channel 在调用线程中执行一次回调，然后返回。回调执行时，响应或控制器错误已就绪。每次调用使用独立的 Controller，或者在上一次调用结束后用 `Reset()` 清除状态再复用。[Protobuf Service 和 RpcChannel 接口](https://protobuf.dev/reference/cpp/api-docs/google.protobuf.service/)

## 构建与运行

Linux 或 WSL 可直接构建 TCP 客户端。构建 muduo 服务端须启用 `BRIDGERPC_ENABLE_MUDUO=ON`，依赖和配置命令见 [网络与分帧说明](network.md)。

在第一个终端启动服务端，默认监听回环地址 `127.0.0.1`。下例显式指定端口。

```bash
./build/bin/rpc_echo_server 39303
```

在第二个终端调用相同地址和端口。

```bash
./build/bin/rpc_echo_client 127.0.0.1 39303 'hello BridgeRPC'
```

成功时客户端打印 `Echo response: hello BridgeRPC`。调用失败时打印 Controller 的错误文本，并以退出码 1 结束。用 Ctrl+C 停止服务端。

## 在 C++ 中调用

```cpp
bridgerpc::RpcChannel channel("127.0.0.1", 39303);
bridgerpc::RpcController controller;
bridgerpc::example::EchoService::Stub stub(&channel);
bridgerpc::example::EchoRequest request;
bridgerpc::example::EchoResponse response;
request.set_payload("hello BridgeRPC");

stub.Echo(&controller, &request, &response, nullptr);
if (controller.Failed()) {
    std::cerr << controller.ErrorText() << '\n';
} else {
    std::cout << response.payload() << '\n';
}
```

服务端发来错误帧时，`Failed()` 返回 `true`，`ErrorText()` 包含错误码名称，`RemoteErrorCode()` 返回可直接比较的 `RpcErrorCode`。连接失败、响应损坏或提前断连时，`RemoteErrorCode()` 为空。`Reset()` 会同时清除错误文本和远端码。[错误码表](network.md#错误与断连)

每次同步调用连接一个数字 IPv4 端点，读取一个响应帧。可以直接指定端点，也可以用 `RpcChannel(EndpointResolver)` 在调用前按服务名解析端点。找不到实例或查询失败时，控制器记录 `Resolve service:` 错误。应用层总超时按第 8 阶段安排。[ZooKeeper 使用说明](zookeeper.md)

## 验证

`rpc_channel` 通过实际 TCP 发送 32 KiB 的含 NUL 字节载荷，并校验回调时机、远端错误码、控制器重置和接收半帧时的 EOF。Linux CI 还分别运行两个 Echo 程序，检查固定地址的命令行调用。
