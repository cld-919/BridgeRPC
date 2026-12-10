# 同步 RPC 客户端

`RpcChannel` 实现 Protobuf 的通用 Channel 接口。调用 `EchoService::Stub::Echo` 时，Stub 把方法描述符、请求和响应传给 Channel。Channel 从描述符中获取服务全名和方法名，序列化请求，使用固定 IPv4 地址或服务发现解析出的端点建立连接。每次调用建立一条 TCP 连接，收到完整响应并解码后关闭连接。

发送循环处理短写和 `EINTR`。接收时先读取并验证四字节长度，再检查类型并按声明长度读齐载荷。连接错误、提前断开、帧错误和解析错误会通过 `RpcController` 返回。只有成功解码才更新调用方的响应对象。[Linux send](https://man7.org/linux/man-pages/man2/send.2.html) · [Linux recv](https://man7.org/linux/man-pages/man2/recv.2.html)

传入非空完成回调时，Channel 在调用线程中执行一次回调，然后返回。回调执行时，响应或控制器错误已就绪。每次调用使用独立的 Controller，或者在上一次调用结束后用 `Reset()` 清除状态再复用。[Protobuf Service 和 RpcChannel 接口](https://protobuf.dev/reference/cpp/api-docs/google.protobuf.service/)

## 构建与运行

Linux 或 WSL 可直接构建 TCP 客户端。构建 muduo 服务端须启用 `BRIDGERPC_ENABLE_MUDUO=ON`，依赖和配置命令见 [网络与分帧说明](network.md)。

在第一个终端启动服务端，默认监听回环地址 `127.0.0.1`。下例显式指定端口。

```bash
./build/bin/rpc_echo_server 19306
```

在第二个终端调用相同地址和端口。

```bash
./build/bin/rpc_echo_client --timeout-ms 1200 127.0.0.1 19306 'hello BridgeRPC'
```

成功时客户端打印 `Echo response: hello BridgeRPC`。调用失败时打印 Controller 的错误文本，并以退出码 1 结束。用 Ctrl+C 停止服务端。

## 在 C++ 中调用

```cpp
bridgerpc::RpcChannel channel("127.0.0.1", 19306);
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

每次同步调用连接一个数字 IPv4 端点，读取一个响应帧。可以直接指定端点，也可以用带截止时间的解析器按服务名查址。找不到实例或查询失败时，控制器记录 `Resolve service:` 错误。[ZooKeeper 使用说明](zookeeper.md)

## 调用超时

默认时间预算为 3000 ms。命令行可在地址或 `--zk` 前加 `--timeout-ms N`。C++ 调用通过 `controller.SetTimeout(std::chrono::milliseconds(1200))` 设置，允许范围为 1 至 `INT_MAX` 毫秒。设置失败时原数值继续有效。`Reset()` 清除失败状态并恢复默认预算。

从进入 Channel 开始用单调时钟计算同一个绝对截止时间。ZooKeeper 发现、TCP 建连、短写和分段读取共用该时间。套接字使用非阻塞模式，`poll` 每次只等待剩余时间。连接就绪后通过 `SO_ERROR` 确认结果。[Linux poll](https://man7.org/linux/man-pages/man2/poll.2.html) · [Linux connect](https://man7.org/linux/man-pages/man2/connect.2.html)

超时后 `Failed()` 和 `TimedOut()` 均为真，`ErrorText()` 标明发生阶段。Channel 释放本次连接，业务响应保持原值。如提供完成回调，返回前仍按原约定调用一次。服务端可能已开始执行请求，超时后重试需由调用方判断业务幂等性。

内置的 ZooKeeper 解析器按截止时间停止等待。自定义解析器可使用 `DeadlineEndpointResolver` 并遵守传入的截止时间。接受单参数的旧解析器仍可使用；它返回后 Channel 才能检测是否已超时。线程调度、库对象析构和用户回调的耗时可能出现在应用观察到的调用或进程退出时间中。

## 验证

`rpc_timeout` 用 Linux 回环和本地套接字验证建连等待、写端满缓冲、静默对端，以及查址后分段响应共享同一预算。

`rpc_channel` 通过实际 TCP 发送 32 KiB 的含 NUL 字节载荷，并校验回调时机、远端错误码、控制器重置和接收半帧时的 EOF。`rpc_echo_cli` 用独立的 Echo 服务端与客户端进程验证上面的启动命令和回显。配置并构建 muduo 后可用 `cmake -E chdir build ctest --output-on-failure -R '^rpc_echo_cli
` 运行。
