#pragma once

#include <cstddef>
#include <vector>

namespace sim {

/// An average over days, and how far off it may be: the true average is within `margin` of `mean` 95 times in 100.
struct Estimate {
    double mean = 0, margin = 0;
};

Estimate estimate(const std::vector<double>& days);

/// How many standard errors to go out for 95%. More than 1.96 when there are few days to go by.
double student_t95(std::size_t degrees);

/// Erlang's formulas for calls that come at random to agents who are all alike, when nobody gives up and the day
/// never ends. `load` is calls an hour times hours a call.
double erlang_c(std::size_t agents, double load);                                         // the chance of having to wait
double erlang_wait(std::size_t agents, double load, double handle);                       // the average wait
double erlang_in_time(std::size_t agents, double load, double handle, double within);     // the share answered in time
std::size_t erlang_agents(double load, double handle, double within, double share);       // the fewest that reach the target

/// The value that a share `p` of the values are at or below.
double percentile(std::vector<double> values, double p);

}  // namespace sim
