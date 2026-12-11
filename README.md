# sanbot-elf-bsp

Unofficial Linux BSP for the Sanbot Elf: DKMS drivers + device tree for Buildroot, Yocto and Armbian.
Not affiliated with Qihan.

| Path | What |
|---|---|
| `drivers/` | Out-of-tree kernel drivers (one directory per driver) |
| `dts/` | Board device tree for the Allwinner A83T head tablet, plus the SoC nodes stock kernels lack (`sun8i-a83t.dtsi`) |
| `buildroot/` | `BR2_EXTERNAL` tree |
| `meta-sanbot-elf/` | Yocto layer |
| `debian/` | DKMS `.deb` packaging (Armbian / Debian) |
| `modprobe.d/` | Blacklist for the stock display modules `sun8i-drm` replaces |

## Drivers

| Driver | What | Source |
|---|---|---|
| `sun8i-drm` | A83T display pipeline: DE2 mixer, TCON, MIPI DSI, HDMI | v6.12 `drivers/gpu/drm/sun4i` + Sanbot_Elf_tablet_patches 0004-0006 |
| `panel-qihan-lcd` | Qihan 1920x1200 MIPI DSI panel | Sanbot_Elf_tablet_patches 0003 |

`sun8i-drm` is the stock sun4i DRM code built as one module without exported
symbols, so it can sit next to the stock modules. Those match the same device
tree nodes, so `modprobe.d/sanbot-elf-bsp.conf` blacklists them: the stock
kernel needs `CONFIG_DRM_SUN4I=m`, not `=y`. The code is from v6.12, so DKMS
only builds it for 6.12 kernels (Armbian `current`).

## Adding a driver

1. Create `drivers/<name>/` with the source and a `Kbuild` (`obj-m += <name>.o`).
2. Add `obj-m += drivers/<name>/` to the top-level `Kbuild`.
3. Add a `BUILT_MODULE_NAME[n]` block to `dkms.conf`.

## Building

```sh
make                                # modules, against the running kernel
make KERNEL_SRC=/path/to/linux      # modules, against another kernel tree
make dtbs KERNEL_SRC=/path/to/linux # DTB; needs full kernel sources (headers lack the SoC .dtsi)
```

Cross compiling: add `ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-`.

### Buildroot

```sh
make BR2_EXTERNAL=/path/to/sanbot-elf-bsp/buildroot menuconfig
```

Enable `BR2_PACKAGE_SANBOT_ELF_BSP`. For the DTB, set
`BR2_LINUX_KERNEL_CUSTOM_DTS_PATH="$(BR2_EXTERNAL_SANBOT_ELF_PATH)/../dts/sun8i-a83t-sanbot.dts $(BR2_EXTERNAL_SANBOT_ELF_PATH)/../dts/sun8i-a83t.dtsi"`.

### Yocto

```sh
bitbake-layers add-layer /path/to/sanbot-elf-bsp/meta-sanbot-elf
```

Add `sanbot-elf-bsp` to `IMAGE_INSTALL`. The layer targets scarthgap.

### Armbian / Debian

```sh
dpkg-buildpackage -us -uc -b
sudo apt install ../sanbot-elf-bsp-dkms_*.deb
```

DKMS rebuilds the drivers for every installed kernel; it needs the matching `linux-headers` package.

## License

Drivers: GPL-2.0 (see `LICENSE`). Device tree: GPL-2.0-or-later OR MIT.
