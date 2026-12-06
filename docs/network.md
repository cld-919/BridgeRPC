# TCP 分帧与 muduo 回环示例

## 帧格式

TCP 提供连续字节流，一次读可能只得到一部分消息，也可能得到多条消息。
BridgeRPC 在请求和响应外使用同一套帧格式。

| 偏移 | 字节数 | 内容 |
| --- | --- | --- |
| 0 | 4 | 无符号大端长度，包含类型字节和后面的 Protobuf 数据。 |
| 4 | 1 | 类型。1 表示请求，2 表示成功响应，3 表示错误。 |
| 5 | 长度减 1 | 序列化后的 Protobuf 消息，最多 1 MiB。 |

长度的有效范围是 1 至 1,048,577。空 Protobuf 数据在帧层有效，其业务含义由消息类型决定。
请求数据为 RPC 信封 `RpcRequest`，包含服务全名、方法名和业务请求的字节。
成功响应为 `RpcResponse`，包含业务响应字节。错误帧携带 `RpcError`，其中 `code` 是固定的错误码。Echo 示例的业务消息沿用 `echo.proto`。

`DecodeFrame` 每次解析输入开头的一帧。输入不完整时保留全部字节，收到后续数据再调用。
长度或类型无效时返回对应状态。完整帧的载荷是指向输入的视图，调用方须在移动或消费输入缓冲区前读取它。
服务端在每条连接的 muduo 缓冲区保留尚未读齐的长度或载荷。每次只消费已完成的帧，再处理同一缓冲区中的下一帧。客户端先检查四字节长度和响应类型，再读取该帧所声明的载荷长度。

## 错误与断连

帧长度无效或服务器收到响应类型时，服务端关闭连接。读到 EOF 时，服务端丢弃该连接中尚未完成的帧。客户端在读完整响应前遇到 EOF 时报告接收失败。

如果请求帧边界完整，解析失败或业务分发失败会收到一个类型为 3 的错误帧。连接可继续处理下一条请求。请求顺序与响应顺序一致，错误码对应如下。

| 码值 | 枚举 | 含义 |
| --- | --- | --- |
| 1 | `RPC_ERROR_CODE_INVALID_ENVELOPE` | 请求信封无法解析，或缺少服务名、方法名。 |
| 2 | `RPC_ERROR_CODE_UNKNOWN_SERVICE` | 服务未注册。 |
| 3 | `RPC_ERROR_CODE_UNKNOWN_METHOD` | 已注册服务中没有该方法。 |
| 4 | `RPC_ERROR_CODE_INVALID_PAYLOAD` | 无法将业务载荷解析为方法请求类型。 |
| 5 | `RPC_ERROR_CODE_SERVICE_FAILED` | 业务方法报错或抛出异常。 |
| 6 | `RPC_ERROR_CODE_INTERNAL` | 服务未完成回调，或响应无法序列化。 |
| 7 | `RPC_ERROR_CODE_RESPONSE_TOO_LARGE` | 序列化后的响应信封超过单帧载荷上限。 |

成功响应继续使用原有格式。12 月 5 日的客户端遇到类型 3 会报告无效响应帧。更新客户端后可以通过 `RemoteErrorCode()` 获取上述错误。[同步客户端说明](client.md)

## 构建与运行

准备 C++17、CMake、Git，以及 Ubuntu / WSL 上的 `protobuf-compiler`、`libprotobuf-dev` 和 `libboost-dev`。
以下命令在 BridgeRPC 根目录中执行。CI 固定使用 muduo v2.0.2 的提交
`b55b0ac6a10d4ded1301c3172e779ec46ada2ab3`。

```bash
mkdir -p build/deps
git clone --branch v2.0.2 --depth 1 https://github.com/chenshuo/muduo.git build/deps/muduo-src
cmake -S build/deps/muduo-src -B build/deps/muduo-build \
  -DCMAKE_BUILD_TYPE=Release -DMUDUO_BUILD_EXAMPLES=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_Protobuf=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build/deps/muduo-build --target muduo_net --parallel 2

cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DBRIDGERPC_ENABLE_MUDUO=ON \
  -DMuduo_INCLUDE_DIR="$PWD/build/deps/muduo-src" \
  -DMuduo_NET_LIBRARY="$PWD/build/deps/muduo-build/lib/libmuduo_net.a" \
  -DMuduo_BASE_LIBRARY="$PWD/build/deps/muduo-build/lib/libmuduo_base.a"
cmake --build build --parallel 2
cmake -E chdir build ctest --output-on-failure
./build/bin/muduo_loopback
```

若已自行安装 muduo，可用 `-DCMAKE_PREFIX_PATH=/path/to/muduo` 指向安装目录。
默认构建包含 Protobuf、分帧和可独立运行的 RpcProvider 测试。上游 muduo 使用较早的 CMake 最低版本，以上命令为其设置与 CMake 4 兼容的策略基线。[CMake 兼容性说明](https://cmake.org/cmake/help/latest/variable/CMAKE_POLICY_VERSION_MINIMUM.html)

示例在同一进程内创建 `MuduoRpcServer` 和 muduo `TcpClient`，用 TCP 回环连接收发。
服务端将两条请求交给 RpcProvider，由它找到已注册的 Echo 服务并调用方法。
客户端验证两条响应的顺序、载荷和内嵌 NUL 字节。
成功时输出 `TCP Echo passed: 2 responses dispatched through RpcProvider on one connection, including binary data.`。
默认端口被占用时，可运行 `./build/bin/muduo_loopback 39304`。程序用五秒定时器限制示例的等待时间。

当前示例注册了 Echo 服务。`rpc_protocol` 用回环连接验证分段写入、同一连接中成功与错误帧的顺序、超限前缀和不完整请求断开。[RpcProvider 说明](provider.md)

也可在两个终端分别启动服务端和客户端，通过生成的 Echo Stub 发起同步调用。[独立 Echo 示例](client.md)

## 依赖来源

muduo 由陈硕（Shuo Chen）开发，使用其上游 BSD 风格许可。[muduo v2.0.2](https://github.com/chenshuo/muduo/tree/b55b0ac6a10d4ded1301c3172e779ec46ada2ab3) · [上游许可](https://github.com/chenshuo/muduo/blob/b55b0ac6a10d4ded1301c3172e779ec46ada2ab3/License)
