#ifndef BASELINE_WORKLOAD_H
#define BASELINE_WORKLOAD_H

#include <cstdint>
#include <vector>

namespace greenlight::benchmark
{
    std::uint64_t calculate_total_revenue(
        const std::vector<std::uint32_t>& ticket_sales,
        std::uint32_t ticket_price
    );
}

#endif