#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/rpc_controller.h"
#include "bridgerpc/rpc_deadline.h"
#include "echo.pb.h"

namespace {

using bridgerpc::RpcClock;
using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::example::EchoService;

struct Options {
    std::uint16_t port;
    unsigned int payload_bytes;
    unsigned int clients;
    unsigned int calls_per_client;
    unsigned int warmup;
};

std::optional<unsigned int> Number(std::string_view text, unsigned int min, unsigned int max)
{
    unsigned int value = 0;
    const auto* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value < min || value > max) {
        return std::nullopt;
    }
    return value;
}

std::optional<Options> ParseOptions(int argc, char* argv[])
{
    if (argc != 6) {
        return std::nullopt;
    }
    const auto port = Number(argv[1], 1, 65535);
    const auto bytes = Number(argv[2], 1, 65536);
    const auto clients = Number(argv[3], 1, 32);
    const auto calls = Number(argv[4], 1, 5000);
    const auto warmup = Number(argv[5], 0, 1000);
    if (!port || !bytes || !clients || !calls || !warmup || *clients * *calls > 50000) {
        return std::nullopt;
    }
    return Options{static_cast<std::uint16_t>(*port), *bytes, *clients, *calls, *warmup};
}

enum class Outcome { kOk, kTimeout, kMismatch, kRpcError };

struct CallResult {
    Outcome outcome;
    double latency_ms;
    std::string reason;
};

class EchoCaller {
public:
    explicit EchoCaller(const Options& options)
        : channel_("127.0.0.1", options.port), stub_(&channel_)
    {
        request_.set_payload(std::string(options.payload_bytes, 'x'));
    }

    std::size_t request_proto_bytes() const { return request_.ByteSizeLong(); }

    CallResult Call(std::uint64_t sequence)
    {
        auto& payload = *request_.mutable_payload();
        const auto prefix = std::min(payload.size(), sizeof sequence);
        for (std::size_t i = 0; i < prefix; ++i) {
            payload[i] = static_cast<char>((sequence >> (8 * i)) & 0xff);
        }
        response_.Clear();
        controller_.Reset();

        const auto started = RpcClock::now();
        stub_.Echo(&controller_, &request_, &response_, nullptr);
        const double latency = std::chrono::duration<double, std::milli>(RpcClock::now() - started).count();

        if (controller_.Failed()) {
            return {controller_.TimedOut() ? Outcome::kTimeout : Outcome::kRpcError, latency,
                    controller_.ErrorText()};
        }
        if (response_.payload() != payload) {
            return {Outcome::kMismatch, latency, "Echo response bytes did not match"};
        }
        return {Outcome::kOk, latency, {}};
    }

private:
    bridgerpc::RpcChannel channel_;
    bridgerpc::RpcController controller_;
    EchoService::Stub stub_;
    EchoRequest request_;
    EchoResponse response_;
};

struct WorkerStats {
    std::vector<double> latencies;
    std::size_t timeouts = 0;
    std::size_t mismatches = 0;
    std::size_t rpc_errors = 0;
    std::string first_error;
    RpcClock::time_point finished;
};

struct StartGate {
    std::mutex mutex;
    std::condition_variable changed;
    unsigned int waiting = 0;
    bool ready = false;
    bool aborted = false;
};

void RunWorker(EchoCaller& caller, const Options& options, unsigned int index,
               StartGate& gate, std::atomic<bool>& stop, WorkerStats& stats)
{
    {
        std::unique_lock<std::mutex> lock(gate.mutex);
        ++gate.waiting;
        gate.changed.notify_all();
        gate.changed.wait(lock, [&gate] { return gate.ready; });
        if (gate.aborted) {
            return;
        }
    }

    try {
        for (unsigned int i = 0; i < options.calls_per_client && !stop.load(); ++i) {
            const auto sequence = (static_cast<std::uint64_t>(index + 1) << 32) | (i + 1);
            auto result = caller.Call(sequence);
            if (result.outcome == Outcome::kOk) {
                stats.latencies.push_back(result.latency_ms);
                continue;
            }

            if (result.outcome == Outcome::kTimeout) {
                ++stats.timeouts;
            } else if (result.outcome == Outcome::kMismatch) {
                ++stats.mismatches;
            } else {
                ++stats.rpc_errors;
            }
            stats.first_error = std::move(result.reason);
            stop.store(true);
        }
    } catch (const std::exception& error) {
        ++stats.rpc_errors;
        stats.first_error = error.what();
        stop.store(true);
    }
    stats.finished = RpcClock::now();
}

