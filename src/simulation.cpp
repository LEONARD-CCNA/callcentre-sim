#include "simulation.h"

#include <algorithm>
#include <deque>
#include <limits>
#include <optional>

namespace sim {

namespace {

constexpr double never = std::numeric_limits<double>::infinity();
constexpr std::size_t nobody = std::numeric_limits<std::size_t>::max();

bool later(const Event& a, const Event& b) {
    return a.time != b.time ? a.time > b.time : a.order > b.order;
}

struct Call {
    double arrived;
    double difficulty;  // between 0 and 1. The same call takes longer with a slower agent.
    bool waiting = true;
};

struct Desk {
    bool on_duty = false;
    std::size_t call = nobody;
    double since = 0;  // when this agent last became free, or came on duty
    double busy_from = 0, duty_from = 0;
};

class Simulation {
public:
    Simulation(const Scenario& scenario, std::uint64_t seed, const Watcher& watch)
        : s_(scenario), watch_(watch), arrivals_(mix(seed, 1)), difficulty_(mix(seed, 2)), patience_(mix(seed, 3)), desks_(scenario.agents.size()) {
        day_.hours.resize(s_.hours());
        day_.totals.busy.resize(desks_.size());
        day_.totals.on_duty.resize(desks_.size());
        for (std::size_t a = 0; a < desks_.size(); ++a) {
            for (const Duty& duty : s_.agents[a].duties) {
                if (duty.from == 0) {
                    desks_[a].on_duty = true;  // here when the doors open, so it needs no event
                } else {
                    plan(duty.from, Kind::duty_starts, a);
                }
                if (duty.until < s_.length()) {  // the last shift stays until the queue is empty
                    plan(duty.until, Kind::duty_ends, a);
                }
            }
        }
        plan_arrival();
    }

    Day run() {
        while (!future_.empty()) {
            if (future_.size() == static_cast<std::size_t>(ghosts_)) {
                break;  // only callers who have been answered already are left to "give up"
            }
            const Event event = take();
            if (is_ghost(event)) {
                --ghosts_;
                continue;
            }
            if (clock_ >= s_.length() && waiting_ == 0 && busy_ == 0 && event.kind != Kind::arrival) {
                break;
            }
            advance(event.time);
            const std::string name = watch_ ? label(s_, event) : "";
            happen(event);
            if (watch_ && !watch_(look(name))) {
                break;
            }
        }
        for (std::size_t a = 0; a < desks_.size(); ++a) {
            if (desks_[a].on_duty) {
                day_.totals.on_duty[a] += std::max(clock_, s_.length()) - desks_[a].duty_from;
            }
        }
        day_.totals.left_waiting = waiting_;
        return std::move(day_);
    }

private:
    void plan(double time, Kind kind, std::size_t who) {
        if (time < never) {
            future_.push_back({time, order_++, kind, who});
            std::ranges::push_heap(future_, later);
        }
    }

    Event take() {
        std::ranges::pop_heap(future_, later);
        const Event next = future_.back();
        future_.pop_back();
        return next;
    }

    /// A caller who has been answered still has a plan to give up. Taking it out of the middle of the list would be
    /// slow, so it is passed over when it comes up.
    bool is_ghost(const Event& event) const { return event.kind == Kind::give_up && !calls_[event.who].waiting; }

    void advance(double time) {
        day_.totals.queue_area += static_cast<double>(waiting_) * (time - clock_);
        clock_ = time;
        day_.totals.clock = time;
    }

    void happen(const Event& event) {
        switch (event.kind) {
            case Kind::arrival: arrive(event.who); break;
            case Kind::finish: finish(event.who); break;
            case Kind::give_up: give_up(event.who); break;
            case Kind::duty_starts:
                desks_[event.who].on_duty = true;
                desks_[event.who].since = desks_[event.who].duty_from = clock_;
                answer_waiting();
                break;
            case Kind::duty_ends:  // a call that has begun is finished first
                desks_[event.who].on_duty = false;
                day_.totals.on_duty[event.who] += clock_ - desks_[event.who].duty_from;
                break;
        }
    }

    void plan_arrival() {
        double time = clock_;
        if (s_.gaps) {
            time += s_.gaps->at(arrivals_.next(), calls_.size());
        } else {
            // Between calls passes one unit of "expected calls" on average. A busy hour uses it up faster.
            double left = Distribution(Exponential{1}).at(arrivals_.next(), 0);
            for (std::size_t hour = static_cast<std::size_t>(time / 3600);; ++hour) {
                if (hour >= s_.per_hour.size()) {
                    return;
                }
                const double end = static_cast<double>(hour + 1) * 3600, rate = s_.per_hour[hour] / 3600;
                if (rate * (end - time) > left) {
                    time += left / rate;
                    break;
                }
                left -= rate * (end - time);
                time = end;
            }
        }
        if (time < s_.length()) {
            calls_.push_back({time, difficulty_.next()});
            plan(time, Kind::arrival, calls_.size() - 1);
        }
    }

