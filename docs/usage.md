# Usage

`scscmon` is an airmon-ng style CLI. Default interface is `wlan0`, default channel is `132`, default capture time is `3` seconds.

## Check

```sh
./scscmon check
```

Shows driver, chipset, interface type, connection state, monitor parameters, helper state, and `wpa_supplicant`/`wificond` PIDs.

Expected defaults: `wlan0` is `managed` and connected, `monitor_vif_num=2`, `monitor_vif_set=1`, helper unloaded.

## Start

```sh
./scscmon start [iface] [channel]
```

Pauses Wi-Fi daemons, loads `mon_helper.ko`, sets the interface to `monitor`, brings it up, and sets the channel. The daemons stay paused until `stop`.

## Capture

```sh
./scscmon test [iface] [channel] [seconds]
```

One-shot command. It starts monitor mode, counts frames with radiotap headers and beacons, restores managed mode, unloads the helper, resumes Wi-Fi, and waits until a TCP connection bound to the interface works. Restore also runs if startup fails.

## Stop

```sh
./scscmon stop [iface]
```

## Unload wonder

```sh
./scscmon --unload-wonder
./scscmon --unload-wonder start wlan0
```

The stock `wonder` virtual mac80211 module creates a phy with no `device/net`. `airmon-ng` treats it as a lost phy and loops a `[y/n]` prompt, which breaks wifite. The flag unloads `wonder` only when its refcount is `0`.

Brings the interface down, sets type `managed`, unloads `mon_helper.ko`, brings it up, resumes `wpa_supplicant` and `wificond`, then waits for association and checks TCP data.

`start` saves daemon PIDs to `/tmp/scscmon.state`; `stop` uses that file and removes it.

Do not leave monitor mode active. Always run `stop` after `start`, or use `test`.
