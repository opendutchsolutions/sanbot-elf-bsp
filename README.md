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

## Drivers

| Driver | What | Source |
|---|---|---|
| `sun8i-drm` | A83T display pipeline: DE2 mixer, TCON, MIPI DSI, HDMI | v6.18 `drivers/gpu/drm/sun4i` + Sanbot_Elf_tablet_patches 0004-0006 |
| `panel-qihan-lcd` | Qihan 1920x1200 MIPI DSI panel | Sanbot_Elf_tablet_patches 0003 |

`sun8i-drm` is the stock sun4i DRM code built as one module without exported
symbols, so it can sit next to the stock drivers, built in or not. The device
tree gives the display pipeline nodes `sanbot,` compatibles, so only
`sun8i-drm` binds them. The code is from v6.18 (LTS), so DKMS only builds it
for 6.18 kernels (Armbian `current`).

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

Two packages, attached to each GitHub release (tag `vX.Y.Z` matching `debian/changelog`):

- `sanbot-elf-bsp-dkms`: the drivers, rebuilt by DKMS for every installed kernel. Pulls in
  `linux-headers-current-sunxi`.
- `sanbot-elf-dtb`: the DTB in `/boot/sanbot-elf`. It sets `fdtdir` and `fdtfile` in
  `/boot/armbianEnv.txt`, so kernel upgrades don't touch it.

```sh
KERNEL_SRC=/path/to/linux-6.18 dpkg-buildpackage -us -uc -b
sudo apt install ../sanbot-elf-bsp-dkms_*.deb ../sanbot-elf-dtb_*.deb
```

## License

Drivers: GPL-2.0 (see `LICENSE`). Device tree: GPL-2.0-or-later OR MIT.
