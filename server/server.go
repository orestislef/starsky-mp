package main

import (
	"bytes"
	"crypto/subtle"
	"encoding/binary"
	"errors"
	"fmt"
	"log"
	"net"
	"net/netip"
	"sync"
	"time"
)

type client struct {
	addr     netip.AddrPort
	id       uint8
	name     [nameLen]byte
	room     *room
	lastSeen time.Time
	logFile  string
	logSize  int
}

type room struct {
	name  string
	slots [maxPlayers]*client
}

func (r *room) empty() bool {
	for _, c := range r.slots {
		if c != nil {
			return false
		}
	}
	return true
}

// Server relays car state between the players of a room. It keeps no game state of its own.
type Server struct {
	conn    *net.UDPConn
	timeout time.Duration
	key     [keyLen]byte
	logDir  string // where player logs go, empty to not keep them. set before Serve.
	done    chan struct{}

	mu      sync.Mutex
	clients map[netip.AddrPort]*client
	rooms   map[string]*room
}

func NewServer(listen, key string, timeout time.Duration) (*Server, error) {
	if len(key) != keyLen {
		return nil, fmt.Errorf("join key must be %d characters, got %d", keyLen, len(key))
	}
	addr, err := net.ResolveUDPAddr("udp4", listen)
	if err != nil {
		return nil, err
	}
	conn, err := net.ListenUDP("udp4", addr)
	if err != nil {
		return nil, err
	}
	return &Server{
		conn:    conn,
		timeout: timeout,
		key:     [keyLen]byte([]byte(key)),
		done:    make(chan struct{}),
		clients: map[netip.AddrPort]*client{},
		rooms:   map[string]*room{},
	}, nil
}

func (s *Server) Addr() *net.UDPAddr { return s.conn.LocalAddr().(*net.UDPAddr) }

func (s *Server) Close() {
	close(s.done)
	s.conn.Close()
}

// Serve blocks until Close.
func (s *Server) Serve() error {
	go s.reap()
	buf := make([]byte, 512)
	for {
		n, from, err := s.conn.ReadFromUDPAddrPort(buf)
		if err != nil {
			select {
			case <-s.done:
				return nil
			default:
			}
			if errors.Is(err, net.ErrClosed) {
				return err
			}
			// windows reports a reset here when an earlier send hit a closed port. not fatal.
			continue
		}
		s.handle(buf[:n], from)
	}
}

func (s *Server) handle(p []byte, from netip.AddrPort) {
	if len(p) < hdrLen || binary.LittleEndian.Uint16(p) != magic {
		return
	}
	msgType := p[3]

	s.mu.Lock()
	defer s.mu.Unlock()

	if p[2] != version {
		if msgType == tHello {
			s.send(from, packet(tReject, rejectBadVersion))
		}
		return
	}

	c := s.clients[from]
	if c != nil {
		c.lastSeen = time.Now()
	}

	switch msgType {
	case tHello:
		if len(p) != helloLen {
			return
		}
		if subtle.ConstantTimeCompare(p[hdrLen:helloRoomOff], s.key[:]) != 1 {
			s.send(from, packet(tReject, rejectBadKey))
			return
		}
		if c == nil {
			c = s.join(p, from)
			if c == nil {
				return
			}
		}
		// a repeated Hello means the Welcome was lost, so answer again either way
		s.send(c.addr, packet(tWelcome, c.id, maxPlayers))
		for _, other := range c.room.slots {
			if other != nil && other != c {
				s.send(c.addr, joinPacket(other))
			}
		}
	case tState:
		// unknown senders get no answer at all. their silence timeout makes them Hello again.
		if c == nil || len(p) != stateLen {
			return
		}
		out := append([]byte(nil), p...)
		out[statePlayerOff] = c.id
		s.toOthers(c, out)
	case tPing:
		if c == nil || len(p) != pingLen {
			return
		}
		s.send(c.addr, packet(tPong, p[hdrLen:]...))
	case tLog:
		if c == nil || len(p) <= logDataOff || len(p) > logDataOff+maxLogChunk {
			return
		}
		s.takeLog(c, p)
	case tBye:
		if c != nil {
			s.drop(c, "left")
		}
	}
}

// join puts a new client into its room. returns nil when the room is full.
func (s *Server) join(p []byte, from netip.AddrPort) *client {
	roomName := cstr(p[helloRoomOff:helloNameOff])
	if roomName == "" {
		roomName = "default"
	}
	r := s.rooms[roomName]
	if r == nil {
		r = &room{name: roomName}
		s.rooms[roomName] = r
	}
	slot := -1
	for i, c := range r.slots {
		if c == nil {
			slot = i
			break
		}
	}
	if slot < 0 {
		s.send(from, packet(tReject, rejectRoomFull))
		return nil
	}

	c := &client{addr: from, id: uint8(slot), room: r, lastSeen: time.Now()}
	copy(c.name[:], p[helloNameOff:helloLen])
	r.slots[slot] = c
	s.clients[from] = c
	log.Printf("%s: player %d %q joined from %s", r.name, c.id, cstr(c.name[:]), from)
	s.toOthers(c, joinPacket(c))
	return c
}

func (s *Server) drop(c *client, why string) {
	delete(s.clients, c.addr)
	c.room.slots[c.id] = nil
	log.Printf("%s: player %d %q %s", c.room.name, c.id, cstr(c.name[:]), why)
	s.toOthers(c, packet(tLeave, c.id))
	if c.room.empty() {
		delete(s.rooms, c.room.name)
	}
}

func (s *Server) reap() {
	tick := time.NewTicker(s.timeout / 4)
	defer tick.Stop()
	for {
		select {
		case <-s.done:
			return
		case now := <-tick.C:
			s.mu.Lock()
			for _, c := range s.clients {
				if now.Sub(c.lastSeen) > s.timeout {
					s.drop(c, "timed out")
				}
			}
			s.mu.Unlock()
		}
	}
}

func (s *Server) toOthers(from *client, p []byte) {
	for _, c := range from.room.slots {
		if c != nil && c != from {
			s.send(c.addr, p)
		}
	}
}

func (s *Server) send(to netip.AddrPort, p []byte) {
	s.conn.WriteToUDPAddrPort(p, to)
}

func joinPacket(c *client) []byte {
	return packet(tJoin, append([]byte{c.id}, c.name[:]...)...)
}

func cstr(b []byte) string {
	if i := bytes.IndexByte(b, 0); i >= 0 {
		b = b[:i]
	}
	return string(b)
}
