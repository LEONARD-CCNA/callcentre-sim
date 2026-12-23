#include "print.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <ostream>
#include <sstream>

namespace sim {

namespace {

std::string fixed(double value, int places) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(places) << value;
    return out.str();
}

std::string minutes(double seconds) { return fixed(seconds / 60, 2); }

/// "45 s" or "3 min 20 s", whichever reads better.
std::string length(double seconds) {
    if (seconds < 99.5) {
        return fixed(seconds, seconds < 10 ? 1 : 0) + " s";
    }
    const long whole = std::lround(seconds);
    return std::to_string(whole / 60) + " min " + std::to_string(whole % 60) + " s";
}

std::string percent(double share) { return fixed(share * 100, 1) + "%"; }

std::string time_of_day(double seconds) {
    const long whole = std::lround(seconds / 60);
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << whole / 60 << ':' << std::setw(2) << whole % 60;
    return out.str();
}

void print_rows(std::ostream& out, const std::vector<std::vector<std::string>>& rows, std::size_t words_first) {
    std::vector<std::size_t> widths(rows[0].size());
    for (const auto& row : rows) {
        for (std::size_t c = 0; c < row.size(); ++c) {
            widths[c] = std::max(widths[c], row[c].size());
        }
    }
    for (const auto& row : rows) {
        std::string line;
        for (std::size_t c = 0; c < row.size(); ++c) {
            const std::string space(widths[c] - row[c].size(), ' ');
            line += (c < words_first ? row[c] + space : space + row[c]) + "  ";
        }
        out << line.substr(0, line.find_last_not_of(' ') + 1) << '\n';
    }
}

}  // namespace

void print_table(std::ostream& out, const Scenario& scenario, std::uint64_t seed, std::size_t events) {
    std::vector<std::vector<std::string>> rows{{"event", "clock", "waiting", "busy", "answered", "waited", "queue area", "busy time", "  next events"}};
    std::size_t left = events;
    play(scenario, seed, [&](const Snapshot& now) {
        std::string next;
        for (std::size_t i = 0; i < std::min<std::size_t>(3, now.future.size()); ++i) {
            next += (i ? ", " : "  ") + label(scenario, now.future[i]) + " " + minutes(now.future[i].time);
        }
        const Totals& t = now.totals;
        rows.push_back({now.event, minutes(now.clock), std::to_string(now.waiting), std::to_string(now.busy), std::to_string(t.answered), minutes(t.waited), minutes(t.queue_area),
                        minutes(std::accumulate(t.busy.begin(), t.busy.end(), 0.0)), next});
        return --left > 0;
    });
    // The last column holds words, so it is lined up on the left by padding it here.
    std::size_t widest = 0;
    for (const auto& row : rows) {
        widest = std::max(widest, row.back().size());
    }
    for (auto& row : rows) {
        row.back().resize(widest, ' ');
    }
    print_rows(out, rows, 1);
}

void print_study(std::ostream& out, const Scenario& scenario, const Study& s) {
    const auto give = [](const Estimate& e, auto show) { return show(e.mean) + " (give or take " + show(e.margin) + ")"; };
    out << s.days << " days, " << time_of_day(scenario.opens) << " to " << time_of_day(scenario.closes) << "\n\n";
    std::vector<std::vector<std::string>> rows{
        {"Calls a day", give(s.arrived, [](double v) { return fixed(v, 1); })},
        {"Answered within " + length(scenario.target_seconds), give(s.in_time, percent)},
        {"Gave up", give(s.gave_up, percent)},
        {"Average wait", give(s.wait, length)},
        {"Half waited less than", length(s.median_wait)},
        {"19 in 20 waited less than", length(s.wait95)},
        {"Longest wait of all", length(s.longest_wait)},
        {"Average queue", give(s.queue, [](double v) { return fixed(v, 2); })},
    };
    if (s.left_waiting > 0) {
        rows.push_back({"Never answered, a day", fixed(s.left_waiting, 1)});
    }
    print_rows(out, rows, 2);
    out << "\nBusy\n";
    rows.clear();
    for (std::size_t a = 0; a < s.busy.size(); ++a) {
        rows.push_back({"  " + scenario.agents[a].name, percent(s.busy[a].mean)});
    }
    print_rows(out, rows, 1);
    out << "\nBy hour\n";
    rows.assign(1, {"  from", "calls", "in time", ""});
    for (std::size_t h = 0; h < s.hours.size(); ++h) {
        rows.push_back({"  " + time_of_day(scenario.opens + static_cast<double>(h) * 3600), fixed(s.hours[h].arrived, 1), percent(s.hours[h].in_time.mean),
                        s.hours[h].in_time.mean < scenario.target_share ? "below target" : ""});
    }
    print_rows(out, rows, 1);
}

void print_staffing(std::ostream& out, const Scenario& scenario, const Staffing& s) {
    out << "To answer " << percent(scenario.target_share) << " within " << length(scenario.target_seconds) << " in every hour\n\n";
    std::vector<std::vector<std::string>> rows{{"from", "calls", "formula", "needed", "in time"}};
    for (std::size_t h = 0; h < s.hours.size(); ++h) {
        const auto& row = s.hours[h];
        rows.push_back({time_of_day(scenario.opens + static_cast<double>(h) * 3600), fixed(row.arrived, 1), std::to_string(row.formula), std::to_string(row.needed), percent(row.in_time.mean)});
    }
    print_rows(out, rows, 1);
    out << "\n" << fixed(s.agent_hours, 1) << " agent hours. ";
    if (s.formula_missed == 0) {
        out << "The formula's numbers would have reached the target too.\n";
    } else {
        out << "With the formula's numbers, " << s.formula_missed << (s.formula_missed == 1 ? " hour" : " hours") << " would miss the target.\n";
    }
}

}  // namespace sim