    Hour& hour_of(const Call& call) { return day_.hours[static_cast<std::size_t>(call.arrived / 3600)]; }

    void arrive(std::size_t call) {
        ++day_.totals.arrived;
        ++hour_of(calls_[call]).arrived;
        plan_arrival();
        const double patience = patience_.next();
        if (const std::size_t agent = free_agent(); agent != nobody) {
            answer(call, agent);
        } else {
            queue_.push_back(call);
            ++waiting_;
            if (s_.patience) {
                plan(clock_ + s_.patience->at(patience, call), Kind::give_up, call);
            }
        }
    }

    std::size_t free_agent() const {
        std::size_t best = nobody;
        for (std::size_t a = 0; a < desks_.size(); ++a) {
            if (!desks_[a].on_duty || desks_[a].call != nobody) {
                continue;
            }
            if (best == nobody || (s_.pick == Pick::fastest ? s_.agents[a].handle.mean() < s_.agents[best].handle.mean() : desks_[a].since < desks_[best].since)) {
                best = a;
            }
        }
        return best;
    }

    void answer(std::size_t call, std::size_t agent) {
        Call& c = calls_[call];
        c.waiting = false;
        const double wait = clock_ - c.arrived;
        day_.waits.push_back(wait);
        day_.totals.waited += wait;
        day_.totals.longest_wait = std::max(day_.totals.longest_wait, wait);
        ++day_.totals.answered;
        if (wait <= s_.target_seconds) {
            ++day_.totals.in_time;
            ++hour_of(c).in_time;
        }
        desks_[agent].call = call;
        desks_[agent].busy_from = clock_;
        ++busy_;
        plan(clock_ + s_.agents[agent].handle.at(c.difficulty, call), Kind::finish, agent);
    }

    void finish(std::size_t agent) {
        Desk& desk = desks_[agent];
        day_.totals.busy[agent] += clock_ - desk.busy_from;
        desk.call = nobody;
        desk.since = clock_;
        --busy_;
        answer_waiting();
    }

    void answer_waiting() {
        while (waiting_ > 0) {
            const std::size_t agent = free_agent();
            if (agent == nobody) {
                return;
            }
            while (!calls_[queue_.front()].waiting) {
                queue_.pop_front();  // gave up
            }
            const std::size_t call = queue_.front();
            queue_.pop_front();
            --waiting_;
            ghosts_ += s_.patience ? 1 : 0;
            answer(call, agent);
        }
    }

    void give_up(std::size_t call) {
        calls_[call].waiting = false;
        --waiting_;
        ++day_.totals.gave_up;
        ++hour_of(calls_[call]).gave_up;
    }

    Snapshot look(const std::string& name) const {
        Snapshot now{clock_, name, waiting_, busy_, future_, day_.totals};
        std::erase_if(now.future, [&](const Event& e) { return is_ghost(e); });
        std::ranges::sort(now.future, [](const Event& a, const Event& b) { return later(b, a); });
        for (std::size_t a = 0; a < desks_.size(); ++a) {
            if (desks_[a].call != nobody) {
                now.totals.busy[a] += clock_ - desks_[a].busy_from;  // the part of this call so far
            }
        }
        return now;
    }

    const Scenario& s_;
    const Watcher& watch_;
    Stream arrivals_, difficulty_, patience_;
    std::vector<Desk> desks_;
    std::vector<Call> calls_;
    std::deque<std::size_t> queue_;
    std::vector<Event> future_;  // a heap with the soonest event on top
    std::uint64_t order_ = 0;
    double clock_ = 0;
    std::size_t waiting_ = 0, busy_ = 0;
    std::ptrdiff_t ghosts_ = 0;
    Day day_;
};

}  // namespace

std::string label(const Scenario& scenario, const Event& event) {
    switch (event.kind) {
        case Kind::arrival: return "call " + std::to_string(event.who + 1);
        case Kind::finish: return scenario.agents[event.who].name + " done";
        case Kind::give_up: return "call " + std::to_string(event.who + 1) + " gives up";
        case Kind::duty_starts: return scenario.agents[event.who].name + " starts";
        case Kind::duty_ends: return scenario.agents[event.who].name + " leaves";
    }
    return "";
}

Day play(const Scenario& scenario, std::uint64_t seed, const Watcher& watch) {
    return Simulation(scenario, seed, watch).run();
}

}  // namespace sim
