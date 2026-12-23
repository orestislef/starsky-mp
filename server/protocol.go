package main

// wire format, mirrors mod/src/protocol.h. all fields little endian, no padding.

const (
	magic   = 0x4853 // bytes 'S','H' on the wire
	version = 2

	maxPlayers = 8
	nameLen    = 16
	keyLen     = 32
)

const (
	tHello   = 1
	tWelcome = 2
	tState   = 3
	tJoin    = 4
	tLeave   = 5
	tPing    = 6
	tPong    = 7
	tBye     = 8
	tReject  = 9
	tLog     = 10
	tLogAck  = 11
)

const (
	rejectRoomFull   = 1
	rejectBadVersion = 2
	rejectBadKey     = 3
)

const (
	hdrLen   = 4
	helloLen = hdrLen + keyLen + nameLen + nameLen // key, room, name
	stateLen = hdrLen + 1 + 4 + 4 + 42             // playerId, seq, timeMs, car
	pingLen  = hdrLen + 4                          // timeMs

	helloRoomOff   = hdrLen + keyLen
	helloNameOff   = helloRoomOff + nameLen
	statePlayerOff = hdrLen
	logDataOff     = hdrLen + 4 // after the offset
	maxLogChunk    = 256
)

func packet(msgType byte, payload ...byte) []byte {
	p := make([]byte, 0, hdrLen+len(payload))
	p = append(p, 0x53, 0x48, version, msgType)
	return append(p, payload...)
}
