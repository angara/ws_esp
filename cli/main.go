package main

import (
	"bufio"
	"errors"
	"fmt"
	"go.bug.st/serial"
	"golang.org/x/term"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"
)

var stdin = bufio.NewReader(os.Stdin)

func ask(label string) string {
	fmt.Print(label + " ")
	s, _ := stdin.ReadString('\n')
	return strings.TrimRight(s, "\r\n")
}

func secret(k string) bool { return k == "WIFI_PASS" || k == "SUBMIT_PASS" }

func config(args []string) ([]string, error) {
	var lines []string
	switch {
	case len(args) == 2 && args[0] == "--file":
		b, e := os.ReadFile(args[1])
		if e != nil {
			return nil, e
		}
		lines = strings.Split(string(b), "\n")
	case len(args) == 2 && args[0] == "--set":
		k, _, _ := strings.Cut(args[1], "=")
		if secret(strings.TrimSpace(k)) {
			return nil, errors.New("use interactive password entry or --file")
		}
		lines = args[1:]
	case len(args) == 0:
		fmt.Println("Enter keeps the current value, - clears it")
		for _, k := range strings.Fields("WIFI_SSID WIFI_PASS SUBMIT_URL SUBMIT_USER SUBMIT_PASS HWID INTERVAL MAX_FAILURES TEMP_PIN LED_ENABLED") {
			var s string
			if secret(k) {
				fmt.Print(k + " ")
				b, e := term.ReadPassword(int(os.Stdin.Fd()))
				fmt.Println()
				if e != nil {
					return nil, e
				}
				s = string(b)
			} else {
				s = ask(k)
			}
			if s == "" {
				continue
			}
			if s == "-" {
				s = ""
			}
			lines = append(lines, k+"="+s)
		}
	default:
		return nil, errors.New("expected --file PATH or --set KEY=value")
	}
	var out []string
	for i, s := range lines {
		s = strings.TrimSuffix(s, "\r")
		if strings.TrimSpace(s) == "" || strings.HasPrefix(strings.TrimSpace(s), "#") {
			continue
		}
		k, v, ok := strings.Cut(s, "=")
		k = strings.TrimSpace(k)
		if !ok || k == "" || strings.ContainsAny(s, "\x00\r\n\b\x7f") || len(s) > 290 {
			return nil, fmt.Errorf("invalid setting on line %d", i+1)
		}
		out = append(out, "set "+k+"="+v)
	}
	if len(out) == 0 {
		return nil, errors.New("no settings")
	}
	return out, nil
}

func exchange(p io.ReadWriter, cmd string, printLine func(string)) error {
	if _, e := io.WriteString(p, cmd+"\n"); e != nil {
		return e
	}
	limit := time.Now().Add(5 * time.Second)
	if cmd == "check" || cmd == "temp" {
		limit = time.Now().Add(150 * time.Second)
	}
	b := make([]byte, 512)
	var line string
	for time.Now().Before(limit) {
		n, e := p.Read(b)
		if e != nil {
			return e
		}
		for _, c := range b[:n] {
			if c != '\n' {
				if len(line) < 1152 {
					line += string([]byte{c})
				}
				continue
			}
			s := strings.TrimSpace(strings.TrimPrefix(line, "> "))
			line = ""
			if s == "OK" {
				return nil
			}
			if strings.HasPrefix(s, "ERR ") {
				return errors.New(s)
			}
			if s != "" && !strings.HasPrefix(s, "#") {
				printLine(s)
			}
		}
	}
	return errors.New("device timeout")
}

func open(port string) (serial.Port, error) {
	var p serial.Port
	var e error
	for i := 0; i < 20; i++ {
		p, e = serial.Open(port, &serial.Mode{BaudRate: 115200, InitialStatusBits: &serial.ModemOutputBits{}})
		if e == nil {
			break
		}
		time.Sleep(250 * time.Millisecond)
	}
	if e != nil {
		return nil, e
	}
	if e = p.SetReadTimeout(250 * time.Millisecond); e != nil {
		p.Close()
		return nil, e
	}
	time.Sleep(1500 * time.Millisecond)
	p.ResetInputBuffer()
	return p, nil
}

func identify(p io.ReadWriter) (string, error) {
	var version string
	err := exchange(p, "info", func(s string) {
		if strings.HasPrefix(s, "Version: ws_esp/") {
			version = s
		}
	})
	if err != nil {
		return "", err
	}
	if version == "" {
		return "", errors.New("expected ws_esp firmware")
	}
	return version, nil
}

func startMonitor(send func(string) error) error {
	// Older firmware only supports live events.
	if err := send("last"); err != nil && err.Error() != "ERR Unknown command" {
		return err
	}
	return send("log on")
}

func communicate(port, cmd string, settings []string) error {
	p, e := open(port)
	if e != nil {
		return e
	}
	defer p.Close()
	return session(p, os.Stdout, cmd, settings)
}

