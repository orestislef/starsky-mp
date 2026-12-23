package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func startLogServer(t *testing.T) (*Server, string) {
	t.Helper()
	s, err := NewServer("127.0.0.1:0", testKey, time.Minute)
	if err != nil {
		t.Fatal(err)
	}
	s.logDir = t.TempDir()
	go s.Serve()
	t.Cleanup(s.Close)
	return s, s.logDir
}

func (c *testClient) sendLog(offset int, data string) int {
	c.t.Helper()
	c.send(packet(tLog, append(binary.LittleEndian.AppendUint32(nil, uint32(offset)), data...)...))
	return int(binary.LittleEndian.Uint32(c.expect(tLogAck)[hdrLen:]))
}

func logFiles(t *testing.T, dir string) []string {
	t.Helper()
	files, err := filepath.Glob(filepath.Join(dir, "*"))
	if err != nil {
		t.Fatal(err)
	}
	return files
}

func TestLogUpload(t *testing.T) {
	s, dir := startLogServer(t)
	a := dial(t, s)
	a.join("../r", `..\..\x`)

	steps := []struct {
		offset int
		data   string
		want   int
	}{
		{0, "hello ", 6},
		{0, "hello ", 6},   // repeated, the ack was lost
		{99, "gap", 6},     // ahead of what the server has
		{6, "world\n", 12}, // next one
	}
	for _, st := range steps {
		if got := a.sendLog(st.offset, st.data); got != st.want {
			t.Fatalf("chunk at %d: ack %d, want %d", st.offset, got, st.want)
		}
	}
	files := logFiles(t, dir)
	if len(files) != 1 {
		t.Fatalf("got files %v, want one", files)
	}
	if b, _ := os.ReadFile(files[0]); string(b) != "hello world\n" {
		t.Fatalf("log = %q", b)
	}
	if name := filepath.Base(files[0]); strings.ContainsAny(name, `/\`) || strings.Contains(name, "..") {
		t.Fatalf("unsafe file name %q", name)
	}
}

func TestLogSizeCap(t *testing.T) {
	s, dir := startLogServer(t)
	a := dial(t, s)
	a.join("r", "alice")
	chunk := string(bytes.Repeat([]byte{'x'}, maxLogChunk))
	at := 0
	for i := 0; i < maxLogSize/maxLogChunk+5; i++ {
		at = a.sendLog(at, chunk)
	}
	if at != maxLogSize {
		t.Fatalf("stopped at %d, want %d", at, maxLogSize)
	}
	if st, err := os.Stat(logFiles(t, dir)[0]); err != nil || st.Size() != maxLogSize {
		t.Fatalf("file size %v, err %v", st.Size(), err)
	}
}

func TestLogFileCap(t *testing.T) {
	s, dir := startLogServer(t)
	for i := 0; i < maxLogFiles+3; i++ {
		os.WriteFile(filepath.Join(dir, fmt.Sprintf("2000%04d.log", i)), nil, 0o644)
	}
	a := dial(t, s)
	a.join("r", "alice")
	a.sendLog(0, "new")
	files := logFiles(t, dir)
	if len(files) != maxLogFiles {
		t.Fatalf("%d files, want %d", len(files), maxLogFiles)
	}
	if b, _ := os.ReadFile(files[len(files)-1]); string(b) != "new" {
		t.Fatal("the new log is not the one that was kept")
	}
}

func TestLogNeedsHello(t *testing.T) {
	s, dir := startLogServer(t)
	a := dial(t, s)
	a.send(packet(tLog, 0, 0, 0, 0, 'x'))
	if p := a.read(200 * time.Millisecond); p != nil || len(logFiles(t, dir)) != 0 {
		t.Fatal("took a log from a client that never joined")
	}
}
