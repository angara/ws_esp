package main

import "go.bug.st/serial"

// The macOS USB enumerator requires cgo, unavailable in cross-built kits.
func usbPorts() ([]string, error) {
	ports, err := serial.GetPortsList()
	if err != nil {
		return nil, err
	}
	return macUSBNames(ports), nil
}
