package main

import (
	"flag"
	"log"
	"os"
	"time"
)

// the join key comes from SHMP_JOIN_KEY, not a flag, so it stays out of the process list.
func main() {
	listen := flag.String("listen", ":27015", "udp address to listen on")
	timeout := flag.Duration("timeout", 10*time.Second, "drop a player after this much silence")
	logs := flag.String("logs", "", "folder for the logs players send, empty to not keep them")
	flag.Parse()

	s, err := NewServer(*listen, os.Getenv("SHMP_JOIN_KEY"), *timeout)
	if err != nil {
		log.Fatal(err)
	}
	s.logDir = *logs
	log.Printf("starsky-mp relay listening on %s", s.Addr())
	if err := s.Serve(); err != nil {
		log.Fatal(err)
	}
}
