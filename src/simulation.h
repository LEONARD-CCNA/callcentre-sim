#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "scenario.h"

namespace sim {

enum class Kind { arrival, finish, give_up, duty_starts, duty_ends };

struct Event {
    double time;
    std::uint64_t order;  // settles ties: what was planned first happens first
    Kind kind;
    std::size_t who;  // the call, or the agent for the last two kinds and for finish
};

/// Totals so far, or for a whole day. Times are in seconds.
struct Totals {
    std::size_t arrived = 0, answered = 0, gave_up = 0;
    std::size_t left_waiting = 0;  // nobody was on duty any more to answer them
    std::size_t in_time = 0;  // answered within the target
    double waited = 0;        // by the callers who were answered
    double longest_wait = 0;
    double queue_area = 0;  // the length of the queue added up over time, so queue_area / clock is its average
    std::vector<double> busy, on_duty;  // for each agent
    double clock = 0;
};

/// What the callers of one hour got. A call belongs to the hour that it came in.
struct Hour {
    std::size_t arrived = 0, in_time = 0, gave_up = 0;
};

struct Day {
    Totals totals;
    std::vector<Hour> hours;
    std::vector<double> waits;  // of the callers who were answered
};

/// The state just after an event, for printing the simulation table.
struct Snapshot {
    double clock;
    std::string event;
    std::size_t waiting, busy;
    std::vector<Event> future;  // soonest first
    Totals totals;
};

using Watcher = std::function<bool(const Snapshot&)>;  // false stops the day early

/// Plays one day, jumping from event to event.
Day play(const Scenario& scenario, std::uint64_t seed, const Watcher& watch = {});

std::string label(const Scenario& scenario, const Event& event);

}  // namespace sim
