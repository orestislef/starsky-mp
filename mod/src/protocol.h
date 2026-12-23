// wire format shared by the mod and the relay server (server/protocol.go mirrors this).
// all fields little endian, structs packed.
#pragma once
#include <cstdint>

namespace shmp {

constexpr uint16_t kMagic = 0x4853; // bytes 'S','H' on the wire
constexpr uint8_t kVersion = 2;
constexpr int kMaxPlayers = 8;
constexpr int kNameLen = 16;
constexpr int kKeyLen = 32;
constexpr int kMaxLogChunk = 256;

enum MsgType : uint8_t {
    Hello = 1,   // client -> server: join a room
    Welcome = 2, // server -> client: your player id
    State = 3,   // both ways: car snapshot, server stamps playerId and relays to the room
    Join = 4,    // server -> client: a player is in the room
    Leave = 5,   // server -> client: a player left
    Ping = 6,    // client -> server
    Pong = 7,    // server -> client, echoes timeMs
    Bye = 8,     // client -> server: leaving
    Reject = 9,  // server -> client: see RejectReason
    Log = 10,    // client -> server: a piece of the mod log
    LogAck = 11, // server -> client: the offset it wants next
};

enum RejectReason : uint8_t {
    RoomFull = 1,
    BadVersion = 2,
    BadKey = 3,
};

enum CarFlags : uint16_t {
    FlagSiren = 1 << 0,
    FlagHandbrake = 1 << 1,
    FlagShooting = 1 << 2,
};

#pragma pack(push, 1)

struct Header {
    uint16_t magic;
    uint8_t version;
    uint8_t type;
};

struct CarState {
    float pos[3];
    float rot[4]; // quaternion x,y,z,w
    float vel[3];
    uint16_t flags;
};

struct MsgHello {
    Header h;
    char key[kKeyLen];
    char room[kNameLen];
    char name[kNameLen];
};

struct MsgWelcome {
    Header h;
    uint8_t playerId;
    uint8_t maxPlayers;
};

struct MsgState {
    Header h;
    uint8_t playerId;
    uint32_t seq;
    uint32_t timeMs;
    CarState car;
};

struct MsgJoin {
    Header h;
    uint8_t playerId;
    char name[kNameLen];
};

struct MsgLeave {
    Header h;
    uint8_t playerId;
};

struct MsgPing {
    Header h;
    uint32_t timeMs;
};

struct MsgBye {
    Header h;
};

struct MsgReject {
    Header h;
    uint8_t reason;
};

struct MsgLog { // followed on the wire by only as much data as there is
    Header h;
    uint32_t offset;
    char data[kMaxLogChunk];
};

struct MsgLogAck {
    Header h;
    uint32_t next;
};

#pragma pack(pop)

static_assert(sizeof(Header) == 4, "wire size");
static_assert(sizeof(CarState) == 42, "wire size");
static_assert(sizeof(MsgHello) == 68, "wire size");
static_assert(sizeof(MsgState) == 55, "wire size");
static_assert(sizeof(MsgJoin) == 21, "wire size");
static_assert(sizeof(MsgPing) == 8, "wire size");
static_assert(sizeof(MsgLog) == 8 + kMaxLogChunk, "wire size");
static_assert(sizeof(MsgLogAck) == 8, "wire size");

inline Header makeHeader(MsgType t) { return Header{kMagic, kVersion, static_cast<uint8_t>(t)}; }

} // namespace shmp
