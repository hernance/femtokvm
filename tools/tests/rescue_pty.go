package main

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"os/exec"
	"syscall"
	"time"
	"unsafe"
)

func main() {
	m, e := os.OpenFile("/dev/ptmx", os.O_RDWR|syscall.O_NOCTTY, 0)
	if e != nil {
		panic(e)
	}
	var n int32
	for _, op := range []uintptr{syscall.TIOCSPTLCK, syscall.TIOCGPTN} {
		_, _, err := syscall.Syscall(syscall.SYS_IOCTL, m.Fd(), op, uintptr(unsafe.Pointer(&n)))
		if err != 0 {
			panic(err)
		}
	}
	path := fmt.Sprint("/dev/pts/", n)
	if err := os.Symlink(path, "/dev/ttyACM99"); err != nil {
		panic(err)
	}
	f, err := os.OpenFile(path, os.O_RDWR|syscall.O_NOCTTY, 0)
	if err != nil {
		panic(err)
	}
	defer f.Close()
	defer os.Remove("/dev/ttyACM99")
	if os.Getenv("FEMTOKVM_TTY_SYSFS") != "/test-sys/tty" {
		panic("Run inside tools/test-linux-rescue.sh")
	}
	go func() { time.Sleep(24 * time.Second); panic("timeout waiting for login") }()
	go func() {
		var b []byte
		buf := make([]byte, 1024)
		for {
			k, err := m.Read(buf)
			if err != nil {
				panic(err)
			}
			b = append(b, buf[:k]...)
			fmt.Printf("CDC read: %q\n", buf[:k])
			if bytes.Contains(b, []byte("FEMTOKVM ARM 1\n")) {
				io.WriteString(m, "FEMTOKVM OK ARMED SAS=abcd-2345-wxyz IP=192.0.2.1 PORT=2414 BOOTSTRAP= EXPIRES=900\n")
				b = nil
			}
			if bytes.Contains(b, []byte("login:")) {
				close(ready)
				return
			}
		}
	}()
	run("arm", "--yes")
	<-ready
	if !bytes.Contains(run("status"), []byte(": active")) {
		panic("inactive after arm")
	}
	run("disarm")
	if !bytes.Contains(run("status"), []byte(": inactive")) {
		panic("active after disarm")
	}
}

var ready = make(chan struct{})

func run(a ...string) []byte {
	cmd := exec.Command("sh", append(os.Args[1:], a...)...)
	cmd.Stderr = os.Stderr
	out, err := cmd.Output()
	os.Stdout.Write(out)
	if err != nil {
		panic(err)
	}
	return out
}
