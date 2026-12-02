#ifndef BENCHMARK_RUNNER_H
#define BENCHMARK_RUNNER_H

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>

namespace greenlight::benchmark
{
    template <typename Workload>
    bool run_benchmark(
        const char* name,
        std::size_t records,
        std::uint64_t expected,
        Workload workload
    )
    {
        constexpr int warmup_runs = 3;
        constexpr int measured_runs = 11;

        // Repeat small workloads to improve timing accuracy.
        const std::size_t batch_size =
            std::max<std::size_t>(1, 1000000 / records);

        // Warm-up phase.
        for (int i = 0; i < warmup_runs; ++i)
        {
            if (workload() != expected)
            {
                std::cerr << "FAIL: Warm-up result\n";
                return false;
            }
        }

        std::vector<double> samples;
        samples.reserve(measured_runs);

        // Measurement phase.
        for (int i = 0; i < measured_runs; ++i)
        {
            std::uint64_t checksum = 0;

            const auto start =
                std::chrono::steady_clock::now();

            for (std::size_t j = 0; j < batch_size; ++j)
            {
                checksum += workload();
            }

            const auto end =
                std::chrono::steady_clock::now();

            // Validate outside the timed section.
            if (checksum != expected * batch_size)
            {
                std::cerr << "FAIL: Incorrect result\n";
                return false;
            }

            const double elapsed_us =
                std::chrono::duration<double, std::micro>(
                    end - start
                ).count();

            samples.push_back(elapsed_us / batch_size);
        }

        // Calculate statistics.
        std::sort(samples.begin(), samples.end());

        const double minimum = samples.front();

        const double median =
            samples[samples.size() / 2];

        const double maximum = samples.back();

        if (median <= 0.0)
        {
            std::cerr << "FAIL: Insufficient timer resolution\n";
            return false;
        }

        const double throughput =
            static_cast<double>(records) *
            1000000.0 / median;

        // Display benchmark results.
        std::cout << std::fixed << std::setprecision(3);

        std::cout << "\nBenchmark: " << name << '\n';
        std::cout << "Records: " << records << '\n';
        std::cout << "Samples: " << measured_runs << '\n';
        std::cout << "Batch size: " << batch_size << '\n';
        std::cout << "Min: " << minimum << " us\n";
        std::cout << "Median: " << median << " us\n";
        std::cout << "Max: " << maximum << " us\n";
        std::cout << "Median: "
          << std::setprecision(6)
          << median / 1000.0
          << " ms\n";

        std::cout << std::setprecision(3);
        std::cout << "Records/sec: " << throughput << '\n';
        std::cout << "Expected checksum: " << expected << '\n';
        std::cout << "Correctness: PASS\n";

        return true;
    }
}

#endif