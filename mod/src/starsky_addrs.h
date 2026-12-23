// known addresses inside StarskyPC.exe, for the build with timestamp 3eddf451 (june 2003, 4026368 bytes).
//
// found by watching the running game, see probe.cpp. the public notes in
// github.com/SimoMett/Starsky-and-Hutch-addons are for another build, none of them fits this one.
#pragma once
#include <cstdint>

namespace shmp::addr {

constexpr uint32_t kBuild = 0x3eddf451;
constexpr uintptr_t kBase = 0x400000;

// everything that moves has an entry in one table. at +0x60 is a matrix with rows of 4 floats: right, up,
// forward, position. the car a chase is after sits one entry before the player's.
constexpr uintptr_t kEntrySize = 0x160;
constexpr uintptr_t kEntryMatrix = 0x60;
constexpr uintptr_t kPlayerEntry = 0x68b00c;
constexpr uintptr_t kPlayerMatrix = kPlayerEntry + kEntryMatrix;

} // namespace shmp::addr