// The input contains only successful calls and is sorted before this function runs.
double Percentile(const std::vector<double>& samples, std::size_t percent)
{
    if (samples.empty()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const std::size_t rank = (samples.size() * percent + 99) / 100;
    return samples[rank - 1];
}

int Run(const Options& options)
{
    EchoCaller warmup(options);
    const auto proto_bytes = warmup.request_proto_bytes();
    for (unsigned int i = 0; i < options.warmup; ++i) {
        const auto result = warmup.Call(i + 1);
        if (result.outcome != Outcome::kOk) {
            std::cerr << "Warmup failed: " << result.reason << '\n';
            return 1;
        }
    }

    std::vector<WorkerStats> stats(options.clients);
    std::vector<std::unique_ptr<EchoCaller>> callers;
    callers.reserve(options.clients);
    for (auto& worker : stats) {
        worker.latencies.reserve(options.calls_per_client);
        callers.push_back(std::make_unique<EchoCaller>(options));
    }

    StartGate gate;
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    threads.reserve(options.clients);
    try {
        for (unsigned int i = 0; i < options.clients; ++i) {
            threads.emplace_back([&, i] { RunWorker(*callers[i], options, i, gate, stop, stats[i]); });
        }
    } catch (const std::system_error& error) {
        {
            std::lock_guard<std::mutex> lock(gate.mutex);
            gate.aborted = true;
            gate.ready = true;
        }
        gate.changed.notify_all();
        for (auto& thread : threads) {
            thread.join();
        }
        std::cerr << "Could not start benchmark clients: " << error.what() << '\n';
        return 1;
    }

    RpcClock::time_point started;
    {
        std::unique_lock<std::mutex> lock(gate.mutex);
        gate.changed.wait(lock, [&] { return gate.waiting == options.clients; });
        started = RpcClock::now();
        gate.ready = true;
    }
    gate.changed.notify_all();
    for (auto& thread : threads) {
        thread.join();
    }

    const auto planned = static_cast<std::size_t>(options.clients) * options.calls_per_client;
    std::vector<double> samples;
    samples.reserve(planned);
    std::size_t timeouts = 0;
    std::size_t mismatches = 0;
    std::size_t rpc_errors = 0;
    auto finished = started;
    for (const auto& worker : stats) {
        samples.insert(samples.end(), worker.latencies.begin(), worker.latencies.end());
        timeouts += worker.timeouts;
        mismatches += worker.mismatches;
        rpc_errors += worker.rpc_errors;
        finished = std::max(finished, worker.finished);
        if (!worker.first_error.empty()) {
            std::cerr << "Client failed: " << worker.first_error << '\n';
        }
    }

    const std::size_t attempted = samples.size() + timeouts + mismatches + rpc_errors;
    const double elapsed = std::chrono::duration<double>(finished - started).count();
    const double throughput = elapsed > 0 ? static_cast<double>(samples.size()) / elapsed : 0.0;
    std::sort(samples.begin(), samples.end());
    std::cout << std::fixed << std::setprecision(6)
              << "BENCH_RESULT payload_bytes=" << options.payload_bytes
              << " request_proto_bytes=" << proto_bytes << " clients=" << options.clients
              << " planned=" << planned << " attempted=" << attempted
              << " success=" << samples.size() << " timeouts=" << timeouts
              << " mismatches=" << mismatches << " rpc_errors=" << rpc_errors
              << " warmup=" << options.warmup << " elapsed_s=" << elapsed
              << " rps=" << throughput << " p50_ms=" << Percentile(samples, 50)
              << " p95_ms=" << Percentile(samples, 95) << " p99_ms=" << Percentile(samples, 99)
              << '\n';
    return samples.size() == planned ? 0 : 1;
}

} // namespace

int main(int argc, char* argv[])
{
    const auto options = ParseOptions(argc, argv);
    if (!options) {
        std::cerr << "Usage: rpc_echo_bench PORT PAYLOAD_BYTES CLIENTS CALLS_PER_CLIENT WARMUP\n"
                  << "Limits: payload 1..65536, clients 1..32, calls/client 1..5000, "
                     "warmup 0..1000, measured calls at most 50000.\n";
        return 2;
    }
    return Run(*options);
}
