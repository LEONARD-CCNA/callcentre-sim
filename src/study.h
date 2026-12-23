#pragma once

#include <cstdint>
#include <vector>

#include "simulation.h"
#include "statistics.h"

namespace sim {

struct HourResult {
    double arrived = 0;  // calls on an average day
    Estimate in_time;    // share answered within the target
};

/// What many days have in common.
struct Study {
    std::size_t days = 0;
    Estimate arrived, wait, queue, in_time, gave_up;  // wait in seconds. in_time and gave_up are shares of the calls
    double median_wait = 0, wait95 = 0, longest_wait = 0;
    double left_waiting = 0;  // calls on an average day that were never answered because everyone had gone home
    std::vector<Estimate> busy;  // for each agent, the share of the time on duty
    std::vector<HourResult> hours;
};

/// Plays many days, spread over the processors. The answer is the same however many there are.
Study play_days(const Scenario& scenario, std::size_t days, std::uint64_t seed);

struct Staffing {
    struct Row {
        std::size_t formula, needed;
        Estimate in_time;
        double arrived;
    };
    std::vector<Row> hours;
    double agent_hours = 0;
    std::size_t formula_missed = 0;  // hours that would miss the target with the number the formula gives
};

/// Finds the fewest agents for each hour that still reach the target in every hour.
Staffing find_staffing(const Scenario& scenario, std::size_t days, std::uint64_t seed);

}  // namespace sim
