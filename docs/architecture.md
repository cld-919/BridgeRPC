# BridgeRPC 架构规划

当前已实现工程骨架、Protobuf 消息、TCP 分帧和 muduo 回环示例。回环示例固定处理 Echo，通用的服务注册、方法分发、客户端、注册发现和调用超时仍在规划中。已实现的网络部分见 [网络与分帧说明](network.md)。

## 计划中的调用链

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
    Channel->>ZK: 查询服务实例地址
    ZK-->>Channel: 返回地址
    Channel->>Provider: 发送分帧请求
    Provider->>Service: 按服务和方法分发
    Service-->>Provider: 填充响应
    Provider-->>Channel: 发送分帧响应
    Channel-->>App: 解析结果或报告错误
```

## 模块边界

| 模块 | 计划职责 |
| --- | --- |
| Application / Config | 初始化配置，管理启动参数及服务地址 |
| Protocol / Codec | 定义请求响应格式，处理半帧、多帧和长度校验 |
| RpcProvider | 注册业务服务，将网络请求分发至具体方法 |
| RpcChannel | 封装服务寻址、请求发送和响应解析 |
| RpcController | 记录调用错误及超时状态 |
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
