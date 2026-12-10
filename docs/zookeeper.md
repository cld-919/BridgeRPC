# ZooKeeper 注册、发现与会话

启用 ZooKeeper 后，Echo 服务端在开始监听后取出 RpcProvider 已注册的服务全名，再发布端点。节点格式为 `/bridgerpc/<服务全名>/<IPv4>:<端口>`。根节点和服务节点持久保存，末尾的地址节点属于发布者会话。同一服务可有多个地址。

客户端按 Protobuf 方法描述符取得服务全名，每次调用前查询该服务的子节点。它按节点名排序，选择首个格式有效、仍由会话持有的地址。查询期间已经消失的节点会跳过。无可用实例或查询失败时，调用方会收到 `Resolve service:` 错误。固定地址模式仍使用原有参数。

## 构建与运行

Linux 或 WSL 需要 ZooKeeper 的多线程 C 客户端开发库。Ubuntu 24.04 对应软件包为 `libzookeeper-mt-dev`；CI 另用 `zookeeper` 包启动独立的回环测试进程。先准备 [muduo 和 Protobuf](network.md#构建与运行)，然后在同一个 CMake 构建目录开启 ZooKeeper。

```bash
cmake -S . -B build -DBRIDGERPC_ENABLE_MUDUO=ON -DBRIDGERPC_ENABLE_ZOOKEEPER=ON
cmake --build build --parallel 2
```

准备一个在 `127.0.0.1:2181` 运行的开发用 ZooKeeper。在第一个终端启动服务端。

```bash
./build/bin/rpc_echo_server --zk 127.0.0.1:2181 39303
```

在第二个终端发起调用，成功时打印 `Echo response: hello via ZooKeeper`。

```bash
./build/bin/rpc_echo_client --timeout-ms 1200 --zk 127.0.0.1:2181 'hello via ZooKeeper'
```

命令行 Echo 服务监听 IPv4 回环地址，适合同一台机器或 WSL 环境中的演示。 [固定地址调用](client.md#构建与运行)

## 查址预算

Echo 客户端将同步 RPC 的截止时间传给 `Resolve(service, deadline)`。Registry 用一个后台线程执行 ZooKeeper C 客户端操作；调用方最多等到截止时间。同一 Registry 一次处理一个查址请求，其余调用只在各自的预算内等待线程空闲。调用超时后，正在进行的 ZooKeeper 操作会自行完成，Registry 析构会等待该线程退出。应用复用同一 Registry 时，可以把其生命周期放在多次调用之外。[同步调用超时](client.md#调用超时)

## 会话生命周期

发布者持有独立会话。代码向 ZooKeeper 请求 6 秒会话超时，最终值由服务端协商。建立或恢复连接时单次等待连接通知最多 3 秒。普通断开保留句柄，由 ZooKeeper 客户端自动重连；收到过期状态后，后台线程新建会话并重新发布现有服务。后台线程与 muduo 的网络事件循环独立。

用 Ctrl+C 或 SIGTERM 停止示例，程序退出事件循环并关闭发布会话。ZooKeeper 删除该会话的临时节点，保留服务目录和其他实例。进程意外消失时，实例会在会话被判定过期后移除。[Apache ZooKeeper 会话与临时节点](https://zookeeper.apache.org/doc/r3.9.1/zookeeperProgrammers.html)

当前注册使用 ZooKeeper 的开放 ACL，供隔离的开发与 CI 实例使用。Discovery 每次读取 ZooKeeper；负载均衡、实例优先级、发现缓存和连接失败后的重试还未实现。

## 验证

配置时增加 `-DBRIDGERPC_TEST_ZOOKEEPER=127.0.0.1:22181` 会把真实 ZooKeeper 测试加入 CTest。Linux CI 的 `bash tests/run_zookeeper_ci.sh build` 在独立的数据目录启动 ZooKeeper，并验证两个发布会话、主动关闭、会话过期后的节点删除与重建，以及通过服务名完成的跨进程 Echo。测试还用静默回环对端验证查址等待会按调用预算返回。

ZooKeeper C 客户端由 Apache ZooKeeper 提供，采用 Apache License 2.0。[上游许可](https://github.com/apache/zookeeper/blob/release-3.9.1/LICENSE.txt)
