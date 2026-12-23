#include <cmath>
#include <functional>
#include <iostream>
#include <numeric>
#include <sstream>

#include "print.h"

using namespace sim;

namespace {

int checks = 0, failures = 0;

void check(bool ok, const char* what, int line, const std::string& detail = "") {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "line " << line << ": " << what << (detail.empty() ? "" : " - " + detail) << '\n';
    }
}
#define CHECK(condition) check((condition), #condition, __LINE__)
#define NEAR(value, wanted, within) \
    check(std::abs((value) - (wanted)) <= (within), #value " near " #wanted, __LINE__, std::to_string(value) + " and " + std::to_string(wanted))

Scenario scenario(const std::string& text) {
    std::istringstream in(text);
    return read_scenario(in);
}

std::string refused(const std::function<void()>& work) {
    try {
        work();
    } catch (const BadInput& e) {
        return e.message;
    }
    return "";
}

void distributions() {
    for (const char* text : {"constant 90s", "exponential 3m", "uniform 1m 4m", "lognormal 4m 2m", "table 1m:30% 2m:50% 10m:20%"}) {
        const auto d = Distribution::parse(text);
        double sum = 0, before = 0;
        const int steps = 200'000;
        bool rises = true;  // or a slower agent could be quicker at some calls
        for (int i = 0; i < steps; ++i) {
            const double value = d.at((i + 0.5) / steps, 0);
            rises = rises && value >= before;
            before = value;
            sum += value;
        }
        CHECK(rises);
        NEAR(sum / steps, d.mean(), d.mean() * 0.001);
    }
    NEAR(Distribution::parse("lognormal 4m 2m").at(0.5, 0), 240 / std::sqrt(1.25), 1e-6);
    // The upper 2.5% of a normal curve starts 1.959964 deviations out.
    NEAR(std::log(Distribution(LogNormal{1, 1}).at(0.975, 0) / Distribution(LogNormal{1, 1}).at(0.5, 0)) / std::sqrt(std::log(2)), 1.959963985, 1e-8);
    const auto list = Distribution::parse("list 1m 90s 0.5h");
    CHECK(list.at(0.9, 0) == 60 && list.at(0.1, 1) == 90 && list.at(0, 2) == 1800 && list.at(0, 3) == 60);

    Stream a(5), b(5), c(6);
    CHECK(a.next() == b.next());
    CHECK(a.next() != c.next());
    Stream many(1);
    double sum = 0;
    bool inside = true;
    for (int i = 0; i < 100'000; ++i) {
        const double u = many.next();
        inside = inside && u >= 0 && u < 1;
        sum += u;
    }
    CHECK(inside);
    NEAR(sum / 100'000, 0.5, 0.003);

    CHECK(refused([] { Distribution::parse("exponential"); }) == "\"exponential\" needs 1 time after it");
    CHECK(refused([] { Distribution::parse("exponential 0m"); }) == "the times in \"exponential 0m\" have to be above 0");
    CHECK(refused([] { Distribution::parse("uniform 3m 2m"); }).find("the shorter time comes first") != std::string::npos);
    CHECK(refused([] { Distribution::parse("table 1m:30% 2m:50%"); }) == "the chances in a table have to add up to 100%");
    CHECK(refused([] { Distribution::parse("constant 5x"); }) == "\"5x\" is not a number of 0 or more");
    CHECK(refused([] { Distribution::parse("sometimes 5m"); }).starts_with("\"sometimes 5m\" should be constant"));
}

void statistics() {
    // From printed tables of Erlang's formula: 10 agents and a load of 8.
    NEAR(erlang_c(10, 8), 0.4092, 0.0001);
    NEAR(erlang_c(1, 0.5), 0.5, 1e-12);
    NEAR(erlang_wait(1, 0.5, 60), 60, 1e-9);
    CHECK(erlang_c(3, 3) == 1);
    CHECK(erlang_agents(0, 60, 20, 0.8) == 0);
    const std::size_t agents = erlang_agents(10, 180, 20, 0.8);
    CHECK(erlang_in_time(agents, 10, 180, 20) >= 0.8 && erlang_in_time(agents - 1, 10, 180, 20) < 0.8);

    NEAR(student_t95(4), 2.776, 1e-9);
    NEAR(student_t95(40), 2.0211, 0.0002);
    const auto e = estimate({2, 4, 4, 4, 5, 5, 7, 9});
    NEAR(e.mean, 5.0, 1e-12);
    NEAR(e.margin, 2.365 * std::sqrt(32.0 / 7 / 8), 1e-9);
    CHECK(estimate({}).mean == 0 && estimate({3}).margin == 0);
    CHECK(percentile({5, 1, 4, 2, 3}, 0.5) == 3 && percentile({5, 1, 4, 2, 3}, 0.95) == 5 && percentile({}, 0.5) == 0);
}

const std::string by_hand = R"(
[day]
open = 09:00-09:20
[calls]
gaps = list 2m 1m 1m 4m 3m 2m 30m
[agent Quick]
handle = list 3m 2m 4m 2m 3m 2m
[agent Steady]
handle = list 5m 4m 6m 3m 5m 4m
)";

void worked_by_hand() {
    std::vector<Snapshot> seen;
    const auto s = scenario(by_hand);
    const Day day = play(s, 1, [&](const Snapshot& now) { seen.push_back(now); return true; });
    std::string events;
    for (const auto& now : seen) {
        events += now.event + " " + std::to_string(static_cast<int>(now.clock / 60)) + "|";
    }
    CHECK(events == "call 1 2|call 2 3|call 3 4|Quick done 5|Steady done 7|call 4 8|Quick done 9|call 5 11|Steady done 11|call 6 13|Quick done 14|Steady done 17|");
    CHECK(seen[2].waiting == 1 && seen[2].busy == 2 && seen[2].future.size() == 3 && seen[2].totals.busy[0] == 120 && seen[2].totals.busy[1] == 60);
    CHECK(seen[3].waiting == 0 && seen[3].totals.waited == 60 && seen[3].totals.queue_area == 60);
    CHECK(day.totals.arrived == 6 && day.totals.answered == 6 && day.totals.in_time == 5 && day.totals.longest_wait == 60);
    CHECK(day.totals.busy[0] == 10 * 60 && day.totals.busy[1] == 11 * 60 && day.totals.on_duty[0] == 20 * 60);
}

void who_answers() {
    const std::string text = "[day]\nopen = 09:00-10:00\n[calls]\ngaps = list 10m 10m 10m 60m\npick = PICK\n[agent Slow]\nhandle = constant 4m\n[agent Fast]\nhandle = constant 2m\n";
    const auto with = [&](const std::string& pick) { return play(scenario(std::string(text).replace(text.find("PICK"), 4, pick)), 1).totals.busy; };
    CHECK(with("fastest") == (std::vector<double>{0, 360}));
    CHECK(with("longest idle") == (std::vector<double>{480, 120}));
}

void shifts() {
    // The one agent has a break from 09:10 to 09:20, takes a call at 09:09 and finishes it at 09:14.
    auto s = scenario("[day]\nopen = 09:00-09:30\n[calls]\ngaps = list 9m 2m 60m\n[agent A]\nhandle = constant 5m\nshift = 09:00-09:10 09:20-09:30\n");
    Day day = play(s, 1);
    CHECK(day.totals.answered == 2 && day.totals.longest_wait == 9 * 60 && day.totals.on_duty[0] == 20 * 60 && day.totals.busy[0] == 10 * 60);
    // Nobody stays to the end, so the second call is never answered.
    s = scenario("[day]\nopen = 09:00-09:30\n[calls]\ngaps = list 9m 2m 60m\n[agent A]\nhandle = constant 5m\nshift = 09:00-09:10\n");
    day = play(s, 1);
    CHECK(day.totals.answered == 1 && day.totals.left_waiting == 1);
    // A call that is waiting when the doors close is still answered.
    s = scenario("[day]\nopen = 09:00-09:30\n[calls]\ngaps = list 28m 1m 60m\n[agent A]\nhandle = constant 5m\n");
    day = play(s, 1);
    CHECK(day.totals.answered == 2 && day.totals.clock == 38 * 60 && day.totals.on_duty[0] == 38 * 60);
}

/// Long days with one kind of agent, where the right answer is known from theory.
void agrees_with_theory() {
    const auto steady = [](const std::string& agents, const std::string& handle, const std::string& more = "") {
        return play_days(scenario("[day]\nopen = 00:00-24:00\n[calls]\nper_hour = 48\n" + more + "[agent A]\ncount = " + agents + "\nhandle = " + handle + "\n[target]\nwithin = 20s\n"), 300, 7);
    };
    const Study four = steady("4", "exponential 3m");  // a load of 2.4
    NEAR(four.wait.mean, erlang_wait(4, 2.4, 180), 0.03 * erlang_wait(4, 2.4, 180));
    NEAR(four.in_time.mean, erlang_in_time(4, 2.4, 180, 20), 0.005);
    NEAR(four.busy[0].mean + four.busy[1].mean + four.busy[2].mean + four.busy[3].mean, 2.4, 0.02);
    NEAR(four.arrived.mean, 1152.0, 6);

    const Study one = steady("1", "constant 1m");  // Pollaczek and Khinchine: load 0.8, handled in exactly a minute
    NEAR(one.wait.mean, 0.8 * 60 / (2 * 0.2), 4);

    // When patience is exponential, callers give up at the length of the queue divided by the average patience.
    const Study impatient = steady("2", "exponential 3m", "patience = exponential 2m\n");
    NEAR(impatient.gave_up.mean * impatient.arrived.mean / 24, impatient.queue.mean / (2.0 / 60), 0.02 * impatient.queue.mean * 30);
}

void nothing_gets_lost() {
    const auto s = load_scenario(SCENARIOS "/helpdesk.ini");
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        double clock = 0;
        bool in_order = true, sane = true;
        const Day day = play(s, seed, [&](const Snapshot& now) {
            in_order = in_order && now.clock >= clock && (now.future.empty() || now.future[0].time >= now.clock);
            clock = now.clock;
            sane = sane && now.busy <= 2 && now.totals.arrived == now.totals.answered + now.totals.gave_up + now.waiting;
            return true;
        });
        CHECK(in_order);
        CHECK(sane);
        CHECK(day.totals.arrived == day.totals.answered + day.totals.gave_up + day.totals.left_waiting);
        CHECK(day.waits.size() == day.totals.answered);
        std::size_t by_hour = 0, in_time = 0;
        for (const Hour& hour : day.hours) {
            by_hour += hour.arrived;
            in_time += hour.in_time;
        }
        CHECK(by_hour == day.totals.arrived && in_time == day.totals.in_time);
        const Day again = play(s, seed);
        CHECK(again.waits == day.waits && again.totals.queue_area == day.totals.queue_area);
    }
    // Little's law, exactly: with nobody giving up, the area under the queue is the time that people waited.
    auto patient = s;
    patient.patience.reset();
    const Day day = play(patient, 3);
    CHECK(day.totals.waited > 0);
    NEAR(day.totals.queue_area, day.totals.waited, 1e-6);
}

