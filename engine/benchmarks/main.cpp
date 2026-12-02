#include "benchmark_runner.h"
#include "baseline_workload.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

int main()
{
    using namespace greenlight::benchmark;

    std::cout << "====================================\n";
    std::cout << " THE GREENLIGHT BENCHMARK SUITE\n";
    std::cout << " Version: 0.1.0\n";
    std::cout << " T1.1 - C++ Baseline Benchmark\n";
    std::cout << "====================================\n";

    const std::vector<std::size_t> dataset_sizes = {
        1000,
        10000,
        100000,
        1000000
    };

    constexpr std::uint32_t ticket_price = 250;

    int passed = 0;

    for (const auto size : dataset_sizes)
    {
        // Generate deterministic test data.
        std::vector<std::uint32_t> ticket_sales;
        ticket_sales.reserve(size);

        for (std::size_t i = 0; i < size; ++i)
        {
            ticket_sales.push_back(
                static_cast<std::uint32_t>(
                    (i % 1000) + 1
                )
            );
        }

        // Expected revenue for each block of 1000 records.
        // 1 + 2 + ... + 1000 = 500500
        const std::uint64_t expected =
            500500ULL * ticket_price * (size / 1000);

        const bool success = run_benchmark(
            "Revenue Calculation",
            size,
            expected,
            [&]()
            {
                return calculate_total_revenue(
                    ticket_sales,
                    ticket_price
                );
            }
        );

        if (success)
        {
            ++passed;
        }
    }

    std::cout << "\n====================================\n";
    std::cout << "BENCHMARK SUMMARY\n";

    std::cout << "Workloads passed: "
              << passed << "/"
              << dataset_sizes.size() << '\n';

    std::cout << "====================================\n";

    return passed == dataset_sizes.size() ? 0 : 1;
}