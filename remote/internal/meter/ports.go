package meter

import (
	"runtime"
	"sort"
	"strings"

	"go.bug.st/serial/enumerator"
)

// USB id of the meter's CDC port.
const (
	USBVendor  = "2E3C"
	USBProduct = "5740"
)

// PortInfo is one serial port of the system.
type PortInfo struct {
	Name    string // /dev/ttyACM0, COM5, ...
	Product string
	VID     string
	PID     string
	Serial  string
	IsMeter bool // has the meter's USB id
}

func (p PortInfo) String() string {
	s := p.Name
	if p.VID != "" {
		s += " [" + strings.ToUpper(p.VID) + ":" + strings.ToUpper(p.PID) + "]"
	}
	if p.Product != "" {
		s += " " + p.Product
	}
	if p.IsMeter {
		s += " (ZT-DQ02)"
	}
	return s
}

// ListPorts returns the serial ports, the meter's first. meterOnly drops the others.
func ListPorts(meterOnly bool) ([]PortInfo, error) {
	list, err := enumerator.GetDetailedPortsList()
	var out []PortInfo
	for _, p := range list {
		pi := PortInfo{Name: p.Name, Product: p.Product, VID: strings.ToUpper(p.VID), PID: strings.ToUpper(p.PID), Serial: p.SerialNumber}
		pi.IsMeter = p.IsUSB && pi.VID == USBVendor && pi.PID == USBProduct
		if meterOnly && !pi.IsMeter {
			continue
		}
		out = append(out, pi)
	}
	if err != nil && runtime.GOOS == "linux" { // the enumerator needs udev data: fall back to sysfs
		if d := Find("/sys/class/tty", "/dev"); d != "" {
			out = append(out, PortInfo{Name: d, VID: USBVendor, PID: USBProduct, IsMeter: true})
		}
		err = nil
	}
	sort.SliceStable(out, func(i, j int) bool { return out[i].IsMeter && !out[j].IsMeter })
	return out, err
}

// FindMeter returns the first port with the meter's USB id, or "".
func FindMeter() string {
	if runtime.GOOS == "linux" {
		if d := Find("/sys/class/tty", "/dev"); d != "" {
			return d
		}
	}
	l, _ := ListPorts(true)
	if len(l) > 0 {
		return l[0].Name
	}
	return ""
}
