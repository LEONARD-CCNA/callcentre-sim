#pragma once

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

#include "distribution.h"

namespace sim {

/// The hours that one agent is on duty, in seconds from the start of the day.
struct Duty {
    double from, until;
};

struct Agent {
    std::string name;
    Distribution handle;
    std::vector<Duty> duties;  // in order, and apart from each other
};

enum class Pick { fastest, longest_idle };

struct Scenario {
    double opens = 0;   // seconds after midnight
    double closes = 0;  // no calls arrive after this, and the ones that are waiting are still answered
    /// Calls an hour, for each hour from opening. Empty when `gaps` says when calls come.
    std::vector<double> per_hour;
    std::optional<Distribution> gaps;
    std::optional<Distribution> patience;  // how long a caller waits. Nothing means for ever.
    std::vector<Agent> agents;
    Pick pick = Pick::fastest;  // who takes a call when several are free
    double target_seconds = 20;
    double target_share = 0.8;
    /// The `staff` command works out how many agents of this kind each hour needs.
    std::optional<Distribution> typical;

    double length() const { return closes - opens; }
    std::size_t hours() const;
};

Scenario read_scenario(std::istream& in);
Scenario load_scenario(const std::string& path);

}  // namespace sim
