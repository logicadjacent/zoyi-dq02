// zoyi-dq02-cli controls a ZT-DQ02 running the open firmware from the command line, as a daemon
// (MQTT, MCP over HTTP, an API the other invocations share), or as an MCP server on stdio.
package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"log"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"syscall"
	"time"

	"zoyi-dq02/internal/config"
	"zoyi-dq02/internal/meter"
	"zoyi-dq02/internal/svc"
)

const version = "1.2.0"

const usage = `zoyi-dq02-cli [options] <command> [arguments]

Options (before the command):
  -port DEV     serial device (/dev/ttyACM0, COM5), "ask" to choose from a list,
                default: the last one used, else search by USB id 2E3C:5740
  -direct       open the port even if a daemon or the window serves the meter
  -api ADDR     address of the daemon / window API (default from the config, 127.0.0.1:8765)

Commands:
  ports [-all]              serial ports with the meter's USB id (-all: every port)
  info                      identification, mode, meter battery
  status [-json]            mode and reading
  read [-n N] [-every D] [-csv]   readings (FETCh?), e.g. read -n 10 -every 500ms
  mode [MODE]               show or set: AUTO R C L Z ECAP BATT THERM GEN SCOPE LOGIC FFT SWEEP LAT DTMF IR HAM
  set NAME VALUE            frequency level speed range circuit bias secondary hold ham_mode thermistor
  key NAME [long]           FUNC HOLD REL FREQ LEVEL SPEED XDQ LEFT RIGHT SETUP UP DOWN POWER
  screenshot FILE.png       picture of the meter's screen
  decode [-follow]          text of the DTMF / IR / ham decoders
  send COMMAND...           any serial command; prints the reply (docs/scpi.md)
  shell                     type commands, see the replies
  mcp                       MCP server on stdin/stdout (for language model clients)
  daemon [options]          hold the port and serve: the API (for this tool), MCP over HTTP at
                            /mcp, MQTT. Options: -listen ADDR -mqtt URL -mqtt-user U -mqtt-pass P
                            -topic T -discovery PREFIX (Home Assistant; "" = off) -interval SECONDS
  config [path|show|set KEY VALUE]   the settings file
`

func main() {
	log.SetFlags(0)
	cfg := config.Load()
	fs := flag.NewFlagSet("zoyi-dq02-cli", flag.ExitOnError)
	fs.Usage = func() { fmt.Fprint(os.Stderr, usage) }
	port := fs.String("port", "", "")
	direct := fs.Bool("direct", false, "")
	api := fs.String("api", cfg.APIAddr, "")
	fs.Parse(os.Args[1:])
	args := fs.Args()
	if len(args) == 0 {
		fs.Usage()
		os.Exit(2)
	}
	cmd, rest := args[0], args[1:]
	var err error
	switch cmd {
	case "ports":
		err = ports(rest)
	case "config":
		err = configCmd(&cfg, rest)
	case "daemon":
		err = daemon(&cfg, *port, rest)
	case "help", "-h", "--help":
		fmt.Print(usage)
	default:
		var dev svc.Device
		var done func()
		dev, done, err = open(&cfg, *port, *direct, *api)
		if err == nil {
			err = run(dev, cmd, rest)
			done()
		}
	}
	if err != nil {
		log.Fatalf("zoyi-dq02-cli: %v", err)
	}
}

// open finds the meter: a program already holding it (daemon, window), else the port itself.
func open(cfg *config.Config, port string, direct bool, api string) (svc.Device, func(), error) {
	if !direct && port == "" && api != "" && svc.Alive(api) {
		return svc.NewRemote(api), func() {}, nil
	}
	p, err := pickPort(cfg, port)
	if err != nil {
		return nil, nil, err
	}
	l := meter.NewLink(p)
	l.Mirror = false
	done := make(chan struct{})
	go func() { l.Run(); close(done) }()
	if err := l.WaitConnected(5 * time.Second); err != nil {
		l.Close()
		<-done
		if p == "" {
			return nil, nil, errors.New("meter not found (is it connected? zoyi-dq02-cli ports -all)")
		}
		return nil, nil, fmt.Errorf("%s: %v", p, l.Snapshot().Status)
	}
	if p != "" && p != cfg.Port {
		cfg.Port = p
		config.Save(*cfg)
	}
	return l, func() { l.Close(); <-done }, nil
}

// pickPort: "" = the configured port if it is there, else search; "ask" = choose from a list.
func pickPort(cfg *config.Config, port string) (string, error) {
	switch port {
	case "ask":
		return ask()
	case "":
		if cfg.Port != "" {
			if l, _ := meter.ListPorts(false); hasPort(l, cfg.Port) {
				return cfg.Port, nil
			}
		}
		return "", nil
	}
	return port, nil
}

func hasPort(l []meter.PortInfo, p string) bool {
	for _, x := range l {
		if x.Name == p {
			return true
		}
	}
	return false
}

