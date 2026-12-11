# SPDX-License-Identifier: GPL-2.0
# Wrapper used by DKMS, Yocto (module.bbclass) and manual builds.
# Buildroot's kernel-module infra calls Kbuild directly and skips this file.

KERNEL_SRC ?= /lib/modules/$(shell uname -r)/build
ARCH ?= arm
CPP ?= cpp
DTC ?= dtc

DTBS := $(patsubst %.dts,%.dtb,$(wildcard dts/*.dts))

all: modules

modules modules_install:
	$(MAKE) -C $(KERNEL_SRC) M=$(CURDIR) $@

# Needs a full kernel source tree: header packages don't ship the SoC .dtsi files.
dtbs: $(DTBS)

dts/%.dtb: dts/%.dts
	$(CPP) -nostdinc -undef -x assembler-with-cpp -D__DTS__ \
		-I $(KERNEL_SRC)/scripts/dtc/include-prefixes \
		-I $(KERNEL_SRC)/arch/$(ARCH)/boot/dts/allwinner \
		$< | $(DTC) -@ -I dts -O dtb -o $@ -

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(CURDIR) clean
	rm -f dts/*.dtb

.PHONY: all modules modules_install dtbs clean
