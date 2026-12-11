#include "drain/engine.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace drain {
namespace {

bool same_time(double a, double b) {
    const double scale = std::max({1.0, std::abs(a), std::abs(b)});
    return std::abs(a - b) <= 8 * std::numeric_limits<double>::epsilon() * scale;
}

class Calendar {
public:
    explicit Calendar(double period) : period_(period) {}

    double target(double end) const {
        const double next = static_cast<double>(serial_) * period_;
        return same_time(end, next) ? end : std::min(next, end);
    }

    void visited(double now) {
        const double next = static_cast<double>(serial_) * period_;
        if (same_time(now, next)) {
            ++serial_;
        }
    }
private:
    double period_;
    Index serial_{1};
};

// Cup window seams are step alignment milestones only; they never trigger
// site observations, which keep their own calendar.
class CupSchedule {
public:
    explicit CupSchedule(const std::vector<Cup>& cups) {
        for (const auto& cup : cups) {
            marks_.push_back(cup.start);
            marks_.push_back(cup.end);
        }
        std::sort(marks_.begin(), marks_.end());
        marks_.erase(std::unique(marks_.begin(), marks_.end()), marks_.end());
    }

    double target(double now, double cap) {
        while (cursor_ < marks_.size() &&
               (marks_[cursor_] <= now || same_time(marks_[cursor_], now))) {
            ++cursor_;
        }
        if (cursor_ < marks_.size() && marks_[cursor_] < cap && !same_time(marks_[cursor_], cap)) {
            return marks_[cursor_];
        }
        return cap;
    }
private:
    std::vector<double> marks_;
    Index cursor_{};
};

void checked(const Closure& c) {
    const double scale = std::max({1.0, c.initial, c.supplied, c.received, c.stored});
    if (!std::isfinite(c.error) || std::abs(c.error) > 5e-10 * scale) {
        throw std::runtime_error("rehearsal mass closure exceeded its tolerance");
    }
}

class Rehearsal {
public:
    explicit Rehearsal(const Scenario& scenario) : s_(scenario), current_(initial_field(scenario)),
        integrator_(scenario), book_(scenario, current_), observer_(scenario),
        calendar_(scenario.sample_period), cups_(scenario), marks_(scenario.cups) {
        observer_.capture(0, current_);
    }

    Result run() {
        Result result;
        result.cells = s_.cells;
        for (const auto& phase : s_.phases) {
            const Index before = steps_;
            run_phase(phase);
            const auto balance = book_.close(current_);
            checked(balance);
            verify_segment(phase, result.phases.empty() ? nullptr : &result.phases.back());
            result.phases.push_back({phase.end, steps_ - before, balance, book_.nodes()});
        }
        result.steps = steps_;
        result.time = time_;
        result.balance = book_.close(current_);
        result.totals = book_.nodes();
        result.cups = cups_.collect(time_);
        result.series = observer_.take_series();
        result.inventory = book_.reach_inventory(current_);
        result.final_state = std::move(current_);
        return result;
    }

private:
    const Scenario& s_;
    Field current_;
    Integrator integrator_;
    Account book_;
    Observer observer_;
    Calendar calendar_;
    CupLedger cups_;
    CupSchedule marks_;
    Index steps_{};
    double time_{};

    void advance_to(const Phase& phase, double target, double limit) {
        while (time_ < target) {
            if (steps_ == s_.max_steps) {
                throw std::runtime_error("global step budget exhausted before requested end");
            }
            const double remaining = target - time_;
            const double dt = std::min(remaining, limit);
            if (!(time_ + dt > time_)) {
                throw std::runtime_error("stable time step cannot advance the simulation clock");
            }
            const double begin = time_;
            const auto& moved = integrator_.step(current_, phase, dt);
            book_.advance(moved);
            ++steps_;
            time_ = dt == remaining ? target : time_ + dt;
            cups_.advance(begin, time_, moved);
        }
    }

    void verify_segment(const Phase& phase, const PhaseResult* previous) const {
        const auto current = book_.nodes();
        if (previous && current.size() != previous->totals.size()) {
            throw std::logic_error("boundary ledger resized during rehearsal");
        }
        const double duration = phase.end - (previous ? previous->end : 0);
        for (Index i = 0; i < s_.nodes.size(); ++i) {
            const NodeTotal old = previous ? previous->totals[i] : NodeTotal{};
            if (current[i].received < old.received - 1e-12) {
                throw std::runtime_error("nonmonotonic outlet mass at " + s_.nodes[i].id);
            }
            if (s_.nodes[i].role != Role::inlet) {
                continue;
            }
            double water = 0;
            for (const auto edge : s_.nodes[i].outgoing) {
                water += phase.flow[edge];
            }
            const double supplied = current[i].supplied - old.supplied;
            const double expected = water * duration * phase.source[i];
            const double tolerance = 5e-10 * std::max({1.0, expected, current[i].supplied});
            if (std::abs(supplied - expected) > tolerance) {
                throw std::runtime_error("inlet receipt does not integrate the declared phase at " + s_.nodes[i].id);
            }
        }
    }

    void run_phase(const Phase& phase) {
        const double limit = integrator_.step_limit(phase);
        while (time_ < phase.end) {
            const double milestone = s_.sites.empty() ? phase.end : calendar_.target(phase.end);
            while (time_ < milestone) {
                advance_to(phase, marks_.target(time_, milestone), limit);
            }
            observer_.capture(milestone, current_);
            calendar_.visited(milestone);
        }
    }
};

} // namespace

Result rehearse(const Scenario& scenario) {
    return Rehearsal(scenario).run();
}

} // namespace drain
