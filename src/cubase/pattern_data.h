#pragma once

// The byte layouts of Cubase's pattern data that the Cubase-free logic (currentern_logic.cpp) works on: a lane's step
// buffer (Steps of 0x50 bytes), an AutoLane / CC lane's entries (0x10 bytes), the step selection store's tree nodes and
// the step info playback fills in. Plain constants and structs, no Cubase function and no host call, so the logic and its
// offline test build without Cubase. Each constant is a row of the touchpoint table (touchpoints.cpp, category pattern /
// pattern_editor); read from the 16.0.10.208 code named there.

#include <cstddef>
#include <cstdint>

namespace currentern::cubase::off {

// Step: one step of a StepLane, 0x50 bytes (Pattern::getStep, StepLane::getStep).
namespace Step {
constexpr size_t size        = 0x50;
constexpr size_t active      = 0x00;  // uint8: the step plays
constexpr size_t value       = 0x08;  // double: velocity / value
constexpr size_t velVar      = 0x10;  // double: 0.5 on a plain step
constexpr size_t offset      = 0x18;  // double: step offset
constexpr size_t probability = 0x20;  // double
constexpr size_t repeats     = 0x28;  // int32
constexpr size_t gate        = 0x30;  // double: 1.0 on a plain step
constexpr size_t tieLength   = 0x38;  // int32: steps in the tie (1 = untied)
constexpr size_t tieIndex    = 0x3C;  // int32: position inside the tie
} // namespace Step

// One entry of an AutoLane / CC lane, 0x10 bytes (AutoCCLane::getStep).
namespace LaneEntry {
constexpr size_t size   = 0x10;
constexpr size_t state  = 0x00;       // uint8
constexpr size_t value  = 0x08;       // double
} // namespace LaneEntry

} // namespace currentern::cubase::off

namespace currentern {

// The step info Pattern::getStepInfoForPlayback fills in for PatternPlayback::emitStep (0x38 bytes).
struct alignas(8) StepPlayInfo {
    double  onsetInLoop;   // +0x00
    double  stepDur;       // +0x08
    uint8_t isTied;        // +0x10
    uint8_t pad11[7];      // +0x11..+0x17
    double  lastStepDur;   // +0x18
    double  tieDur;        // +0x20
    double  clampedDur;    // +0x28
    double  extra30;       // +0x30
};
static_assert(sizeof(StepPlayInfo) == 0x38, "StepPlayInfo size must be 0x38");

// The step selection store (StepSelection, PatternEditorModel + 0x110): MSVC std::_Tree<int, std::bitset<128>>
// (Cubase 16 x64 release ABI). isNil 0x19 and key 0x20 are the core map's RbNode.isNil / RbNode.key.
struct RbNode {
    RbNode*  left;
    RbNode*  parent;
    RbNode*  right;
    uint8_t  color;
    uint8_t  isNil;
    uint8_t  pad1a[6];
    int32_t  key;
    uint32_t pad24;
    uint64_t bits[2];
};
static_assert(sizeof(RbNode) == 0x38, "RbNode size must be 0x38");

struct RbTree {
    RbNode*  head;
    uint64_t size;
};
static_assert(sizeof(RbTree) == 0x10, "RbTree size must be 0x10");

} // namespace currentern
