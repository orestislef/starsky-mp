package main

import (
	"bytes"
	"fmt"
	"net"
	"testing"
	"time"
)

const testKey = "0123456789abcdef0123456789abcdef"

func startServer(t *testing.T, timeout time.Duration) *Server {
	t.Helper()
	s, err := NewServer("127.0.0.1:0", testKey, timeout)
	if err != nil {
		t.Fatal(err)
	}
	go s.Serve()
	t.Cleanup(s.Close)
	return s
}

type testClient struct {
	t    *testing.T
	conn *net.UDPConn
}

func dial(t *testing.T, s *Server) *testClient {
	t.Helper()
	conn, err := net.DialUDP("udp4", nil, s.Addr())
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { conn.Close() })
	return &testClient{t, conn}
}

func fixed(s string) []byte {
	b := make([]byte, nameLen)
	copy(b, s)
	return b
}

func (c *testClient) send(p []byte) {
	c.t.Helper()
	if _, err := c.conn.Write(p); err != nil {
		c.t.Fatal(err)
	}
}

func (c *testClient) hello(room, name string) {
	c.send(helloPacket(testKey, room, name))
}

func helloPacket(key, room, name string) []byte {
	return packet(tHello, bytes.Join([][]byte{[]byte(key), fixed(room), fixed(name)}, nil)...)
}

// read returns the next packet, or nil when nothing arrives in time.
func (c *testClient) read(wait time.Duration) []byte {
	c.t.Helper()
	buf := make([]byte, 512)
	c.conn.SetReadDeadline(time.Now().Add(wait))
	n, err := c.conn.Read(buf)
	if err != nil {
		return nil
	}
	return buf[:n]
}

func (c *testClient) expect(msgType byte) []byte {
	c.t.Helper()
	p := c.read(2 * time.Second)
	if p == nil {
		c.t.Fatalf("expected message type %d, got nothing", msgType)
	}
	if p[3] != msgType {
		c.t.Fatalf("expected message type %d, got %d", msgType, p[3])
	}
	return p
}

// join says hello and returns the assigned player id.
func (c *testClient) join(room, name string) uint8 {
	c.t.Helper()
	c.hello(room, name)
	return c.expect(tWelcome)[hdrLen]
}

func statePacket(fill byte) []byte {
	payload := bytes.Repeat([]byte{fill}, stateLen-hdrLen)
	payload[0] = 99 // a player id the server must overwrite
	return packet(tState, payload...)
}

func TestJoinAndRelay(t *testing.T) {
	s := startServer(t, time.Minute)
	a, b := dial(t, s), dial(t, s)

	if id := a.join("r", "alice"); id != 0 {
		t.Fatalf("alice id = %d, want 0", id)
	}
	if id := b.join("r", "bob"); id != 1 {
		t.Fatalf("bob id = %d, want 1", id)
	}

	// bob is told about alice, alice about bob
	j := b.expect(tJoin)
	if j[hdrLen] != 0 || cstr(j[hdrLen+1:]) != "alice" {
		t.Fatalf("bob got join %d %q", j[hdrLen], cstr(j[hdrLen+1:]))
	}
	j = a.expect(tJoin)
	if j[hdrLen] != 1 || cstr(j[hdrLen+1:]) != "bob" {
		t.Fatalf("alice got join %d %q", j[hdrLen], cstr(j[hdrLen+1:]))
	}

	sent := statePacket(0xAB)
	a.send(sent)
	got := b.expect(tState)
	if got[statePlayerOff] != 0 {
		t.Fatalf("relayed player id = %d, want 0", got[statePlayerOff])
	}
	if !bytes.Equal(got[statePlayerOff+1:], sent[statePlayerOff+1:]) {
		t.Fatal("relayed state payload changed")
	}
	if p := a.read(200 * time.Millisecond); p != nil {
		t.Fatalf("sender got its own state back, type %d", p[3])
	}
}

func TestRoomsAreIsolated(t *testing.T) {
	s := startServer(t, time.Minute)
	a, b := dial(t, s), dial(t, s)
	a.join("one", "alice")
	if id := b.join("two", "bob"); id != 0 {
		t.Fatalf("bob id in his own room = %d, want 0", id)
	}
	a.send(statePacket(1))
	if p := b.read(200 * time.Millisecond); p != nil {
		t.Fatalf("state crossed rooms, type %d", p[3])
	}
}