void staffing() {
    auto s = scenario("[day]\nopen = 08:00-12:30\n[calls]\nper_hour = 20 60 50 10 5\npatience = exponential 5m\n[target]\nwithin = 30s\nshare = 75%\n[staff]\nhandle = exponential 3m\n");
    const Staffing found = find_staffing(s, 100, 3);
    CHECK(found.hours.size() == 5);
    double hours = 0;
    for (std::size_t i = 0; i < found.hours.size(); ++i) {
        CHECK(found.hours[i].in_time.mean >= 0.75);
        hours += static_cast<double>(found.hours[i].needed) * (i == 4 ? 0.5 : 1);
    }
    NEAR(found.agent_hours, hours, 1e-9);
    CHECK(found.hours[1].needed > found.hours[0].needed);
    CHECK(refused([&] { s.typical.reset(); find_staffing(s, 10, 1); }).starts_with("[staff] needs handle"));
}

void mistakes_are_explained() {
    const std::string day = "[day]\nopen = 09:00-11:00\n";
    CHECK(refused([&] { scenario(day + "[calls]\nper_hour = 5 6 7\n"); }) == "per_hour has 3 numbers and the day has 2 hours");
    CHECK(refused([&] { scenario(day + "[calls]\nper_hour = five\n"); }) == "line 4: \"five\" is not a number of 0 or more");
    CHECK(refused([&] { scenario(day + "[calls]\nspeed = 3\n"); }) == "line 4: there is no setting called speed in [calls]");
    CHECK(refused([&] { scenario(day + "[cals]\n"); }) == "line 3: there is no section called [cals]");
    CHECK(refused([&] { scenario(day); }) == "[calls] needs either per_hour or gaps");
    CHECK(refused([&] { scenario("[calls]\nper_hour = 5\n"); }) == "[day] needs open = 08:00-17:00, or the hours you want");
    CHECK(refused([&] { scenario(day + "[calls]\nper_hour = 5\n[agent A]\n"); }) == "[agent A] needs handle, the time a call takes");
    CHECK(refused([&] { scenario(day + "[calls]\nper_hour = 5\n[agent A]\nhandle = constant 1m\nshift = 08:00-10:00\n"); }).starts_with("the shifts of [agent A] overlap"));
    CHECK(refused([&] { scenario("[day]\nopen = 11:00-09:00\n"); }) == "line 2: \"11:00-09:00\" ends before it starts");
    CHECK(refused([&] { load_scenario("nowhere.ini"); }) == "There is no file called nowhere.ini");
}

void printing() {
    std::ostringstream out;
    print_table(out, scenario(by_hand), 1, 3);
    CHECK(out.str().find("call 3   4.00        1     2         2    0.00        0.00       3.00    Quick done 5.00, Steady done 7.00, call 4 8.00\n") != std::string::npos);
    std::ostringstream run;
    const auto s = load_scenario(SCENARIOS "/helpdesk.ini");
    print_study(run, s, play_days(s, 20, 1));
    CHECK(run.str().find("20 days, 08:00 to 17:00") == 0 && run.str().find("Baraka") != std::string::npos);
}

}  // namespace

int main() {
    distributions();
    statistics();
    worked_by_hand();
    who_answers();
    shifts();
    agrees_with_theory();
    nothing_gets_lost();
    staffing();
    mistakes_are_explained();
    printing();
    std::cout << checks - failures << " of " << checks << " checks passed\n";
    return failures ? 1 : 0;
}