func session(p io.ReadWriter, out io.Writer, cmd string, settings []string) error {
	var e error
	if cmd != "info" {
		version, err := identify(p)
		if err != nil {
			return err
		}
		if cmd == "monitor" {
			fmt.Fprintln(out, version)
		}
	}
	send := func(s string) error { return exchange(p, s, func(l string) { fmt.Fprintln(out, l) }) }
	switch cmd {
	case "monitor":
		if e = startMonitor(send); e != nil {
			return e
		}
		_, e = io.Copy(out, p)
		return e
	case "config", "install":
		if e = send("cancel"); e != nil {
			return e
		}
		for _, s := range settings {
			if e = send(s); e != nil {
				send("cancel")
				return e
			}
		}
		if e = send("save"); e != nil {
			return e
		}
		fmt.Fprintln(out, "Configuration saved")
		return nil
	case "factory-reset":
		if e = send(cmd); e != nil {
			return e
		}
		return send("yes")
	}
	return send(cmd)
}

func flash(port string, erase bool) error {
	exe, e := os.Executable()
	if e != nil {
		return e
	}
	dir := filepath.Dir(exe)
	tool := filepath.Join(dir, "bin", "esptool")
	if runtime.GOOS == "windows" {
		tool += ".exe"
	}
	run := func(args ...string) *exec.Cmd {
		return exec.Command(tool, append([]string{"--port", port}, args...)...)
	}
	var c *exec.Cmd
	if erase {
		c = run("erase-flash")
	} else {
		b, e := run("read-mac").CombinedOutput()
		if e != nil {
			return fmt.Errorf("%s: %w", b, e)
		}
		chip := detectChip(b)
		if chip == "" {
			return fmt.Errorf("unsupported chip: %s", b)
		}
		args := []string{"write-flash"}
		offset := "0x1000"
		if chip == "esp32c3" {
			offset = "0x0"
		}
		for i, name := range []string{"bootloader", "partitions", "boot_app0", "firmware"} {
			args = append(args, []string{offset, "0x8000", "0xe000", "0x10000"}[i], filepath.Join(dir, "firmware", chip, name+".bin"))
		}
		c = exec.Command(tool, append([]string{"--chip", chip, "--port", port}, args...)...)
	}
	c.Stdout = os.Stdout
	c.Stderr = os.Stderr
	return c.Run()
}

func macUSBNames(ports []string) []string {
	var names []string
	for _, p := range ports {
		name := strings.ToLower(p)
		for _, prefix := range []string{"/dev/cu.usb", "/dev/cu.wchusb", "/dev/cu.slab_usb"} {
			if strings.HasPrefix(name, prefix) {
				names = append(names, p)
				break
			}
		}
	}
	return names
}

func selectPort(ports []string) (string, error) {
	switch len(ports) {
	case 0:
		return "", errors.New("no USB serial ports found; specify --port manually")
	case 1:
		return ports[0], nil
	default:
		return "", fmt.Errorf("select --port from %v", ports)
	}
}

func run(args []string) error {
	usage := errors.New("wsesp list|info|last|show|check|config|install|monitor|restart|factory-reset|flash|erase [--port PORT] [--file FILE|--set KEY=value] [--yes]")
	var rest []string
	port := ""
	yes := false
	for len(args) > 0 {
		a := args[0]
		args = args[1:]
		switch a {
		case "--port":
			if len(args) == 0 {
				return usage
			}
			port = args[0]
			args = args[1:]
		case "--yes":
			yes = true
		default:
			rest = append(rest, a)
		}
	}
	if len(rest) == 0 {
		return usage
	}
	cmd := rest[0]
	if port == "" || cmd == "list" {
		ports, e := usbPorts()
		if e != nil {
			return e
		}
		if cmd == "list" {
			for _, p := range ports {
				fmt.Println(p)
			}
			return nil
		}
		port, e = selectPort(ports)
		if e != nil {
			return e
		}
	}
	var settings []string
	var e error
	if cmd == "install" || cmd == "config" {
		if cmd == "install" && (len(rest) != 3 || rest[1] != "--file") {
			return usage
		}
		settings, e = config(rest[1:])
		if e != nil {
			return e
		}
	} else if len(rest) != 1 {
		return usage
	}
	switch cmd {
	case "factory-reset", "erase":
		if !yes && ask(cmd+" "+port+"? Type yes:") != "yes" {
			return errors.New("cancelled")
		}
		if cmd == "erase" {
			return flash(port, true)
		}
	case "flash", "install":
		if e = flash(port, false); e != nil || cmd == "flash" {
			return e
		}
		time.Sleep(2 * time.Second)
	case "info", "last", "show", "check", "restart", "monitor", "config":
	default:
		return usage
	}
	if e = communicate(port, cmd, settings); e != nil {
		return e
	}
	if cmd == "install" {
		time.Sleep(2 * time.Second)
		return communicate(port, "check", nil)
	}
	return nil
}

func main() {
	if e := run(os.Args[1:]); e != nil {
		fmt.Fprintln(os.Stderr, e)
		os.Exit(1)
	}
}

func detectChip(b []byte) string {
	chip := ""
	for _, line := range strings.Split(string(b), "\n") {
		if strings.Contains(line, "Chip type:") || strings.Contains(line, "Chip is ") {
			for _, word := range strings.Fields(line) {
				if strings.HasPrefix(word, "ESP32-C3") {
					chip = "esp32c3"
				} else if word == "ESP32" || strings.HasPrefix(word, "ESP32-D") || strings.HasPrefix(word, "ESP32-U") || strings.HasPrefix(word, "ESP32-PICO") {
					chip = "esp32"
				}
			}
		}
	}
	return chip
}
