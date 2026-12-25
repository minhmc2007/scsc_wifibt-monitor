# Technical notes

## Working path

`wlan0` is VIF1 (`SLSI_NET_INDEX_MONITOR`). Stock driver monitor mode is designed for this slot.

Sequence:

1. Bring `wlan0` down while it is still managed.
2. Set `wlan0` type to monitor with `iw dev wlan0 set type monitor`.
3. Bring `wlan0` up. `slsi_net_open()` calls `slsi_start_monitor_mode()` and adds VIF1 with `FAPI_VIFTYPE_MONITOR`.
4. Set channel with `iw dev wlan0 set channel 132`. This calls `slsi_set_monitor_channel()` and sends `MLME_CONFIGURE_MONITOR_MODE_REQ`.
5. Read raw frames on `wlan0` with an `AF_PACKET` socket.

`scscmon` counts radiotap records only when `rtlen >= 8` and `rtlen < frame length`, and counts beacons when the first 802.11 byte is `0x80`. Header-only radiotap records (`rtlen == frame length`) are not real 802.11 frames.

Verified capture on SM-A556E (firmware `A556EXXUIEZJ1`): `frames=3 radiotap=0 beacons=0` in 3 seconds on channel 132.

`scscmon` runs these steps and reads frames with an `AF_PACKET` socket in the same process.

## Why `monitor_vif_num=1`

`slsi_start_monitor_mode()` adds VIF1, then if `monitor_vif_num == 2` it tries to add VIF2 (`p2p0` slot) on the same netdev. VIF2 add fails or times out; on timeout the driver triggers firmware panic and then deletes VIF1 (the wlan0 slot). That breaks Wi-Fi state.

The helper sets `monitor_vif_num=1` so only VIF1 is added. `slsi_stop_monitor_mode()` resets the variable to `2`; the helper also restores `2` when unloaded.

## Dynamic `mon0` failure

Dynamic `mon0` is assigned VIF3 (`SLSI_NET_INDEX_P2PX_SWLAN`). Firmware panic `0x22a0` in `dpif_rx.c` happens when this VIF receives data. Do not test monitor bring-up on dynamic `mon0`.

## Restore path

Bringing monitor `wlan0` down calls `slsi_vif_cleanup()` for `FAPI_VIFTYPE_MONITOR`, which calls `slsi_stop_monitor_mode()`. It deletes VIF1, changes `dev->type` back to `ARPHRD_ETHER`, and deactivates the VIF.

After that:

1. `iw dev wlan0 set type managed` changes `iftype` while inactive.
2. `ip link set wlan0 up` opens the managed interface.
3. `wpa_supplicant` and `wificond` resume.
4. Wi-Fi reconnects and normal data works.

Verified final state: `wlan0` managed, connected to the original SSID, data socket OK, `monitor_vif_num=2`, `monitor_vif_set=1`, helper unloaded.

## Helper implementation

The helper uses a kprobe on `slsi_start_monitor_mode`. At init it resolves the runtime address of `monitor_vif_num` by reading the relocated `ADRP`/`LDR` pair at `slsi_start_monitor_mode+0xf8` in the loaded `scsc_wlan` module. The `+0xf8` offset is tied to firmware `A556EXXUIEZJ1` (`scsc_wlan.ko` from that build); other builds may need a new offset.

- `ADRP X8, page`
- `LDR W8, [X8, offset]` (32-bit LDR: offset is `imm12 << 2`)

It sets the variable to `1` on load and in the probe handler. On unload it writes `2` back to restore the stock default.
