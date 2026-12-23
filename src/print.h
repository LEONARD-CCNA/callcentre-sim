#pragma once

#include <iosfwd>

#include "study.h"

namespace sim {

/// The simulation table: the clock, the event, the state, the future event list and the totals, a row for each event.
void print_table(std::ostream& out, const Scenario& scenario, std::uint64_t seed, std::size_t events);
void print_study(std::ostream& out, const Scenario& scenario, const Study& study);
void print_staffing(std::ostream& out, const Scenario& scenario, const Staffing& staffing);

}  // namespace sim