func ask() (string, error) {
	l, err := meter.ListPorts(true)
	if len(l) == 0 {
		fmt.Fprintln(os.Stderr, "no port with the meter's USB id; all ports:")
		l, err = meter.ListPorts(false)
	}
	if err != nil && len(l) == 0 {
		return "", err
	}
	if len(l) == 0 {
		return "", errors.New("no serial ports")
	}
	for i, p := range l {
		fmt.Fprintf(os.Stderr, "  %d) %s\n", i+1, p)
	}
	fmt.Fprintf(os.Stderr, "port [1-%d]: ", len(l))
	s, _ := bufio.NewReader(os.Stdin).ReadString('\n')
	k, err := strconv.Atoi(strings.TrimSpace(s))
	if err != nil || k < 1 || k > len(l) {
		return "", errors.New("no port chosen")
	}
	return l[k-1].Name, nil
}

func ports(args []string) error {
	fs := flag.NewFlagSet("ports", flag.ExitOnError)
	all := fs.Bool("all", false, "")
	fs.Parse(args)
	l, err := meter.ListPorts(!*all)
	for _, p := range l {
		fmt.Println(p)
	}
	if len(l) == 0 && err == nil {
		if *all {
			fmt.Fprintln(os.Stderr, "no serial ports")
		} else {
			fmt.Fprintln(os.Stderr, "no port with the meter's USB id (2E3C:5740); zoyi-dq02-cli ports -all lists every port")
		}
	}
	return err
}

func configCmd(cfg *config.Config, args []string) error {
	if len(args) == 0 || args[0] == "show" {
		b, _ := json.MarshalIndent(cfg, "", "  ")
		fmt.Println(string(b))
		return nil
	}
	switch args[0] {
	case "path":
		fmt.Println(config.Path())
		return nil
	case "set":
		if len(args) != 3 {
			return errors.New("config set KEY VALUE (keys: as in config show, mqtt.broker for the nested ones)")
		}
		m := map[string]any{}
		b, _ := json.Marshal(cfg)
		json.Unmarshal(b, &m)
		k, v := args[1], args[2]
		target := m
		if i := strings.IndexByte(k, '.'); i > 0 {
			sub, ok := m[k[:i]].(map[string]any)
			if !ok {
				return fmt.Errorf("no group %q", k[:i])
			}
			target, k = sub, k[i+1:]
		}
		old, ok := target[k]
		if !ok {
			return fmt.Errorf("no setting %q", args[1])
		}
		switch old.(type) {
		case float64:
			f, err := strconv.ParseFloat(v, 64)
			if err != nil {
				return err
			}
			target[k] = f
		case bool:
			target[k] = v == "true" || v == "1" || v == "on"
		default:
			target[k] = v
		}
		b, _ = json.Marshal(m)
		var n config.Config
		if err := json.Unmarshal(b, &n); err != nil {
			return err
		}
		return config.Save(n)
	}
	return errors.New("config [path|show|set KEY VALUE]")
}

func run(dev svc.Device, cmd string, args []string) error {
	switch cmd {
	case "info":
		id, err := svc.Ident(dev)
		if err != nil {
			return err
		}
		m, _ := svc.Mode(dev)
		b, _ := dev.Query("SYST:BATT?", svc.T)
		fmt.Printf("%s\nmode %s\n", id, m)
		if len(b) > 0 {
			fmt.Printf("meter battery %s V\n", b[0])
		}
	case "status":
		s, err := svc.GetStatus(dev)
		if err != nil {
			return err
		}
		if len(args) > 0 && args[0] == "-json" {
			b, _ := json.MarshalIndent(s, "", "  ")
			fmt.Println(string(b))
			return nil
		}
		fmt.Printf("mode %s\n", s.Mode)
		if s.Text != "" {
			fmt.Printf("%s %s", s.Primary, s.Text)
			if s.Second != nil {
				fmt.Printf("   %s %s", s.Secondary, meter.FormatSI(*s.Second, s.SecondUnit))
			}
			fmt.Printf("\n%g Hz  %.1f V  %s  %s  range %s\n", s.Frequency, s.LevelV, s.Circuit, s.Speed, s.Range)
		}
		if s.Decoder != "" {
			fmt.Println(s.Decoder)
		}
		if s.Timer != "" {
			fmt.Println("timer " + s.Timer)
		}
	case "read":
		return read(dev, args)
	case "mode":
		if len(args) == 0 {
			m, err := svc.Mode(dev)
			if err == nil {
				fmt.Println(m)
			}
			return err
		}
		return svc.SetMode(dev, args[0])
	case "set":
		if len(args) != 2 {
			return errors.New("set NAME VALUE")
		}
		return svc.Set(dev, args[0], args[1])
	case "key":
		if len(args) < 1 {
			return errors.New("key NAME [long]")
		}
		return svc.Key(dev, args[0], len(args) > 1 && strings.EqualFold(args[1], "long"))
	case "screenshot":
		if len(args) != 1 {
			return errors.New("screenshot FILE.png")
		}
		b, err := svc.Screenshot(dev)
		if err != nil {
			return err
		}
		return os.WriteFile(args[0], b, 0o644)
	case "decode":
		follow := len(args) > 0 && args[0] == "-follow"
		var last string
		for {
			t, err := svc.DecoderText(dev)
			if err != nil {
				return err
			}
			switch {
			case !follow:
				fmt.Println(t)
				return nil
			case strings.HasPrefix(t, last):
				fmt.Print(t[len(last):])
			default:
				fmt.Print("\n" + t)
			}
			last = t
			time.Sleep(time.Second)
		}
	case "send":
		if len(args) == 0 {
			return errors.New("send COMMAND")
		}
		l, err := dev.Query(strings.Join(args, " "), 15*time.Second)
		for _, s := range l {
			fmt.Println(s)
		}
		return err
	case "shell":
		fmt.Fprintln(os.Stderr, "commands as in docs/scpi.md; empty line or Ctrl+D ends")
		sc := bufio.NewScanner(os.Stdin)
		for fmt.Fprint(os.Stderr, "> "); sc.Scan(); fmt.Fprint(os.Stderr, "> ") {
			c := strings.TrimSpace(sc.Text())
			if c == "" {
				break
			}
			l, err := dev.Query(c, 15*time.Second)
			for _, s := range l {
				fmt.Println(s)
			}
			if err != nil {
				fmt.Fprintln(os.Stderr, err)
			}
		}
	case "mcp":
		m := &svc.MCP{Dev: dev, Name: "zoyi-dq02", Version: version}
		return m.ServeStdio(os.Stdin, os.Stdout)
	default:
		return fmt.Errorf("unknown command %q (zoyi-dq02-cli help)", cmd)
	}
	return nil
}

