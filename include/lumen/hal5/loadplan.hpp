#pragma once
// LUMEN hal5 -- output load & pacing planner (bandwidth / wire occupancy).
//
// hal2 profiles estimate one frame's wire time and hal3 plans one serial
// frame's timeline; this module aggregates a whole rig: every stream's
// packets/s and wire bytes/s (Art-Net/sACN payload + Ethernet/IP/UDP
// overhead, unicast fan-out, broadcast), serial wire occupancy, link
// utilisation against a budget, MTU fragmentation risk, and a deterministic
// phase-stagger schedule so dozens of universes do not burst in the same
// millisecond. When the plan does not fit it says by how much and what
// refresh rate *would* fit, instead of leaving the operator to guess.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens a
// socket or port, joins a multicast group, sends a packet, or enables
// output; suggested rates are advisory planning numbers.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal5 {

// Wire-size model constants (bytes). ArtDMX header is 18; an E1.31 data
// packet carries 126 bytes before the first slot (start code included).
// Ethernet framing adds 14 (header) + 4 (FCS) + 20 (preamble/IFG) around
// 20 (IPv4) + 8 (UDP) = 66 bytes of per-packet wire overhead.
inline constexpr int kArtDmxHeaderBytes = 18;
inline constexpr int kSacnHeaderBytes = 126;
inline constexpr int kUdpIpOverheadBytes = 28;
inline constexpr int kEthernetOverheadBytes = 38;
inline constexpr int kWireOverheadBytes = kUdpIpOverheadBytes + kEthernetOverheadBytes;

// Payload bytes of one packet/frame for a kind and slot count, or nullopt
// for kinds with no packet model (virtual). Art-Net pads odd slot counts
// to even (encoder behaviour in hal::artDmxEncode).
[[nodiscard]] std::optional<int> payloadBytes(hal::AdapterKind kind, int slots);

enum class FanoutMode { Unicast, Multicast, Broadcast };
[[nodiscard]] const char* fanoutModeName(FanoutMode m);

// One originated stream group: `universes` identical streams from one
// adapter/path at one refresh rate. On-change streams are modelled by
// their heartbeat floor plus an expected change rate (planning estimate,
// labelled as such in the report).
struct StreamSpec {
    std::string id;                        // unique, e.g. "artnet-main"
    hal::AdapterKind kind = hal::AdapterKind::ArtNet;
    int universes = 1;
    int slots = 512;                       // 1..512
    double refreshHz = 40.0;               // fixed rate, or heartbeat floor
    bool onChange = false;
    double expectedChangesPerSecond = 0.0; // on-change estimate, per universe
    FanoutMode fanout = FanoutMode::Unicast;
    int destinations = 1;                  // unicast copies per packet
    int breakUs = 120;                     // serial kinds only
    int mabUs = 16;
    bool operator==(const StreamSpec&) const = default;
};

struct LinkBudget {
    double linkMbps = 100.0;          // nominal link rate
    double maxUtilization = 0.70;     // planning ceiling, (0,1]
    int mtuBytes = 1500;              // IP MTU; larger packets fragment
    bool operator==(const LinkBudget&) const = default;
};

[[nodiscard]] std::vector<hal2::Issue> validateStream(const StreamSpec& s);
[[nodiscard]] std::vector<hal2::Issue> validateBudget(const LinkBudget& b);

struct StreamLoad {
    std::string id;
    hal::AdapterKind kind = hal::AdapterKind::ArtNet;
    bool network = false;             // counts against the link budget
    double packetsPerSecond = 0.0;    // including fan-out copies
    double wireBytesPerSecond = 0.0;  // payload + overhead (network) / frame bytes (serial)
    double megabitsPerSecond = 0.0;
    double utilization = 0.0;         // of link (network) or of wire time (serial, per universe)
    int packetBytes = 0;              // payload size of one packet/frame
    bool fragments = false;           // packet + IP/UDP overhead exceeds MTU
    double effectiveHzPerUniverse = 0.0;
};

[[nodiscard]] StreamLoad streamLoad(const StreamSpec& s, const LinkBudget& budget);

struct LoadPlan {
    std::vector<StreamLoad> streams;        // input order
    std::vector<hal2::Issue> issues;
    double totalNetworkMbps = 0.0;
    double networkUtilization = 0.0;        // of nominal link rate
    double budgetUtilization = 0.0;         // of the planning ceiling (1.0 = exactly at budget)
    double totalPacketsPerSecond = 0.0;
    bool fitsBudget = false;
    std::optional<std::string> heaviestStreamId;
    // Uniform refresh scale (<=1) that would make the network load fit the
    // budget; nullopt when it already fits or nothing is scalable.
    std::optional<double> suggestedRefreshScale;
    [[nodiscard]] const StreamLoad* find(const std::string& id) const;
};

[[nodiscard]] LoadPlan planLoad(const std::vector<StreamSpec>& streams,
                                const LinkBudget& budget = {});

// Deterministic phase stagger: one offset (ms within the refresh period)
// per universe-stream, spread evenly so packet bursts interleave instead
// of aligning. Serial streams are included (their frames can be staggered
// too); virtual streams are skipped. Offsets are sorted ascending and the
// assignment order follows input order, so re-planning is stable.
struct PhaseSlot {
    std::string streamId;
    int universeIndex = 0;   // 0-based within the stream group
    double offsetMs = 0.0;   // within [0, periodMs)
    double periodMs = 0.0;
};
[[nodiscard]] std::vector<PhaseSlot> planPhases(const std::vector<StreamSpec>& streams);
// Worst-case packets landing inside any 1 ms window under the stagger
// (burst estimate for switch/queue sizing). 0 for an empty schedule.
[[nodiscard]] int worstBurstPerMs(const std::vector<PhaseSlot>& phases);

[[nodiscard]] std::string exportLoadText(const LoadPlan& plan, const LinkBudget& budget);

}  // namespace lumen::hal5
