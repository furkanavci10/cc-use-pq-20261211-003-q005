#include "testkit.hpp"

#include <string>
#include <vector>

namespace {

// Pure advection bench: a 0.3 s unit pulse enters at t in [0, 0.3] and the
// arrival at the outlet is known independently as the advective transit
// A*L/q = 1 s, so the pulse crosses the outlet during [1.0, 1.3].
const char* advection_bench = R"(drainage 1
run 0.05 0.4 2000000
node feed inlet
node out outlet
reach main feed out 1000 1 1 0
cup a1 out 0 1.1
cup a2 out 1.1 2
cup b1 out 0 1.2
cup b2 out 1.2 2
cup wide out 0.3 1.1
cup half1 out 0.3 0.7
cup half2 out 0.7 1.1
cup pre out -0.5 1.1
cup post out 1.2 99
cup none out 5 9
cup whole out 0 2
phase 0.3
flow main 1
supply feed 1
end
phase 1.1
flow main 1
supply feed 0
end
phase 2
flow main 1
supply feed 0
end
)";

const char* cup_ids[] = {"a1", "a2", "b1", "b2", "wide", "half1", "half2", "pre", "post", "none", "whole"};

void pulse_windows(const drain::Result& result) {
    const double injected = 0.3;
    check::close(result.balance.supplied, injected, 1e-12, "injected mass is the declared pulse");
    check::close(result.balance.received, injected, 1e-9, "physical outflow matches the injected pulse");
    check::close(result.balance.error, 0, 1e-9 * injected,
                 "outlet ledger closes within a billionth of the injected mass");
    const auto& cups = result.cups;
    check::truth(cups.size() == 11, "one settled row per declared cup");
    // Ideal boxcar reference: outlet sees unit concentration over [1.0, 1.3].
    const double reference[] = {0.1, 0.2, 0.2, 0.1, 0.1, 0, 0.1, 0.1, 0.1, 0, 0.3};
    for (drain::Index i = 0; i < cups.size(); ++i) {
        const double error = cups[i].mass - reference[i];
        std::cout << "cup " << cup_ids[i] << " mass=" << cups[i].mass
            << " reference=" << reference[i] << " error=" << error << '\n';
        check::truth(std::abs(error) <= 0.01 * injected,
                     std::string("cup ") + cup_ids[i] + " within 1% of the injected mass");
    }
    check::truth(cups[2].mass - cups[0].mass > 0.05,
                 "the two switching times take clearly different shares");
    // Adjacent cups rejoin into the physical outlet ledger, counted once.
    check::close(cups[10].mass, result.totals[1].received, 0,
                 "full-run cup reproduces the outlet ledger exactly");
    check::close(cups[0].mass + cups[1].mass, cups[10].mass, 1e-14, "switch at 1.1 partitions the run");
    check::close(cups[2].mass + cups[3].mass, cups[10].mass, 1e-14, "switch at 1.2 partitions the run");
    // Halving a window keeps the same total across the seam.
    check::close(cups[5].mass + cups[6].mass, cups[4].mass, 1e-14, "halved window rejoins");
    check::close(cups[4].mass, cups[0].mass, 1e-14, "window from the diversion seam matches full cup");
    // Windows crossing the run start or end are clipped to the covered span.
    check::close(cups[7].mass, cups[0].mass, 0, "window starting before the run covers from t=0");
    check::close(cups[8].mass, cups[3].mass, 0, "window ending after the run covers to the end");
    check::close(cups[7].covered_start, 0, 0, "pre-run start clipped to the run start");
    check::close(cups[7].covered_end, 1.1, 0, "pre-run window keeps its inner seam");
    check::close(cups[8].covered_start, 1.2, 0, "post-run window keeps its inner seam");
    check::close(cups[8].covered_end, 2, 0, "post-run end clipped to the run end");
    check::close(cups[9].covered_start, 2, 0, "uncovered window clamps to the run end");
    check::close(cups[9].covered_end, 2, 0, "uncovered window has an empty covered span");
    check::close(cups[9].mass, 0, 0, "uncovered window collects nothing");
    check::close(cups[7].start, -0.5, 0, "declared start preserved next to coverage");
    check::close(cups[8].end, 99, 0, "declared end preserved next to coverage");
}

