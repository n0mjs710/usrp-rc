# usrp-reflector

`usrp-reflector` is a USRP conference bridge. It links usrp-rc repeaters, and other USRP
devices such as ASL nodes, on one UDP port. It is part of usrp-rc, but it is not built or
installed with it.

## 1. Function

- **Half-duplex floor.** The first repeater to key holds the floor until it unkeys, or
  until no packet comes from it for `floor_timeout_ms`. Traffic from all other repeaters
  is dropped while one holds the floor.
- **Registered repeaters.** A repeater in a group sends its `link.name` and the group's
  passphrase ([MANUAL.md 10.7](../MANUAL.md#107-reflector-registration)). The reflector
  sends audio to the address that the registration came from. The configuration has no
  address or port for the repeater, and the repeater can be behind NAT with no port
  forwarding.
- **Static repeaters.** A repeater in `[repeaters]` has a fixed address. It must send
  from exactly that address and port. Use this for ASL and all other devices that cannot
  register.
- **Codecs.** Each repeater gets `pcm`, `opus` or `multi` (what the talker sends). Audio is
  converted at most once for each transmission.
- **Source name.** The reflector tells each registered repeater the name of the repeater
  that holds the floor ([5. Protocol](#5-protocol)).

## 2. Build and install

```sh
cd usrp-rc/reflector
make
make check            # optional
sudo make install
sudo systemctl daemon-reload
sudo systemctl enable --now usrp-reflector
```

`make install` puts `/usr/local/bin/usrp-reflector` and the systemd unit in place. It
copies `usrp-reflector.conf.sample` to `/etc/usrp-rc/usrp-reflector.conf` if that file
does not exist. Edit the configuration, then restart the service.

To examine a configuration: `usrp-reflector --check -c /etc/usrp-rc/usrp-reflector.conf`.
To see each dropped packet: `-v`.

## 3. Configuration

```ini
[reflector]
port = 34001

[groups]
# name = passphrase [pcm|opus|multi]
# A repeater that sends this passphrase joins under its own link.name.
k0usy = sunflower

[repeaters]
# name = address:port [pcm|opus|multi]
# Static: for ASL and other devices that can't register.
asl1 = 198.51.100.21:34002
```

### 3.1 `[reflector]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `port` | `34001` | 1-65535 | The only port: registrations and audio for all repeaters. The default is the usrp-rc default `link.remote_port`. |
| `bind_address` | `0.0.0.0` | | IPv4 address on which the reflector receives |
| `floor_timeout_ms` | `1000` | 100-60000 | The floor is released after this time with no packet from the talker |
| `log_level` | `info` | `error`, `warn`, `info`, `debug` | `debug` shows each dropped packet |
| `opus_bitrate` | `8000` | 4000-64000 | For audio that the reflector encodes |
| `opus_frame_ms` | `60` | 20, 40, 60 | For audio that the reflector encodes |
| `status_interval_min` | `60` | 0-1440 | Interval of the `CONNECTED` log line. 0 = no line. |

### 3.2 `[groups]`

`name = passphrase [codec]`. The codec is optional. The default is `multi`, because usrp-rc
plays both PCM and Opus.

- A group admits each repeater that sends its passphrase. To stop all of a group's
  repeaters, remove the line and restart the reflector.
- Each group has a different passphrase: 1 to 32 characters, no spaces.
- Group names have the same characters as repeater names.

### 3.3 `[repeaters]`

`name = address:port [codec]`. The codec is optional. The default is `pcm`, for ASL and
other legacy USRP devices. The address can be a host name. It is resolved at start.

### 3.4 Names

A name is 1 to 16 letters, digits, `-`, `_` or `/`. Each repeater on the reflector has a
different name. A registration with the name of a static repeater is rejected. If two
registered repeaters use the same name, the most recent registration is used.

### 3.5 Limits

| Item | Limit |
| --- | --- |
| Repeaters, static and registered | 64 |
| Groups | 16 |

## 4. Registration

| Event | Result |
| --- | --- |
| A registration with a known passphrase | The name is bound to the source address. Reply: `REGISTERED`. |
| The same name from a new address (the NAT changed it) | The binding moves to the new address |
| A new name from a bound address | The old name is removed, and the new name is bound |
| A registration with an unknown passphrase, a name that is not valid, or the name of a static repeater | Reply: `REJECTED` |
| No packet from a registered repeater for 60 s | The binding is removed |

Each change is one log line:

| Log | Meaning |
| --- | --- |
| `REGISTERED name (group) address` | A new binding |
| `MOVED name (group) old -> new` | The NAT changed the address of the repeater |
| `REPLACED name (group)` | The repeater at that address registered with a new name |
| `LOST name (group)` | No packet for 60 s |
| `REJECTED 'name' from address: why` | At most once each 30 s for each address |
| `KEY name codec`, `UNKEY name codec (why, time, packets)` | The floor |
| `CONNECTED n: names (group), name (static)` | Each `status_interval_min`. The repeaters that are connected now. `(static, quiet)`: no packet from that static repeater for 60 s. It is not in the count. |

A restart of the reflector removes all bindings. Each repeater registers again in its
next registration, at most 15 s later.

## 5. Protocol

Registration uses the USRP PING packet (type 3): the 32-byte USRP header with all fields
0 except `type`, then NUL-terminated ASCII strings.

| Direction | Strings |
| --- | --- |
| Repeater to reflector | The name, then the passphrase |
| Reflector to repeater | `REGISTERED` or `REJECTED` |

The reflector takes PING, TEXT, DTMF and all other packets that are not audio before the
floor. They are never relayed, and a PING from the talker does not end its transmission.
A PING with no strings is a keepalive: it keeps a binding, but does not make one.

The reflector names the talker in a USRP TEXT packet (type 2): the 32-byte USRP header
with all fields 0 except `type`, then `SRC name` and a NUL. The name is the name of the
talker in the reflector: its `link.name`, or its line in `[repeaters]`. The reflector sends
this packet immediately before the first audio packet of each transmission, and
immediately before each unkey. This includes the unkey that the reflector sends when the
floor times out. Only registered repeaters get the packet. A static repeater does not.
