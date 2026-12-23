#include <iostream>
#include <string>
#include <vector>

#include "print.h"

namespace {

constexpr const char* help = R"(callcentre: a call centre, played event by event

  callcentre run <scenario> [--days 200] [--seed 1]      waits, queues and how busy each agent is
  callcentre staff <scenario> [--days 200] [--seed 1]    how many agents each hour needs
  callcentre table <scenario> [--events 20] [--seed 1]   one day, a row for each event. Times are in minutes
)";

std::uint64_t whole(const std::string& text, std::uint64_t most) {
    const double value = sim::parse_number(text);
    if (value < 1 || value > static_cast<double>(most) || value != static_cast<double>(static_cast<std::uint64_t>(value))) {
        throw sim::BadInput{text + " should be a whole number from 1 to " + std::to_string(most)};
    }
    return static_cast<std::uint64_t>(value);
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    std::uint64_t days = 200, seed = 1, events = 20;
    if (args.size() < 2 || args.size() % 2 != 0) {
        std::cerr << help;
        return 2;
    }
    try {
        for (std::size_t i = 2; i < args.size(); i += 2) {
            if (args[i] == "--days") {
                days = whole(args[i + 1], 100'000);
            } else if (args[i] == "--seed") {
                seed = whole(args[i + 1], 1'000'000'000);
            } else if (args[i] == "--events") {
                events = whole(args[i + 1], 100'000);
            } else {
                std::cerr << help;
                return 2;
            }
        }
        const sim::Scenario scenario = sim::load_scenario(args[1]);
        if (args[0] != "staff" && scenario.agents.empty()) {
            throw sim::BadInput{args[1] + " has no [agent ...] section"};
        }
        if (args[0] == "run") {
            sim::print_study(std::cout, scenario, sim::play_days(scenario, days, seed));
        } else if (args[0] == "table") {
            sim::print_table(std::cout, scenario, seed, events);
        } else if (args[0] == "staff") {
            sim::print_staffing(std::cout, scenario, sim::find_staffing(scenario, days, seed));
        } else {
            std::cerr << help;
            return 2;
        }
    } catch (const sim::BadInput& e) {
        std::cerr << e.message << ".\n";
        return 1;
    }
}
