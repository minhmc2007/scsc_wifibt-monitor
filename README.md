# scsc_wifibt-monitor

Monitor mode for the Samsung `scsc_wifibt` Wi-Fi on SM-A556E.

`scscmon` is an airmon-ng style tool. `mon_helper.ko` sets `monitor_vif_num=1` during monitor start so the driver uses VIF1 only.

## Build

```sh
make
```

## Run

```sh
./scscmon check
./scscmon start [iface] [channel]
./scscmon stop [iface]
./scscmon test [iface] [channel] [seconds]
./scscmon --unload-wonder [command ...]
```

`test` starts monitor mode, captures frames, then restores managed mode and checks data.

More info: [docs/usage.md](docs/usage.md), [docs/build.md](docs/build.md), [docs/technical.md](docs/technical.md).