void pulse_report(const drain::Scenario& s, const drain::Result& result) {
    const auto text = check::report(s, result);
    check::truth(text.find("CUPS,id,outlet,start,end,covered_start,covered_end,mass\n") != std::string::npos,
                 "cup section header");
    check::truth(text.find("cup,pre,out,-0.5,1.1,0,1.1,") != std::string::npos,
                 "report clips coverage to the run start");
    check::truth(text.find("cup,post,out,1.2,99,1.2,2,") != std::string::npos,
                 "report clips coverage to the run end");
    check::truth(text.find("cup,none,out,5,9,2,2,0\n") != std::string::npos,
                 "report records empty coverage for an out-of-range window");
    const auto balance = text.find("balance,");
    check::truth(balance != std::string::npos, "ledger row present in the same report");
    double fields[5];
    auto cursor = balance + 8;
    for (double& field : fields) {
        const auto comma = text.find(',', cursor);
        field = std::stod(text.substr(cursor, comma - cursor));
        cursor = comma + 1;
    }
    check::close(fields[0], 0, 0, "reported initial inventory is zero on this bench");
    check::close(fields[1], 0.3, 1e-9, "reported supplied mass is the injected pulse");
    check::close(fields[2], 0.3, 1e-9, "reported received mass is the physical outflow");
    check::close(fields[3], 0, 1e-9, "reported stored mass after the pulse left");
    check::close(fields[4], 0, 1e-9 * 0.3,
                 "reported ledger closure within a billionth of the injected mass");
}

// Branched bench: cups sit on both outlets of a diversion, with seams on the
// phase boundaries and across them, next to the regular monitoring sites.
drain::Scenario diverted() {
    return check::parse(R"(drainage 1
run 0.17 0.4 50000
node feed inlet
node other inlet
node box junction
node A outlet
node B outlet
reach in feed box 60 1 1 0
reach in2 other box 40 1 1 0
reach left box A 48 1 1 0
reach right box B 48 1 1 0
site a left 0.5 0.5
site b right 0.75 0.5
site never right 0.75 7
initial in uniform 2
initial in2 uniform 3
initial left uniform 2.5
initial right uniform 2.5
cup A1 A 0 0.31
cup A2 A 0.31 0.72
cup A3 A 0.72 2
cup Aall A 0 2
cup Ahead A 0 0.5
cup Across A 0.5 1.5
cup Atail A 1.5 2
cup Ball B 0 2
cup Bfirst B 0 0.5
cup Bsecond B 0.5 2
phase 0.31
flow in 1
flow in2 1
flow left 0.75
flow right 1.25
supply feed 2
supply other 3
end
phase 0.72
flow in 0
flow in2 2
flow left 0
flow right 2
supply feed 0
supply other 5
end
phase 2
flow in 1
flow in2 1
flow left 1.5
flow right 0.5
supply feed 1
supply other 1
end
)");
}

void diversion_seams() {
    const auto s = diverted();
    const auto result = drain::rehearse(s);
    const auto& c = result.cups;
    check::truth(c.size() == 10, "one settled row per declared cup");
    const double ledger_a = result.totals[3].received;
    const double ledger_b = result.totals[4].received;
    // Seams on the diversion moments reproduce the per-stage outlet ledger.
    check::close(c[0].mass, result.phases[0].totals[3].received, 0,
                 "cup up to the first seam matches the stage ledger");
    check::close(c[0].mass, 0.75 * 2.5 * 0.31, 1e-12, "first stage keeps its physical caliber");
    check::close(c[1].mass, 0, 0, "stagnant stage collects nothing");
    check::close(c[1].mass, result.phases[1].totals[3].received - result.phases[0].totals[3].received,
                 0, "cup between the seams matches the stage delta");
    check::close(c[0].mass + c[1].mass + c[2].mass, c[3].mass, 1e-12,
                 "adjacent cups rejoin across the diversion seams");
    check::close(c[3].mass, ledger_a, 0, "full-run cup matches the outlet ledger");
    // Overlapping windows on the same outlet are each settled on their own.
    check::close(c[4].mass + c[5].mass + c[6].mass, c[3].mass, 1e-12,
                 "overlapping split around a mid-phase seam rejoins");
    check::truth(c[5].mass > 0, "cup crossing the second diversion moment receives mass");
    check::close(c[7].mass, ledger_b, 0, "second outlet full window matches its ledger");
    check::close(c[8].mass + c[9].mass, c[7].mass, 1e-12,
                 "mid-phase halving rejoins on the second outlet");
    check::truth(c[8].mass != c[9].mass, "uneven shares on either side of the switch");
    // The same mass is booked once in the physical ledger, however many cups see it.
    check::close(result.balance.error, 0, 2e-12, "outlet ledger closure unaffected by the cups");
    // Regular concentration observations keep their own cadence and caliber.
    for (const auto& series : result.series) {
        check::truth(series.readings.size() == 15, "site cadence unchanged by cup windows");
        check::close(series.readings.front().time, 0, 0, "observations still start at zero");
        check::close(series.readings.back().time, 2, 0, "observations still end at the last boundary");
    }
}

