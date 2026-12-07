# RpcProvider 服务注册与方法分发

`RpcProvider` 管理业务服务和调用流程。`MuduoRpcServer` 处理 TCP 连接、分帧及请求和响应信封。回环示例把生成的 Echo 服务实现注册到 Provider，再把 Provider 移交给服务端。

## 从请求到响应

1. 注册时 Provider 接管服务对象，用 Protobuf 描述符的完整服务名做索引。例如 `bridgerpc.example.EchoService`。遇到空对象或重复名称时返回失败，保留已有注册。
2. 服务端从 TCP 缓冲区取出完整请求帧，解析 `RpcRequest`。Provider 按 `service_name` 找服务，再用 `FindMethodByName` 查找 `method_name`。
3. Provider 按方法的 Protobuf 原型创建请求和响应对象，将业务载荷解析成请求对象，再调用 `Service::CallMethod`。回环示例的 `EchoServiceImpl` 复制二进制载荷，最后调用 `done->Run()`。
4. Provider 在服务方法返回后序列化响应。服务端把它包装成 `RpcResponse`，再经 TCP 发回客户端。

## 运行边界

当前版本在一个 muduo 事件循环内同步调用业务方法。注册的业务方法须在返回前完成并调用 `done->Run()`。请求、响应、控制器和回调指针的有效期为该次调用，业务代码不得保存它们供稍后使用。耗时的业务代码会阻塞这个事件循环。后续若引入异步处理，需要一起设计对象生命周期和响应关联。

Provider 的本地结果可区分服务不存在、方法不存在、业务载荷解析失败和业务方法执行失败。对边界完整的请求，网络层把这些结果映射为 `RpcError`，并继续处理连接中的下一帧。遇到无效帧长或错误方向时，网络层关闭连接。[网络错误与断连](network.md#错误与断连)

`ServiceNames()` 提供已注册的完整服务名。开启 ZooKeeper 的示例在开始监听后将这些名字与监听地址一并发布。[ZooKeeper 使用说明](zookeeper.md)

## 验证方式

- `rpc_provider` 测试直接运行 Provider，覆盖重复注册、服务全名和方法查找、类型正确的二进制分发、异常及回调行为。
- `muduo_loopback` 测试通过 TCP 调用已注册的 Echo 服务，验证同一连接的两条响应。运行方法见 [网络与分帧说明](network.md)。

运行机制参考 Protobuf 的 C++ 通用服务接口。[Service 和 RpcController 文档](https://protobuf.dev/reference/cpp/api-docs/google.protobuf.service/)