func read(dev svc.Device, args []string) error {
	fs := flag.NewFlagSet("read", flag.ExitOnError)
	n := fs.Int("n", 1, "")
	every := fs.Duration("every", time.Second, "")
	csv := fs.Bool("csv", false, "")
	fs.Parse(args)
	if *csv {
		fmt.Println("time,function,parameter,value,unit,second,second_value,second_unit,freq_hz,level_mv")
	}
	for i := 0; *n <= 0 || i < *n; i++ {
		if i > 0 {
			time.Sleep(*every)
		}
		r, err := svc.Read(dev)
		if err != nil {
			return err
		}
		u, su := meter.Unit(r.Param), meter.Unit(r.Sub)
		if *csv {
			fmt.Printf("%s,%s,%s,%g,%s,%s,%g,%s,%g,%g\n", r.Time.Format(time.RFC3339Nano), r.Function, r.Param, r.Value, u, r.Sub, r.Second, su, r.FreqHz, r.LevelMV)
		} else {
			fmt.Printf("%s  %s %s  %s %s\n", r.Time.Format("15:04:05.0"), r.Param, meter.FormatSI(r.Value, u), r.Sub, meter.FormatSI(r.Second, su))
		}
	}
	return nil
}

func daemon(cfg *config.Config, port string, args []string) error {
	fs := flag.NewFlagSet("daemon", flag.ExitOnError)
	listen := fs.String("listen", cfg.APIAddr, "API and MCP (/mcp) address, \"\" = off")
	broker := fs.String("mqtt", cfg.MQTT.Broker, "MQTT broker, e.g. tcp://homeassistant.local:1883")
	user := fs.String("mqtt-user", cfg.MQTT.User, "")
	pass := fs.String("mqtt-pass", cfg.MQTT.Password, "")
	topic := fs.String("topic", cfg.MQTT.Topic, "")
	disc := fs.String("discovery", cfg.MQTT.Discovery, "")
	iv := fs.Float64("interval", cfg.MQTT.Interval, "")
	fs.Parse(args)
	p, err := pickPort(cfg, port)
	if err != nil {
		return err
	}
	l := meter.NewLink(p)
	l.Mirror = false
	go l.Run()
	defer l.Close()
	logger := log.New(os.Stderr, "", log.LstdFlags)
	if err := l.WaitConnected(10 * time.Second); err != nil {
		logger.Printf("waiting for the meter (%s)", l.Snapshot().Status)
	} else {
		logger.Printf("meter: %s", l.Snapshot().Status)
	}
	if *listen != "" {
		stop, err := svc.Serve(*listen, svc.API(l, &svc.MCP{Dev: l, Name: "zoyi-dq02", Version: version}))
		if err != nil {
			return err
		}
		defer stop()
		logger.Printf("API on http://%s/api/..., MCP on http://%s/mcp", *listen, *listen)
	}
	if *broker != "" {
		b := &svc.Bridge{Dev: l, Version: version, Log: logger,
			Cfg: config.MQTT{Broker: *broker, User: *user, Password: *pass, Topic: *topic, Discovery: *disc, Interval: *iv}}
		if err := b.Start(); err != nil {
			return err
		}
		defer b.Stop()
	}
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt, syscall.SIGTERM)
	<-sig
	logger.Print("stopping")
	return nil
}
