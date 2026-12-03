# TCP 分帧与 muduo 回环示例

## 帧格式

TCP 提供连续字节流，一次读可能只得到一部分消息，也可能得到多条消息。
BridgeRPC 在请求和响应外使用同一套帧格式。

| 偏移 | 字节数 | 内容 |
| --- | --- | --- |
| 0 | 4 | 无符号大端长度，包含类型字节和后面的 Protobuf 数据。 |
| 4 | 1 | 类型。1 表示请求，2 表示响应。 |
| 5 | 长度减 1 | 序列化后的 Protobuf 消息，最多 1 MiB。 |

长度的有效范围是 1 至 1,048,577。空 Protobuf 数据在帧层有效，其业务含义由消息类型决定。
请求数据为 RPC 信封 `RpcRequest`，包含服务全名、方法名和业务请求的字节。
响应数据为 `RpcResponse`，包含业务响应的字节。Echo 示例的业务消息沿用 `echo.proto`。

`DecodeFrame` 每次解析输入开头的一帧。输入不完整时保留全部字节，收到后续数据再调用。
长度或类型无效时返回对应状态。完整帧的载荷是指向输入的视图，调用方须在移动或消费输入缓冲区前读取它。
muduo 示例的收发回调在读完一帧后只消费该帧所占的字节，然后继续解析下一帧。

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
默认构建仅启用 Protobuf 和分帧相关目标。上游 muduo 使用较早的 CMake 最低版本，以上命令为其设置与 CMake 4 兼容的策略基线。[CMake 兼容性说明](https://cmake.org/cmake/help/latest/variable/CMAKE_POLICY_VERSION_MINIMUM.html)

示例在同一进程内创建 `TcpServer` 和 `TcpClient`，在回环地址上走真实 TCP 收发。
客户端一次发送两条请求帧，验证两条响应的顺序、载荷和内嵌 NUL 字节。
成功时输出 `TCP Echo passed: 2 responses on one connection, including binary data.`。
默认端口被占用时，可运行 `./build/bin/muduo_loopback 39304`。程序用五秒定时器限制示例的等待时间。

回环示例固定处理 Echo。通用 RPC 方法分发、结构化错误、调用超时和 ZooKeeper 服务发现留待后续阶段。

## 依赖来源

muduo 由陈硕（Shuo Chen）开发，使用其上游 BSD 风格许可。[muduo v2.0.2](https://github.com/chenshuo/muduo/tree/b55b0ac6a10d4ded1301c3172e779ec46ada2ab3) · [上游许可](https://github.com/chenshuo/muduo/blob/b55b0ac6a10d4ded1301c3172e779ec46ada2ab3/License)
