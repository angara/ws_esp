//go:build !darwin

package main

import "go.bug.st/serial/enumerator"

func usbPorts() ([]string, error) {
	details, err := enumerator.GetDetailedPortsList()
	if err != nil {
		return nil, err
	}
	return usbNames(details), nil
}

func usbNames(details []*enumerator.PortDetails) []string {
	var names []string
	for _, port := range details {
		if port.IsUSB && port.Name != "" {
			names = append(names, port.Name)
		}
	}
	return names
}
