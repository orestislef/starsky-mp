package main

import (
	"encoding/binary"
	"log"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

// players send their mod log in chunks, one file per connection. anyone with the mod can
// write here, so both the size of a file and the number of files are capped.
const (
	maxLogSize  = 64 * 1024
	maxLogFiles = 200
)

// takeLog appends a chunk when it is the next one, and always answers with the offset it
// wants next. a lost or repeated chunk sorts itself out that way.
func (s *Server) takeLog(c *client, p []byte) {
	if s.logDir == "" {
		return
	}
	offset := binary.LittleEndian.Uint32(p[hdrLen:])
	data := p[logDataOff:]
	if int64(offset) == int64(c.logSize) && c.logSize+len(data) <= maxLogSize {
		if err := s.appendLog(c, data); err != nil {
			log.Printf("%s: player %d log: %v", c.room.name, c.id, err)
			return
		}
		c.logSize += len(data)
	}
	s.send(c.addr, packet(tLogAck, binary.LittleEndian.AppendUint32(nil, uint32(c.logSize))...))
}

func (s *Server) appendLog(c *client, data []byte) error {
	if c.logFile == "" {
		s.pruneLogs()
		name := time.Now().UTC().Format("20060102-150405.000") + "_" + safeName(c.room.name) +
			"_" + safeName(cstr(c.name[:])) + "_" + string(rune('0'+c.id)) + ".log"
		c.logFile = filepath.Join(s.logDir, name)
	}
	f, err := os.OpenFile(c.logFile, os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o644)
	if err != nil {
		return err
	}
	_, err = f.Write(data)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

// pruneLogs makes room for one more file, oldest first. names start with the time.
func (s *Server) pruneLogs() {
	files, _ := filepath.Glob(filepath.Join(s.logDir, "*.log"))
	sort.Strings(files)
	for len(files) >= maxLogFiles {
		os.Remove(files[0])
		files = files[1:]
	}
}

// safeName keeps player supplied names from doing anything odd in a file name.
func safeName(s string) string {
	return strings.Map(func(r rune) rune {
		if r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r >= '0' && r <= '9' || r == '-' {
			return r
		}
		return '-'
	}, s)
}
