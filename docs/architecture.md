# BridgeRPC 架构规划

当前已实现 Protobuf 消息、TCP 分帧、结构化错误、RpcProvider 和固定 IPv4 地址的同步客户端。独立进程中的 Protobuf Stub 可以通过 muduo 服务端调用注册的方法。ZooKeeper 注册发现和调用超时将在后续阶段接入。[RpcProvider 说明](provider.md) · [同步客户端说明](client.md)

## 调用链

客户端当前使用构造时指定的 IPv4 地址和端口。图中的 ZooKeeper 寻址是后续接入点。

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
| RpcChannel | 连接固定地址，发送请求帧并读取一条完整响应 |
| RpcController | 记录失败状态、错误文本与可选的远端错误码 |
| ZooKeeper Client | 服务注册、服务发现和会话状态处理 |
| Logger | 记录运行事件和诊断信息 |

## 第一版范围

第一版以同步调用为主，先通过固定地址接通客户端与服务端，再接入服务发现。
请求和响应都需要明确的消息边界。发生错误时必须能向调用方报告具体状态。
连接池、并发多路复用和自动重试留待基础调用与测试稳定后评估。

## 与参考项目的关系

模块划分与调用流程参考
[EricPengShuai/MPRPC](https://github.com/EricPengShuai/MPRPC)。
具体实现按阶段编写，新增能力和已知限制记录在每日总结中。
