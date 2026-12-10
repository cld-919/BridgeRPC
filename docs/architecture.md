# BridgeRPC 架构与设计边界

## 调用链

Protobuf Stub 把方法描述符、请求、响应和 Controller 交给 `RpcChannel`。固定地址模式使用构造时的数字 IPv4 地址。服务发现模式从描述符取出服务全名，再向 ZooKeeper 查找一个端点。每次调用使用单调时钟的一个截止时间，覆盖内置查址、TCP 建连、写入和读取。

```mermaid
sequenceDiagram
    participant App as 业务调用方
    participant Stub as Protobuf Stub
    participant Channel as RpcChannel
    participant ZK as ZooKeeperRegistry
    participant Server as MuduoRpcServer
    participant Provider as RpcProvider
    participant Service as 业务 Service
    App->>Stub: 发起调用
    Stub->>Channel: CallMethod
    opt 使用 ZooKeeper 寻址
        Channel->>ZK: 按服务全名查址
        ZK-->>Channel: 返回实例端点
    end
    Channel->>Server: 建立 TCP 连接并发送请求帧
    Server->>Provider: 交付解析后的请求
    Provider->>Service: 按描述符调用方法
    Service-->>Provider: 填充响应并执行完成回调
    Provider-->>Server: 返回业务载荷或错误
    Server-->>Channel: 发送响应帧或错误帧
    Channel-->>App: 解析响应或填写 Controller 失败状态
```

## 模块职责

| 模块 | 当前实现 |
| --- | --- |
| 启动参数 | Echo 示例解析端口、固定地址或 `--zk`。客户端接受 `--timeout-ms`。 |
| Protocol / Codec | 请求信封携带服务全名、方法名和业务字节。每帧有四字节大端长度和类型，Protobuf 帧载荷上限为 1 MiB。 |
| MuduoRpcServer | 从连接缓冲区解析完整帧，保留半帧，逐条处理同一缓冲区的多帧，并返回结构化错误。 |
| RpcProvider | 接管已注册服务，按服务全名和 Protobuf 方法描述符同步分发。 |
| RpcChannel / RpcController | 每次调用建一条 TCP 连接。共享一次调用预算，报告本地超时、传输失败和可选远端错误码。 |
| ZooKeeperRegistry | 发布临时实例节点，查找可用端点，并在发布会话过期后重新发布。 |
| 运行诊断 | muduo 记录网络事件，Echo 示例与 ZooKeeper Registry 输出运行信息。压测用 `--quiet` 提高 muduo 的日志阈值。 |

## 设计边界

- 服务方法在 muduo 事件循环中同步执行，必须在返回前结束并回调。默认 Echo 服务端用一个事件循环，耗时的业务方法会阻塞该循环。 [RpcProvider](provider.md)
- 客户端每次请求建连并在响应返回后释放连接。请求顺序依靠单条连接内的串行处理，连接池与多路复用留待后续。 [同步客户端](client.md)
- ZooKeeper 按节点名顺序选择首个有效实例。回环示例使用开放 ACL，当前测试环境与复跑方法见服务发现说明。 [ZooKeeper](zookeeper.md)
- 超时发生后客户端返回，服务端可能继续处理已经开始的请求。调用方负责判断业务幂等性。跨主机部署和压测范围见十天总览。 [交付总览](roadmap.md)

## 学习参考

对照 MPRPC 的配置读取、Provider / Channel 分工、日志线程与 ZooKeeper 客户端。BridgeRPC 的示例通过命令行提供参数，运行诊断使用现有日志接口和标准输出。 [参考 README](https://github.com/EricPengShuai/MPRPC/blob/0bc22d8d8fe9f370aa9a6f46f428de98917c9051/README.md) · [应用初始化](https://github.com/EricPengShuai/MPRPC/blob/0bc22d8d8fe9f370aa9a6f46f428de98917c9051/src/mprpc_app.cc) · [调用端](https://github.com/EricPengShuai/MPRPC/blob/0bc22d8d8fe9f370aa9a6f46f428de98917c9051/src/mprpc_channel.cc) · [服务端](https://github.com/EricPengShuai/MPRPC/blob/0bc22d8d8fe9f370aa9a6f46f428de98917c9051/src/mprpc_provider.cc) · [日志实现](https://github.com/EricPengShuai/MPRPC/blob/0bc22d8d8fe9f370aa9a6f46f428de98917c9051/src/logger.cc)
