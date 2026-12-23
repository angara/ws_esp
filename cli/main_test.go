package main

import (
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
	}{{"OK", false}, {"ERR Invalid interval", true}} {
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
