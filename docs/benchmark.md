# Echo 集成测试与压测

并发测试用独立的 Echo 客户端和服务端进程，覆盖 Protobuf Stub、`RpcChannel`、TCP 分帧、`RpcProvider` 和 Echo 业务响应。每个客户端线程一次发起一个同步调用。请求包含内嵌 NUL 字节和随调用变化的内容，客户端逐字节校验响应。

## 构建与运行

在 Linux 或 WSL 中先构建 muduo。以下命令沿用 `build/` 下已配置的 muduo 路径。首次构建时，把同样的选项加到网络说明中的 BridgeRPC 配置命令。 [muduo 构建与查找](network.md#构建与运行)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DBRIDGERPC_ENABLE_MUDUO=ON -DBRIDGERPC_BUILD_BENCHMARKS=ON
cmake --build build --parallel 2
cmake -E chdir build ctest -R '^rpc_concurrent_echo$' --output-on-failure
bash benchmarks/run_echo.sh measure build/bin
```

`rpc_concurrent_echo` 启动回环服务，4 个客户端各发送 32 次 4096 B 请求。测试需要本机端口 19310。压测脚本使用端口 19311，每组先预热 50 次，再测 2000 次调用。它依次测试 64 B 和 4096 B，分别运行 1 路和 4 路并发，共跑两轮。

也可以在两个终端手动运行一组。参数依次为端口、业务载荷字节数、线程数、每线程测量次数、预热次数。

```bash
./build/bin/rpc_echo_server --quiet 39303
```

```bash
./build/bin/rpc_echo_bench 39303 4096 4 500 50
```

## 结果口径

- `payload_bytes` 是业务载荷，`request_proto_bytes` 是序列化后的 `EchoRequest` 大小。RPC 信封、分帧和 TCP 开销另计。
- `planned`、`attempted` 和 `success` 分别是计划、实际尝试及内容校验通过的调用数。预热失败会立即报错。测量中首次发生超时、RPC 错误或响应不符时停止发起新调用，等待在途调用结束并以非零状态退出。
- `rps` 是成功调用数除以从并发启动到最后一个线程结束的墙钟秒数。P50、P95、P99 采用成功样本的最近秩，单位为毫秒，包含建连、请求和响应的收发以及关闭连接。
- 客户端和服务端共享同一台机器，使用固定地址、单服务端事件循环和一请求一连接。服务端降低常规连接日志的输出级别，保留警告和错误。回环结果会受运行器调度影响，跨主机网络和 ZooKeeper 查址需要另行测量。

Linux CI 在 Debug 和 Release 都运行并发测试。Release 另记录两轮压测的原始输出。CI 以调用完整且响应匹配为通过条件。 [GitHub Actions](https://github.com/cld-919/BridgeRPC/actions)
