TARGET = zoyi-dq02-gui
CLI = zoyi-dq02-cli

all:
	go build -o $(TARGET) ./cmd/zoyi-dq02-gui
	go build -o $(CLI) ./cmd/zoyi-dq02-cli

run: all
	./$(TARGET)

test:
	go vet ./...
	go test -race ./...

# Windows, cross-built with mingw-w64
windows:
	mkdir -p dist
	GOOS=windows GOARCH=amd64 go build -o dist/$(CLI).exe ./cmd/zoyi-dq02-cli
	CGO_ENABLED=1 CC=x86_64-w64-mingw32-gcc GOOS=windows GOARCH=amd64 go build -ldflags "-H=windowsgui -s -w" -o dist/$(TARGET).exe ./cmd/zoyi-dq02-gui

clean:
	rm -rf $(TARGET) $(CLI) dist

.PHONY: all run test windows clean
