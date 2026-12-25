# scsc_wifibt-monitor

Monitor mode for the Samsung `scsc_wifibt` Wi-Fi on SM-A556E.

`scscmon` is an airmon-ng style tool. `mon_helper.ko` sets `monitor_vif_num=1` during monitor start so the driver uses VIF1 only.

Tested on firmware `A556EXXUIEZJ1` (`scsc-fw-release_10_2`, MX140). The helper offset `+0xf8` matches that build's `scsc_wlan.ko`; other builds may need a new offset.

License: GPL-2.0. See [LICENSE](LICENSE).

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

## Q&A

**Can I hack Wi-Fi using my phone?**
Yes, but please don't do that.

**Is this a virus?**
Go read the source code yourself, ok?

**Is this safe?**
No kernel panic was found in my tests. Use at your own risk.

More info: [docs/usage.md](docs/usage.md), [docs/build.md](docs/build.md), [docs/technical.md](docs/technical.md).
