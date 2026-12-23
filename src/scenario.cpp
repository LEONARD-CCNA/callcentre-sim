#include "scenario.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <istream>

namespace sim {

namespace {

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

/// Reads 08:30 as seconds after midnight.
double clock_time(const std::string& text) {
    const auto colon = text.find(':');
    if (colon != std::string::npos) {
        const double hour = parse_number(text.substr(0, colon)), minute = parse_number(text.substr(colon + 1));
        if (hour <= 24 && minute < 60 && hour * 60 + minute <= 24 * 60) {
            return hour * 3600 + minute * 60;
        }
    }
    throw BadInput{"\"" + text + "\" is not a time of day, such as 08:30"};
}

Duty clock_range(const std::string& text) {
    const auto dash = text.find('-');
    if (dash == std::string::npos) {
        throw BadInput{"\"" + text + "\" should be two times of day, such as 08:00-17:00"};
    }
    const Duty range{clock_time(text.substr(0, dash)), clock_time(text.substr(dash + 1))};
    if (range.from >= range.until) {
        throw BadInput{"\"" + text + "\" ends before it starts"};
    }
    return range;
}

double share(const std::string& text) {
    if (text.empty() || text.back() != '%' || parse_number(text.substr(0, text.size() - 1)) > 100) {
        throw BadInput{"\"" + text + "\" should be a percentage, such as 80%"};
    }
    return parse_number(text.substr(0, text.size() - 1)) / 100;
}

struct Team {
    std::string name;
    std::size_t count = 1;
    std::optional<Distribution> handle;
    std::vector<Duty> duties;
};

}  // namespace

std::size_t Scenario::hours() const {
    return static_cast<std::size_t>(std::ceil(length() / 3600 - 1e-9));
}

Scenario read_scenario(std::istream& in) {
    Scenario s;
    std::vector<Team> teams;
    std::string section, line;
    double steady = -1;
    for (int number = 1; std::getline(in, line); ++number) {
        line = trim(line.substr(0, line.find('#')));
        if (line.empty()) {
            continue;
        }
        try {
            if (line.front() == '[') {
                if (line.back() != ']') {
                    throw BadInput{"the ] is missing"};
                }
                section = trim(line.substr(1, line.size() - 2));
                if (section.starts_with("agent ")) {
                    teams.push_back({trim(section.substr(6)), 1, {}, {}});
                    section = "agent";
                } else if (section != "calls" && section != "target" && section != "staff" && section != "day") {
                    throw BadInput{"there is no section called [" + section + "]"};
                }
                continue;
            }
            const auto equals = line.find('=');
            const std::string key = section + "." + trim(line.substr(0, equals));
            const std::string value = equals == std::string::npos ? "" : trim(line.substr(equals + 1));
            if (value.empty()) {
                throw BadInput{"write it as name = value"};
            }
            if (key == "day.open") {
                const Duty open = clock_range(value);
                s.opens = open.from;
                s.closes = open.until;
            } else if (key == "calls.per_hour") {
                s.per_hour.clear();
                for (const auto& word : words(value)) {
                    s.per_hour.push_back(parse_number(word));
                }
                steady = s.per_hour.size() == 1 ? s.per_hour[0] : -1;
            } else if (key == "calls.gaps") {
                s.gaps = Distribution::parse(value);
            } else if (key == "calls.patience") {
                s.patience = Distribution::parse(value);
            } else if (key == "agent.handle") {
                teams.back().handle = Distribution::parse(value);
            } else if (key == "agent.count") {
                const double count = parse_number(value);
                if (count < 1 || count > 1000 || count != std::floor(count)) {
                    throw BadInput{"the count has to be a whole number from 1 to 1000"};
                }
                teams.back().count = static_cast<std::size_t>(count);
            } else if (key == "agent.shift") {
                for (const auto& word : words(value)) {
                    teams.back().duties.push_back(clock_range(word));
                }
            } else if (key == "agent.pick" || key == "calls.pick") {
                if (value != "fastest" && value != "longest idle") {
                    throw BadInput{"pick is either fastest or longest idle"};
                }
                s.pick = value == "fastest" ? Pick::fastest : Pick::longest_idle;
            } else if (key == "target.within") {
                s.target_seconds = parse_duration(value);
            } else if (key == "target.share") {
                s.target_share = share(value);
            } else if (key == "staff.handle") {
                s.typical = Distribution::parse(value);
            } else {
                throw BadInput{"there is no setting called " + trim(line.substr(0, equals)) + (section.empty() ? " before the first section" : " in [" + section + "]")};
            }
        } catch (const BadInput& e) {
            throw BadInput{"line " + std::to_string(number) + ": " + e.message};
        }
    }

    if (s.closes <= s.opens) {
        throw BadInput{"[day] needs open = 08:00-17:00, or the hours you want"};
    }
    if (s.per_hour.empty() == !s.gaps) {
        throw BadInput{"[calls] needs either per_hour or gaps"};
    }
    if (steady >= 0) {
        s.per_hour.assign(s.hours(), steady);
    }
    if (!s.gaps && s.per_hour.size() != s.hours()) {
        throw BadInput{"per_hour has " + std::to_string(s.per_hour.size()) + " numbers and the day has " + std::to_string(s.hours()) + " hours"};
    }
    for (Team& team : teams) {
        if (!team.handle) {
            throw BadInput{"[agent " + team.name + "] needs handle, the time a call takes"};
        }
        if (team.duties.empty()) {
            team.duties.push_back({s.opens, s.closes});
        }
        std::ranges::sort(team.duties, {}, &Duty::from);
        for (std::size_t i = 0; i < team.duties.size(); ++i) {
            Duty& duty = team.duties[i];
            if (duty.from < s.opens || duty.until > s.closes || (i > 0 && duty.from < team.duties[i - 1].until)) {
                throw BadInput{"the shifts of [agent " + team.name + "] overlap or go outside the day"};
            }
        }
        for (Duty& duty : team.duties) {
            duty = {duty.from - s.opens, duty.until - s.opens};
        }
        for (std::size_t i = 0; i < team.count; ++i) {
            s.agents.push_back({team.count == 1 ? team.name : team.name + " " + std::to_string(i + 1), *team.handle, team.duties});
        }
    }
    return s;
}

Scenario load_scenario(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw BadInput{"There is no file called " + path};
    }
    try {
        return read_scenario(in);
    } catch (const BadInput& e) {
        throw BadInput{path + ", " + e.message};
    }
}

}  // namespace sim
