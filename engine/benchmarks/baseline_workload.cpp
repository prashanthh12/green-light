#include "baseline_workload.h"

namespace greenlight::benchmark
{
    std::uint64_t calculate_total_revenue(
        const std::vector<std::uint32_t>& ticket_sales,
        std::uint32_t ticket_price
    )
    {
        std::uint64_t total_revenue = 0;

        for (const auto tickets : ticket_sales)
        {
            total_revenue +=
                static_cast<std::uint64_t>(tickets) *
                ticket_price;
        }

        return total_revenue;
    }
}