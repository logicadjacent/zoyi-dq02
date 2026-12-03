package svc

import (
	"encoding/json"
	"fmt"
	"log"
	"strings"
	"sync"
	"time"

	mqtt "github.com/eclipse/paho.mqtt.golang"

	"zoyi-dq02/internal/config"
)

// Bridge publishes the meter's state to an MQTT broker and takes commands from it; with a
// discovery prefix, Home Assistant finds the meter by itself.
//
//	<topic>/<id>/status        online / offline (retained, last will)
//	<topic>/<id>/state         Status as JSON, every Interval
//	<topic>/<id>/cmd/mode      payload: a mode (AUTO, R, ... HAM)
//	<topic>/<id>/cmd/key       payload: a key, "KEY LONG" for a long press
//	<topic>/<id>/cmd/set/<s>   payload: the value of a setting (meter_set)
//	<topic>/<id>/cmd/scpi      payload: any command; the reply goes to <topic>/<id>/reply
type Bridge struct {
	Dev     Device
	Cfg     config.MQTT
	Version string
	Log     *log.Logger

	id, base string
	c        mqtt.Client
	stop     chan struct{}
	wg       sync.WaitGroup
	mu       sync.Mutex
	last     string
}

func (b *Bridge) logf(f string, a ...any) {
	if b.Log != nil {
		b.Log.Printf(f, a...)
	}
}

// Start connects (and keeps reconnecting) and starts publishing.
func (b *Bridge) Start() error {
	if b.Cfg.Broker == "" {
		return fmt.Errorf("mqtt: no broker")
	}
	b.id = "meter"
	if s, err := Ident(b.Dev); err == nil {
		if f := strings.Split(s, ","); len(f) >= 3 {
			b.id = strings.ToLower(f[2])
		}
	}
	topic := b.Cfg.Topic
	if topic == "" {
		topic = "zoyi"
	}
	b.base = topic + "/" + b.id
	o := mqtt.NewClientOptions().AddBroker(b.Cfg.Broker).SetClientID("zoyi-"+b.id+fmt.Sprintf("-%d", time.Now().UnixNano()%100000)).
		SetUsername(b.Cfg.User).SetPassword(b.Cfg.Password).SetAutoReconnect(true).SetConnectRetry(true).
		SetConnectRetryInterval(5*time.Second).SetWill(b.base+"/status", "offline", 1, true).SetKeepAlive(30 * time.Second)
	o.SetOnConnectHandler(func(c mqtt.Client) {
		b.logf("mqtt: connected to %s as %s", b.Cfg.Broker, b.base)
		c.Publish(b.base+"/status", 1, true, "online")
		c.Subscribe(b.base+"/cmd/#", 1, b.onCmd)
		b.discovery(c)
	})
	o.SetConnectionLostHandler(func(_ mqtt.Client, err error) { b.logf("mqtt: connection lost: %v", err) })
	b.c = mqtt.NewClient(o)
	b.c.Connect() // retries in the background
	b.stop = make(chan struct{})
	b.wg.Add(1)
	go b.loop()
	return nil
}

func (b *Bridge) Stop() {
	if b.stop == nil {
		return
	}
	close(b.stop)
	b.wg.Wait()
	if b.c.IsConnected() {
		b.c.Publish(b.base+"/status", 1, true, "offline").WaitTimeout(time.Second)
	}
	b.c.Disconnect(500)
}

func (b *Bridge) loop() {
	defer b.wg.Done()
	every := time.Duration(b.Cfg.Interval * float64(time.Second))
	if every < 200*time.Millisecond {
		every = 2 * time.Second
	}
	t := time.NewTicker(every)
	defer t.Stop()
	for {
		select {
		case <-b.stop:
			return
		case <-t.C:
		}
		if !b.c.IsConnected() {
			continue
		}
		s, err := GetStatus(b.Dev)
		if err != nil {
			continue
		}
		js, _ := json.Marshal(s)
		b.c.Publish(b.base+"/state", 0, false, js)
	}
}