const char* cup_base = R"(drainage 1
run 0.5 0.35 1000
node src inlet
node dst outlet
reach r src dst 8 1 1 0
cup c dst 0 1
phase 1
flow r 1
supply src 1
end
)";

std::string replacing(std::string input, const std::string& from, const std::string& to) {
    const auto index = input.find(from);
    check::truth(index != std::string::npos, "cup fixture must contain " + from);
    return input.replace(index, from.size(), to);
}

void invalid_cups() {
    const std::vector<std::pair<std::string, std::string>> edits{
        {"cup c dst 0 1", "cup c src 0 1"},
        {"cup c dst 0 1", "cup c dst 0 1\ncup c dst 0 1"},
        {"cup c dst 0 1", "cup c unknown 0 1"},
        {"cup c dst 0 1", "cup c dst 1 0"},
        {"cup c dst 0 1", "cup c dst 0 0"},
        {"cup c dst 0 1", "cup c dst 0 1e-8"},
        {"cup c dst 0 1", "cup c dst -2e9 1"},
        {"cup c dst 0 1", "cup c dst 0 2e9"},
        {"cup c dst 0 1", "cup c dst 0"},
        {"cup c dst 0 1", "cup c dst 0 1 2"},
        {"supply src 1\nend", "supply src 1\nend\ncup late dst 0 1"},
    };
    for (const auto& edit : edits) {
        const auto bad = replacing(cup_base, edit.first, edit.second);
        check::raises<drain::ConfigError>([&] { check::parse(bad); }, "");
    }
    auto config = check::parse(cup_base);
    config.cups[0].outlet = 0;
    check::raises<drain::ConfigError>([&] { drain::seal_network(config); }, "outlet");
    config = check::parse(cup_base);
    config.cups[0].outlet = 7;
    check::raises<drain::ConfigError>([&] { drain::seal_network(config); }, "outlet");
    config = check::parse(cup_base);
    config.cups.push_back(config.cups[0]);
    check::raises<drain::ConfigError>([&] { drain::seal_network(config); }, "duplicate");
}

void section_only_with_cups() {
    const auto with = check::parse(cup_base);
    const auto settled = drain::rehearse(with);
    check::truth(check::report(with, settled).find("CUPS,") != std::string::npos,
                 "declared cups produce a report section");
    const auto bare = check::parse(replacing(cup_base, "cup c dst 0 1\n", ""));
    const auto plain = drain::rehearse(bare);
    check::truth(check::report(bare, plain).find("CUPS") == std::string::npos,
                 "reports without cups keep their previous layout");
    check::close(settled.cups.front().mass, settled.totals[1].received, 0,
                 "single full-run cup matches the outlet ledger exactly");
    check::close(settled.totals[0].supplied, 1, 1e-12, "ledger books the declared supply once");
}

} // namespace

int main() {
    return check::main_of([] {
        const auto bench = check::parse(advection_bench);
        const auto pulse = drain::rehearse(bench);
        pulse_windows(pulse);
        pulse_report(bench, pulse);
        diversion_seams();
        invalid_cups();
        section_only_with_cups();
        std::cout << "PASS receiving windows, coverage clipping, seams and ledger independence\n";
    });
}
