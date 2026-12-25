.DEFAULT_GOAL := all

KSRC ?= /lib/modules/$(shell uname -r)/build
FW ?=
KHEADERS ?= kheaders

CLANG ?= clang
LD ?= aarch64-linux-gnu-ld
READELF ?= aarch64-linux-gnu-readelf

KVER ?= $(shell uname -r)
VERMAGIC ?= vermagic=$(KVER) SMP preempt mod_unload modversions aarch64

COMMON = -target aarch64-linux-gnu -nostdinc -std=gnu11 \
	-D__KERNEL__ -DMODULE \
	-DKBUILD_MODNAME=\"mon_helper\" \
	-DKBUILD_MODFILE=\"mon_helper\" \
	-DKBUILD_BASENAME=\"mon_helper\" \
	-mlittle-endian -mgeneral-regs-only \
	-mstack-protector-guard=sysreg -mstack-protector-guard-reg=sp_el0 \
	-mstack-protector-guard-offset=1592 \
	-mbranch-protection=pac-ret+leaf -ffixed-x18 \
	-fno-PIE -fno-strict-aliasing -fno-common -fshort-wchar \
	-fno-asynchronous-unwind-tables -fasynchronous-unwind-tables \
	-fno-stack-check -fno-stack-clash-protection -fno-builtin-wcslen \
	-fomit-frame-pointer -ftrivial-auto-var-init=zero \
	-fstack-protector-strong \
	-fsanitize=shadow-call-stack \
	-fsanitize=array-bounds -fsanitize=local-bounds \
	-fsanitize-undefined-trap-on-error \
	-include $(KHEADERS)/include/linux/compiler-version.h \
	-include $(KHEADERS)/include/linux/kconfig.h \
	-include $(KHEADERS)/include/linux/compiler_types.h \
	-I$(KHEADERS)/arch/arm64/include \
	-I$(KHEADERS)/arch/arm64/include/generated \
	-I$(KHEADERS)/include \
	-I$(KHEADERS)/arch/arm64/include/uapi \
	-I$(KHEADERS)/arch/arm64/include/generated/uapi \
	-I$(KHEADERS)/include/uapi \
	-I$(KHEADERS)/include/generated/uapi \
	-I.

headers:
	@test -f $(KHEADERS)/include/generated/autoconf.h || { \
		test -n "$(FW)" || { \
			echo "set KHEADERS to extracted kernel headers or FW to extracted firmware" >&2; \
			exit 1; \
		}; \
		mkdir -p $(KHEADERS); \
		tar -xJf $(FW)/sys/kheaders.tar.xz -C $(KHEADERS); \
	}

mon_helper.o: mon_helper.c headers
	$(CLANG) $(COMMON) -fsanitize=kcfi -c mon_helper.c -o $@

mon_helper.mod.o: mon_helper.mod.c headers
	$(CLANG) $(COMMON) -c mon_helper.mod.c -o $@

module.lds: $(KSRC)/scripts/module.lds.S headers
	$(CLANG) -E -P -x c -nostdinc -D__KERNEL__ \
		-include "$(KHEADERS)/include/linux/kconfig.h" \
		-I"$(KHEADERS)/arch/arm64/include" \
		-I"$(KHEADERS)/arch/arm64/include/generated" \
		-I"$(KHEADERS)/include" \
		-I"$(KHEADERS)/arch/arm64/include/uapi" \
		-I"$(KHEADERS)/arch/arm64/include/generated/uapi" \
		-I"$(KHEADERS)/include/uapi" \
		-I"$(KHEADERS)/include/generated/uapi" \
		"$(KSRC)/scripts/module.lds.S" -o $@
	sed -i 's/1UL/1/g' $@

mon_helper.ko: mon_helper.o mon_helper.mod.o module.lds
	$(LD) -r -EL --build-id=sha1 -z noexecstack -z norelro \
		-T module.lds -o $@ mon_helper.o mon_helper.mod.o
	$(READELF) -p .modinfo $@ | grep -Fq '$(VERMAGIC)' || { \
		echo "vermagic mismatch" >&2; rm -f $@; exit 1; }

scscmon: scscmon.c
	$(CC) $(CFLAGS) -o $@ scscmon.c

all: scscmon mon_helper.ko

clean:
	rm -f scscmon mon_helper.o mon_helper.mod.o mon_helper.ko module.lds

.PHONY: all clean headers
