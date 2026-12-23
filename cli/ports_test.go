//go:build !darwin

package main

import (
	"reflect"
	"testing"

	"go.bug.st/serial/enumerator"
)

func TestUSBNames(t *testing.T) {
	ports := []*enumerator.PortDetails{
		{Name: "/dev/ttyS0"}, {Name: "/dev/ttyUSB0", IsUSB: true},
		{Name: "COM1"}, {Name: "COM9", IsUSB: true}, {IsUSB: true},
	}
	if got := usbNames(ports); !reflect.DeepEqual(got, []string{"/dev/ttyUSB0", "COM9"}) {
		t.Fatal(got)
	}
}
