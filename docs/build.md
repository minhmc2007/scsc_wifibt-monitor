# Build

`make` builds two things:

- `scscmon` from `scscmon.c` with the host C compiler.
- `mon_helper.ko` from `mon_helper.c` and `mon_helper.mod.c`.

The module build uses `clang`, `aarch64-linux-gnu-ld`, and extracted kernel headers. It does not run a full kernel build.

Set paths when needed:

```sh
make KSRC=/path/to/kernel KHEADERS=/path/to/kheaders
```

Variables:

- `KSRC` — kernel source tree; default `/lib/modules/$(uname -r)/build`
- `KHEADERS` — extracted kernel headers; default `kheaders`
- `FW` — extracted firmware tree containing `sys/kheaders.tar.xz`

If `KHEADERS` does not exist, `make FW=/path/to/firmware` extracts `sys/kheaders.tar.xz` into `KHEADERS`.

Clean:

```sh
make clean
```

The Makefile checks that the module vermagic matches the running kernel string. Pass `VERMAGIC=...` to override it.

The module needs only the existing `scsc_wlan` symbols. Do not build or replace the stock driver.
