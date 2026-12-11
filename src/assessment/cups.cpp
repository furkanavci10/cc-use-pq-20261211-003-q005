#include "drain/engine.hpp"

#include <algorithm>
#include <cmath>

namespace drain {

CupLedger::CupLedger(const Scenario& scenario) : scenario_(scenario), masses_(scenario.cups.size()) {}

void CupLedger::advance(double begin, double end, const Exchange& exchange) {
    if (!std::isfinite(begin) || !std::isfinite(end) || !(end > begin)) {
        throw std::logic_error("cup ledger requires an increasing time span");
    }
    if (exchange.outlet.size() != scenario_.nodes.size()) {
        throw std::logic_error("boundary summary does not match node count");
    }
    const double span = end - begin;
    for (Index i = 0; i < scenario_.cups.size(); ++i) {
        const auto& cup = scenario_.cups[i];
        const double mass = exchange.outlet[cup.outlet];
        if (mass == 0) {
            continue;
        }
        // Steps align with declared window seams, so coverage is all or nothing;
        // the clamp only absorbs rounding where a seam was merged with a milestone.
        const double overlap = std::min(end, cup.end) - std::max(begin, cup.start);
        if (overlap <= 0) {
            continue;
        }
        double fraction = overlap / span;
        if (fraction > 1 - 1e-12) {
            fraction = 1;
        }
        masses_[i] += fraction * mass;
    }
}

std::vector<CupResult> CupLedger::collect(double end_time) const {
    std::vector<CupResult> settled;
    settled.reserve(scenario_.cups.size());
    for (Index i = 0; i < scenario_.cups.size(); ++i) {
        const auto& cup = scenario_.cups[i];
        settled.push_back({cup.start, cup.end, std::clamp(cup.start, 0.0, end_time),
                           std::clamp(cup.end, 0.0, end_time), masses_[i]});
    }
    return settled;
}

} // namespace drain
