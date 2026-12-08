# BridgeRPC 架构规划

当前已实现 Protobuf 消息、TCP 分帧、结构化错误、RpcProvider 和同步客户端。客户端可以连接固定 IPv4 地址，也可以按 Protobuf 服务全名从 ZooKeeper 获取实例。每次调用使用单调时钟的一个截止时间，覆盖内置服务查址和 TCP 收发。[RpcProvider 说明](provider.md) · [同步客户端说明](client.md) · [ZooKeeper 使用说明](zookeeper.md)

## 调用链

固定地址模式直接连接指定端点。ZooKeeper 模式在每次调用前解析方法所属的服务名。

```mermaid
sequenceDiagram
    participant App as 业务调用方
    participant Stub as Protobuf Stub
    participant Channel as RpcChannel
    participant ZK as ZooKeeper
    participant Provider as RpcProvider
    participant Service as 业务 Service
    App->>Stub: 发起方法调用
    Stub->>Channel: CallMethod
    opt 配置服务发现后
        Channel->>ZK: 查询服务实例地址
        ZK-->>Channel: 返回地址
    end
    Channel->>Provider: 发送分帧请求
    Provider->>Service: 按服务和方法分发
    Service-->>Provider: 填充响应
    Provider-->>Channel: 发送响应帧或错误帧
    Channel-->>App: 解析结果或报告错误
```

## 模块边界

| 模块 | 计划职责 |
| --- | --- |
| Application / Config | 初始化配置，管理启动参数及服务地址 |
| Protocol / Codec | 定义请求响应格式，处理半帧、多帧和长度校验 |
| RpcProvider | 按服务全名注册，通过 Protobuf 描述符定位并调用业务方法 |
| MuduoRpcServer | 解码请求信封，将它交给 RpcProvider，再发送响应帧 |
| RpcChannel | 选择固定地址或查询服务实例，发送请求帧并读取一条完整响应 |
| RpcController | 配置调用预算，记录超时、错误文本与可选的远端错误码 |
| ZooKeeperRegistry | 发布临时实例节点、查询实例，并在会话过期后重新发布 |
| Logger | 记录运行事件和诊断信息 |

## 第一版范围

第一版采用同步调用，支持固定地址和 ZooKeeper 寻址。
请求和响应都需要明确的消息边界。发生错误时必须能向调用方报告具体状态。
连接池、并发多路复用和自动重试留待基础调用与测试稳定后评估。

## 与参考项目的关系

模块划分与调用流程参考
[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
具体实现按阶段编写，新增能力和已知限制记录在每日总结中。
