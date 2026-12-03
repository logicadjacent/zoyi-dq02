//go:build !linux

package meter

import (
	"fmt"
	"io"

	"go.bug.st/serial"
)

// openSerial opens the port; the meter is a USB CDC device, the baud rate is ignored.
func openSerial(path string) (io.ReadWriteCloser, error) {
	p, err := serial.Open(path, &serial.Mode{BaudRate: 115200})
	if err != nil {
		return nil, fmt.Errorf("%s: %w", path, err)
	}
	p.SetDTR(true)
	return p, nil
}
