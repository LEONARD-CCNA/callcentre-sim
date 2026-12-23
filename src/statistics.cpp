#include "statistics.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace sim {

double student_t95(std::size_t degrees) {
    static constexpr double exact[] = {0, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086, 2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042};
    if (degrees < std::size(exact)) {
        return exact[degrees];
    }
    const double z = 1.959964, n = static_cast<double>(degrees);
    return z + (z * z * z + z) / (4 * n) + (5 * std::pow(z, 5) + 16 * z * z * z + 3 * z) / (96 * n * n);
}

Estimate estimate(const std::vector<double>& days) {
    if (days.empty()) {
        return {};
    }
    const double n = static_cast<double>(days.size());
    const double mean = std::accumulate(days.begin(), days.end(), 0.0) / n;
    if (days.size() == 1) {
        return {mean, 0};
    }
    double squares = 0;
    for (const double d : days) {
        squares += (d - mean) * (d - mean);
    }
    return {mean, student_t95(days.size() - 1) * std::sqrt(squares / (n - 1) / n)};
}

double erlang_c(std::size_t agents, double load) {
    if (load >= static_cast<double>(agents)) {
        return 1;
    }
    double b = 1;  // Erlang B, built up one agent at a time so that no factorial gets out of hand
    for (std::size_t n = 1; n <= agents; ++n) {
        b = load * b / (static_cast<double>(n) + load * b);
    }
    const double free = 1 - load / static_cast<double>(agents);
    return b / (free + b * (1 - free));
}

double erlang_wait(std::size_t agents, double load, double handle) {
    const double spare = static_cast<double>(agents) - load;
    return spare <= 0 ? HUGE_VAL : erlang_c(agents, load) * handle / spare;
}

double erlang_in_time(std::size_t agents, double load, double handle, double within) {
    const double spare = static_cast<double>(agents) - load;
    return spare <= 0 ? 0 : 1 - erlang_c(agents, load) * std::exp(-spare * within / handle);
}

std::size_t erlang_agents(double load, double handle, double within, double share) {
    if (load <= 0) {
        return 0;
    }
    std::size_t agents = static_cast<std::size_t>(load) + 1;
    while (erlang_in_time(agents, load, handle, within) < share) {
        ++agents;
    }
    return agents;
}

double percentile(std::vector<double> values, double p) {
    if (values.empty()) {
        return 0;
    }
    const auto rank = static_cast<std::ptrdiff_t>(std::max(1.0, std::ceil(p * static_cast<double>(values.size())))) - 1;
    std::nth_element(values.begin(), values.begin() + rank, values.end());
    return values[static_cast<std::size_t>(rank)];
}

}  // namespace sim