func (b *Bridge) onCmd(c mqtt.Client, m mqtt.Message) {
	what := strings.TrimPrefix(m.Topic(), b.base+"/cmd/")
	p := strings.TrimSpace(string(m.Payload()))
	var err error
	switch {
	case what == "mode":
		err = SetMode(b.Dev, p)
	case what == "key":
		f := strings.Fields(p)
		if len(f) == 0 {
			return
		}
		err = Key(b.Dev, f[0], len(f) > 1 && strings.EqualFold(f[1], "LONG"))
	case strings.HasPrefix(what, "set/"):
		err = Set(b.Dev, strings.TrimPrefix(what, "set/"), p)
	case what == "scpi":
		l, e := b.Dev.Query(p, 10*time.Second)
		err = e
		c.Publish(b.base+"/reply", 0, false, strings.Join(l, "\n"))
	default:
		err = fmt.Errorf("unknown command topic %s", m.Topic())
	}
	if err != nil {
		b.logf("mqtt: %s: %v", m.Topic(), err)
		c.Publish(b.base+"/error", 0, false, err.Error())
	}
}

// discovery: Home Assistant MQTT discovery, one device with sensors, a mode select and key buttons.
func (b *Bridge) discovery(c mqtt.Client) {
	pre := b.Cfg.Discovery
	if pre == "" {
		return
	}
	dev := map[string]any{"identifiers": []string{"zoyi_" + b.id}, "name": "ZOYI ZT-DQ02", "manufacturer": "ZOYI", "model": "ZT-DQ02 (open firmware)", "sw_version": b.Version}
	pub := func(kind, obj string, cfg map[string]any) {
		cfg["unique_id"] = "zoyi_" + b.id + "_" + obj
		cfg["object_id"] = "zoyi_" + obj
		cfg["device"] = dev
		cfg["availability_topic"] = b.base + "/status"
		js, _ := json.Marshal(cfg)
		c.Publish(pre+"/"+kind+"/zoyi_"+b.id+"/"+obj+"/config", 1, true, js)
	}
	st := b.base + "/state"
	quantity := func(obj, name, prim, unit, class string) {
		cfg := map[string]any{"name": name, "state_topic": st, "unit_of_measurement": unit, "state_class": "measurement",
			"value_template": "{{ value_json.value if (value_json.valid and value_json.primary == '" + prim + "') else None }}"}
		if class != "" {
			cfg["device_class"] = class
		}
		pub("sensor", obj, cfg)
	}
	quantity("resistance", "Resistance", "R", "Ω", "")
	quantity("impedance", "Impedance", "Z", "Ω", "")
	quantity("capacitance", "Capacitance", "C", "F", "")
	quantity("inductance", "Inductance", "L", "H", "")
	quantity("voltage", "Battery under test", "V", "V", "voltage")
	quantity("temperature", "Thermistor", "T", "°C", "temperature")
	pub("sensor", "reading", map[string]any{"name": "Reading", "state_topic": st, "value_template": "{{ value_json.text if value_json.text is defined else '' }}", "icon": "mdi:gauge"})
	pub("sensor", "secondary", map[string]any{"name": "Secondary", "state_topic": st,
		"value_template": "{{ (value_json.secondary ~ ' ' ~ value_json.second_value ~ ' ' ~ value_json.second_unit) if value_json.second_value is defined else '' }}"})
	pub("sensor", "meter_battery", map[string]any{"name": "Meter battery", "state_topic": st, "unit_of_measurement": "V", "device_class": "voltage",
		"state_class": "measurement", "entity_category": "diagnostic", "value_template": "{{ value_json.meter_battery_v }}"})
	pub("sensor", "decoder", map[string]any{"name": "Decoder", "state_topic": st, "value_template": "{{ value_json.decoder if value_json.decoder is defined else '' }}"})
	pub("select", "mode", map[string]any{"name": "Mode", "state_topic": st, "value_template": "{{ value_json.mode }}",
		"command_topic": b.base + "/cmd/mode", "options": Modes, "icon": "mdi:format-list-bulleted"})
	for _, k := range []string{"HOLD", "REL", "FUNC", "XDQ", "FREQ", "LEVEL", "SPEED", "SETUP"} {
		pub("button", "key_"+strings.ToLower(k), map[string]any{"name": "Key " + k, "command_topic": b.base + "/cmd/key", "payload_press": k, "entity_category": "config"})
	}
}
