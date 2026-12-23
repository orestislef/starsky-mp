// known addresses inside StarskyPC.exe.
//
// these come from the public notes in github.com/SimoMett/Starsky-and-Hutch-addons.
// they are unverified here: nobody on this project has run them against an exe yet, and the
// exe version they belong to is not recorded (trainers exist for 1.31 and 1.32). check every
// one in a disassembler before calling or writing through it.
#pragma once
#include <cstdint>

namespace shmp::addr {

constexpr uintptr_t kPointsDptr = 0x692894;       // float** viewer rating points
constexpr uintptr_t kActionFunc = 0x501D6F;       // void(int ctx, int type, float time): turbo, siren, weapons...
constexpr uintptr_t kActionCtxPtr = 0x692450;     // int*, first argument for kActionFunc
constexpr uintptr_t kStartSirenSound = 0x50E321;  // int __fastcall(this)
constexpr uintptr_t kSirenUpdate = 0x50E4DA;      // int __fastcall(this, float delta), runs every frame in game
constexpr uintptr_t kGiveWeapon = 0x501C21;       // void __cdecl(int weapon, short ammo)
constexpr uintptr_t kResourceLoader = 0x651388;   // object that seems to own resource loading
constexpr uintptr_t kResourceOpen = 0x45E3E0;     // maybe: HANDLE __stdcall(const char* file, int, int, int, int)
constexpr uintptr_t kCarPoolGuess = 0x65556C;     // "car pool start?" layout unknown
constexpr uintptr_t kCameraOscAngle = 0x6594CC;
constexpr uintptr_t kSirenLightState = 0x753850;  // 3 means light on

} // namespace shmp::addr