func TestRepeatedHelloKeepsId(t *testing.T) {
	s := startServer(t, time.Minute)
	a, b := dial(t, s), dial(t, s)
	a.join("r", "alice")
	b.join("r", "bob")
	b.expect(tJoin)
	a.expect(tJoin)

	// a lost Welcome makes the client say Hello again. same id, roster resent, no second join.
	if id := b.join("r", "bob"); id != 1 {
		t.Fatalf("bob id after second hello = %d, want 1", id)
	}
	b.expect(tJoin)
	if p := a.read(200 * time.Millisecond); p != nil {
		t.Fatalf("alice was told about bob twice, type %d", p[3])
	}
}

func TestByeAndSlotReuse(t *testing.T) {
	s := startServer(t, time.Minute)
	a, b, c := dial(t, s), dial(t, s), dial(t, s)
	a.join("r", "alice")
	b.join("r", "bob")
	a.expect(tJoin)

	a.send(packet(tBye))
	if l := b.expect(tJoin); l[hdrLen] != 0 { // roster entry for alice, sent on bob's join
		t.Fatalf("unexpected roster id %d", l[hdrLen])
	}
	if l := b.expect(tLeave); l[hdrLen] != 0 {
		t.Fatalf("leave id = %d, want 0", l[hdrLen])
	}
	if id := c.join("r", "carol"); id != 0 {
		t.Fatalf("carol id = %d, want the freed slot 0", id)
	}
}

func TestTimeout(t *testing.T) {
	s := startServer(t, 300*time.Millisecond)
	a, b := dial(t, s), dial(t, s)
	a.join("r", "alice")
	b.join("r", "bob")
	a.expect(tJoin)

	// alice keeps pinging, bob goes quiet
	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		a.send(packet(tPing, 1, 2, 3, 4))
		p := a.read(50 * time.Millisecond)
		if p == nil || p[3] == tPong {
			continue
		}
		if p[3] == tLeave && p[hdrLen] == 1 {
			return
		}
		t.Fatalf("unexpected message type %d", p[3])
	}
	t.Fatal("bob never timed out")
}

func TestPingEcho(t *testing.T) {
	s := startServer(t, time.Minute)
	a := dial(t, s)
	a.join("r", "alice")
	a.send(packet(tPing, 0xDE, 0xAD, 0xBE, 0xEF))
	p := a.expect(tPong)
	if !bytes.Equal(p[hdrLen:], []byte{0xDE, 0xAD, 0xBE, 0xEF}) {
		t.Fatalf("pong payload = % x", p[hdrLen:])
	}
}

func TestStrangersAreIgnored(t *testing.T) {
	s := startServer(t, time.Minute)
	a := dial(t, s)
	a.send(packet(tPing, 1, 2, 3, 4))
	a.send(statePacket(1))
	a.send([]byte{1, 2, 3})
	if p := a.read(200 * time.Millisecond); p != nil {
		t.Fatalf("server answered a client that never said hello, type %d", p[3])
	}
}

func TestWrongKey(t *testing.T) {
	s := startServer(t, time.Minute)
	a, bad := dial(t, s), dial(t, s)
	a.join("r", "alice")

	bad.send(helloPacket("f123456789abcdef0123456789abcdef", "r", "mallory"))
	if p := bad.expect(tReject); p[hdrLen] != rejectBadKey {
		t.Fatalf("reject reason = %d, want bad key", p[hdrLen])
	}
	bad.send(statePacket(1))
	if p := a.read(200 * time.Millisecond); p != nil {
		t.Fatalf("a client without the key reached the room, type %d", p[3])
	}
}

func TestServerNeedsKey(t *testing.T) {
	if s, err := NewServer("127.0.0.1:0", "", time.Minute); err == nil {
		s.Close()
		t.Fatal("server started without a join key")
	}
}

func TestRoomFullAndBadVersion(t *testing.T) {
	s := startServer(t, time.Minute)
	for i := 0; i < maxPlayers; i++ {
		c := dial(t, s)
		if id := c.join("r", fmt.Sprintf("p%d", i)); int(id) != i {
			t.Fatalf("player %d got id %d", i, id)
		}
	}
	extra := dial(t, s)
	extra.hello("r", "late")
	if p := extra.expect(tReject); p[hdrLen] != rejectRoomFull {
		t.Fatalf("reject reason = %d, want room full", p[hdrLen])
	}

	old := dial(t, s)
	hello := helloPacket(testKey, "x", "old")
	hello[2] = version + 1
	old.send(hello)
	if p := old.expect(tReject); p[hdrLen] != rejectBadVersion {
		t.Fatalf("reject reason = %d, want bad version", p[hdrLen])
	}
}
