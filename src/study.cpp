#include "study.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace sim {

namespace {

double ratio(double part, double whole) {
    return whole > 0 ? part / whole : 0;
}

std::vector<Day> play_all(const Scenario& scenario, std::size_t days, std::uint64_t seed) {
    std::vector<Day> played(days);
    std::atomic<std::size_t> next = 0;
    std::vector<std::thread> workers;
    const std::size_t count = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, days);
    for (std::size_t w = 0; w < count; ++w) {
        workers.emplace_back([&] {
            for (std::size_t day; (day = next++) < days;) {
                played[day] = play(scenario, mix(seed, day));  // the seed goes with the day, not with the worker
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    return played;
}

/// Agents 1 to `needed[hour]` work in each hour.
Scenario with_staff(Scenario scenario, const std::vector<std::size_t>& needed) {
    scenario.agents.clear();
    for (std::size_t a = 0; a < *std::ranges::max_element(needed); ++a) {
        Agent agent{"agent " + std::to_string(a + 1), *scenario.typical, {}};
        for (std::size_t hour = 0; hour < needed.size(); ++hour) {
            if (needed[hour] <= a) {
                continue;
            }
            const double from = static_cast<double>(hour) * 3600, until = std::min(scenario.length(), from + 3600);
            if (!agent.duties.empty() && agent.duties.back().until == from) {
                agent.duties.back().until = until;
            } else {
                agent.duties.push_back({from, until});
            }
        }
        scenario.agents.push_back(std::move(agent));
    }
    return scenario;
}

}  // namespace

Study play_days(const Scenario& scenario, std::size_t days, std::uint64_t seed) {
    const std::vector<Day> played = play_all(scenario, days, seed);
    Study study;
    study.days = days;
    std::vector<double> waits;
    const auto each = [&](auto figure) {
        std::vector<double> values;
        for (const Day& day : played) {
            const double value = figure(day);
            if (!std::isnan(value)) {
                values.push_back(value);
            }
        }
        return estimate(values);
    };
    // The share for one day is taken against the average number of calls, not that day's own. Otherwise a quiet day
    // would count as much as a busy one, and the answer would be too kind.
    study.arrived = each([](const Day& d) { return static_cast<double>(d.totals.arrived); });
    const double calls = study.arrived.mean;
    study.in_time = each([&](const Day& d) { return ratio(static_cast<double>(d.totals.in_time), calls); });
    study.gave_up = each([&](const Day& d) { return ratio(static_cast<double>(d.totals.gave_up), calls); });
    study.left_waiting = each([](const Day& d) { return static_cast<double>(d.totals.left_waiting); }).mean;
    const double answered = each([](const Day& d) { return static_cast<double>(d.totals.answered); }).mean;
    study.wait = each([&](const Day& d) { return ratio(d.totals.waited, answered); });
    study.queue = each([](const Day& d) { return ratio(d.totals.queue_area, d.totals.clock); });
    for (std::size_t a = 0; a < scenario.agents.size(); ++a) {
        study.busy.push_back(each([&](const Day& d) { return ratio(d.totals.busy[a], d.totals.on_duty[a]); }));
    }
    for (std::size_t h = 0; h < scenario.hours(); ++h) {
        const double here = each([&](const Day& d) { return static_cast<double>(d.hours[h].arrived); }).mean;
        study.hours.push_back({here, here > 0 ? each([&](const Day& d) { return static_cast<double>(d.hours[h].in_time) / here; }) : Estimate{1, 0}});
    }
    for (const Day& day : played) {
        waits.insert(waits.end(), day.waits.begin(), day.waits.end());
        study.longest_wait = std::max(study.longest_wait, day.totals.longest_wait);
    }
    study.median_wait = percentile(waits, 0.5);
    study.wait95 = percentile(std::move(waits), 0.95);
    return study;
}

Staffing find_staffing(const Scenario& scenario, std::size_t days, std::uint64_t seed) {
    if (!scenario.typical) {
        throw BadInput{"[staff] needs handle, the time that a call takes one of the agents to plan for"};
    }
    if (scenario.gaps) {
        throw BadInput{"staff needs per_hour in [calls], because it plans hour by hour"};
    }
    const double handle = scenario.typical->mean();
    std::vector<std::size_t> formula;
    for (const double calls : scenario.per_hour) {
        formula.push_back(erlang_agents(calls * handle / 3600, handle, scenario.target_seconds, scenario.target_share));
    }
    if (std::ranges::max(formula) == 0) {
        throw BadInput{"no calls come in, so nobody is needed"};
    }
    const auto results = [&](const std::vector<std::size_t>& staff) { return play_days(with_staff(scenario, staff), days, seed).hours; };
    const auto first_miss = [&](const std::vector<HourResult>& hours) {
        return static_cast<std::size_t>(std::ranges::find_if(hours, [&](const HourResult& h) { return h.in_time.mean < scenario.target_share; }) - hours.begin());
    };

    Staffing found;
    std::vector<std::size_t> needed = formula;
    std::vector<HourResult> now = results(needed);
    found.formula_missed = static_cast<std::size_t>(std::ranges::count_if(now, [&](const HourResult& h) { return h.in_time.mean < scenario.target_share; }));
    // A queue is carried into the next hour and never back, so the earliest hour that misses is the one to put right.
    for (std::size_t hour; (hour = first_miss(now)) < now.size(); now = results(needed)) {
        ++needed[hour];
    }
    // Then see whether an hour can do with one fewer without any hour missing the target. The same calls come in every
    // time, so a difference comes from the staff and not from luck.
    for (std::size_t hour = 0; hour < needed.size(); ++hour) {
        while (needed[hour] > 0) {
            --needed[hour];
            if (std::ranges::max(needed) == 0) {
                ++needed[hour];
                break;
            }
            auto fewer = results(needed);
            if (first_miss(fewer) < fewer.size()) {
                ++needed[hour];
                break;
            }
            now = std::move(fewer);
        }
    }
    for (std::size_t hour = 0; hour < needed.size(); ++hour) {
        found.hours.push_back({formula[hour], needed[hour], now[hour].in_time, now[hour].arrived});
        found.agent_hours += static_cast<double>(needed[hour]) * std::min(1.0, scenario.length() / 3600 - static_cast<double>(hour));
    }
    return found;
}

}  // namespace sim
