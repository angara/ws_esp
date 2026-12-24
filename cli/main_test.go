package main

import (
	"errors"
	"os"
	"reflect"
	"strings"
	"testing"
)

type fake struct {
	*strings.Reader
	sent strings.Builder
}

func (f *fake) Write(b []byte) (int, error) { return f.sent.Write(b) }
func TestReply(t *testing.T) {
	for _, test := range []struct {
		end    string
		failed bool
	}{{"OK", false}, {"ERR Invalid INTERVAL", true}} {
		f := &fake{Reader: strings.NewReader("> # WiFi\r\nINTERVAL=300\r\n# OK\n" + test.end + "\r\n")}
		var got []string
		err := exchange(f, "get INTERVAL", func(s string) { got = append(got, s) })
		if (err != nil) != test.failed || f.sent.String() != "get INTERVAL\n" || !reflect.DeepEqual(got, []string{"INTERVAL=300"}) {
			t.Fatal(got, err)
		}
	}
}
func TestSettings(t *testing.T) {
	file := t.TempDir() + "/sample"
	if err := os.WriteFile(file, []byte("# comment\r\nWIFI_SSID=My home\r\nWIFI_PASS=a=b c\r\n"), 0600); err != nil {
		t.Fatal(err)
	}
	got, err := config([]string{"--file", file})
	if err != nil || !reflect.DeepEqual(got, []string{"set WIFI_SSID=My home", "set WIFI_PASS=a=b c"}) {
		t.Fatal(got, err)
	}
	for _, arg := range []string{"SUBMIT_PASS=x", "WIFI_PASS=x", "INTERVAL=5\nrestart", "no-value"} {
		if _, err := config([]string{"--set", arg}); err == nil {
			t.Error("accepted invalid option")
		}
	}
}
func TestDetection(t *testing.T) {
	for input, want := range map[string]string{
		"Chip type: ESP32-D0WD-V3 (revision v3.1)": "esp32",
		"Chip is ESP32-C3 (revision v0.4)":         "esp32c3",
		"Chip type: ESP32-S3":                      "",
		"Chip type: ESP32-C6":                      "",
		"Connected to ESP32 on /dev/ttyUSB0":       "",
	} {
		if got := detectChip([]byte(input)); got != want {
			t.Errorf("%q: %q", input, got)
		}
	}
}

func TestIdentify(t *testing.T) {
	for body, valid := range map[string]bool{"OK\n": false, "Version: other\nOK\n": false, "# 0 Version: ws_esp/old\n> Version: ws_esp/2026-12-23.1\r\nBoard: esp32\nOK\r\n": true} {
		f := &fake{Reader: strings.NewReader(body)}
		version, err := identify(f)
		if valid && version != "Version: ws_esp/2026-12-23.1" {
			t.Fatal(version)
		}
		if (err == nil) != valid || f.sent.String() != "info\n" {
			t.Fatal(body)
		}
	}
}

func TestLastResponse(t *testing.T) {
	want := "Response: " + strings.Repeat("x", 1024) + " [truncated]"
	f := &fake{Reader: strings.NewReader("> " + want + "\r\n# 12 HTTP 200\nOK\n")}
	var got []string
	err := exchange(f, "last", func(s string) { got = append(got, s) })
	if err != nil || f.sent.String() != "last\n" || !reflect.DeepEqual(got, []string{want}) {
		t.Fatal(got, err)
	}
}

func TestMonitorStartsWithLast(t *testing.T) {
	for _, reply := range []error{nil, errors.New("ERR Unknown command"), errors.New("device timeout")} {
		var commands []string
		err := startMonitor(func(cmd string) error {
			commands = append(commands, cmd)
			if cmd == "last" {
				return reply
			}
			return nil
		})
		if reply != nil && reply.Error() == "device timeout" {
			if err != reply || len(commands) != 1 {
				t.Fatal(commands, err)
			}
		} else if err != nil || !reflect.DeepEqual(commands, []string{"last", "log on"}) {
			t.Fatal(commands, err)
		}
	}
}

func TestPortSelection(t *testing.T) {
	want := []string{"/dev/cu.usbmodem1", "/dev/cu.SLAB_USBtoUART", "/dev/cu.wchusbserial2"}
	ports := macUSBNames(append([]string{"/dev/tty.usbmodem1", "/dev/cu.Bluetooth-Incoming-Port"}, want...))
	if !reflect.DeepEqual(ports, want) {
		t.Fatal(ports)
	}
	for _, candidates := range [][]string{nil, ports} {
		if _, err := selectPort(candidates); err == nil {
			t.Fatal(candidates)
		}
	}
	if port, err := selectPort(ports[:1]); err != nil || port != want[0] {
		t.Fatal(port, err)
	}
}

func TestReadOnlySession(t *testing.T) {
	const version = "Version: ws_esp/2026-12-24.4\n"
	const last = "Server: HTTP 400\nResponse: {\"msg\":\"station not found\"}\nDelivered: no\n"
	const live = "# 12 HTTP 400\n"
	for _, tc := range []struct{ cmd, commands, output string }{
		{"info", "info\n", version},
		{"last", "info\nlast\n", last},
		{"monitor", "info\nlast\nlog on\n", version + last + live},
	} {
		t.Run(tc.cmd, func(t *testing.T) {
			p := &scriptedPort{}
			var out strings.Builder
			if err := session(p, &out, tc.cmd, nil); err != nil {
				t.Fatal(err)
			}
			if p.sent.String() != tc.commands || out.String() != tc.output {
				t.Fatal(p.sent.String(), out.String())
			}
		})
	}
}

type scriptedPort struct {
	sent  strings.Builder
	reply *strings.Reader
	live  bool
}

func (p *scriptedPort) Write(b []byte) (int, error) {
	switch string(b) {
	case "info\n":
		p.reply = strings.NewReader("> Version: ws_esp/2026-12-24.4\r\nOK\r\n")
	case "last\n":
		p.reply = strings.NewReader("> Server: HTTP 400\n# 11 RSSI -49\nResponse: {\"msg\":\"station not found\"}\nDelivered: no\nOK\n")
	case "log on\n":
		p.reply = strings.NewReader("> OK\n")
		p.live = true
	default:
		return 0, errors.New("unexpected command")
	}
	return p.sent.Write(b)
}

func (p *scriptedPort) Read(b []byte) (int, error) {
	if p.reply.Len() == 0 && p.live {
		p.live = false
		p.reply = strings.NewReader("# 12 HTTP 400\n")
	}
	return p.reply.Read(b)
}

func TestUsage(t *testing.T) {
	for _, word := range []string{"Usage:", "install --file PATH", "config --set KEY=VALUE",
		"list", "info", "flash", "show", "check", "last", "monitor", "restart",
		"factory-reset", "erase", "--port PORT", "--file PATH", "--set K=V",
		"--yes", "--help"} {
		if !strings.Contains(usageText, word) {
			t.Errorf("usage is missing %q", word)
		}
	}
	for _, args := range [][]string{{"unknown"}, {"last", "extra"}, {"install"}, {"--bogus"}} {
		err := run(args)
		if err == nil || !strings.Contains(err.Error(), "Usage:") {
			t.Errorf("%v: %v", args, err)
		}
	}
}
