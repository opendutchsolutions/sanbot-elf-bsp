# sanbot-elf-bsp

Unofficial Linux BSP for the Sanbot Elf: DKMS drivers + device tree for Buildroot, Yocto and Armbian.
Not affiliated with Qihan.

| Path | What |
|---|---|
| `drivers/` | Out-of-tree kernel drivers (one directory per driver) |
| `dts/` | Board device tree for the Allwinner A83T head tablet, plus the SoC nodes stock kernels lack (`sun8i-a83t.dtsi`), and overlays (`*.dtso`) |
| `usb-gadget/` | USB network gadget script and NetworkManager profile |
| `firmware/` | Copies the touchscreen firmware out of the tablet's Android at boot |
| `camera/` | `sanbot-camerad`, a software ISP for the rear IMX219 camera |
| `buildroot/` | `BR2_EXTERNAL` tree |
| `meta-sanbot-elf/` | Yocto layer |
| `debian/` | `.deb` packaging (Armbian / Debian) |

## Drivers

| Driver | What | Source |
|---|---|---|
| `sun8i-drm` | A83T display pipeline: DE2 mixer, TCON, MIPI DSI, HDMI | v6.18 `drivers/gpu/drm/sun4i` + Sanbot_Elf_tablet_patches 0004-0006 |
| `panel-qihan-lcd` | Qihan 1920x1200 MIPI DSI panel | Sanbot_Elf_tablet_patches 0003 |
| `silead` | GSL3680 touchscreen (Armbian's kernel doesn't build it) | v6.18 `drivers/input/touchscreen/silead.c` + Sanbot_Elf_tablet_patches 0008 |
| `uvcvideo` | UVC webcams, plus the S_FMT messages the Sanbot head camera (1d6b:0102, bcdDevice 0x0310) is controlled with | v6.18 `drivers/media/usb/uvc` + Sanbot_Elf_tablet_patches 0022, ported to 6.18 |
| `v4l2loopback` | Loopback video device for `sanbot-camerad` (Debian trixie's 0.15.0 doesn't build on 6.18) | [v4l2loopback](https://github.com/umlaeute/v4l2loopback) 0.15.4, unmodified |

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

Five packages, attached to each GitHub release (tag `vX.Y.Z` matching `debian/changelog`):

- `sanbot-elf-bsp-dkms`: the drivers, rebuilt by DKMS for every installed kernel. Pulls in
  `linux-headers-current-sunxi`.
- `sanbot-elf-dtb`: the DTB and its overlays, copied into every kernel's `/boot/dtb-<version>`
  folder (a dpkg trigger repeats this when a kernel is installed). Sets `fdtfile` in
  `/boot/armbianEnv.txt`.
- `sanbot-elf-usb-gadget`: plugged into a PC with the micro-USB OTG port, the tablet shows up
  as a USB network device. The tablet is `10.42.0.1` and gives the PC an address by DHCP:

  ```sh
  ssh root@10.42.0.1
  ```

  To turn the gadget off, enable the `sanbot-usb-host` overlay in `armbian-config`
  (System > Kernel > Manage device tree overlays) and reboot. It puts the port in host mode.
- `sanbot-elf-firmware`: the touchscreen firmware can't be redistributed, so at boot, until
  it is in place, this copies it out of the vendor `gslX680new.ko` on the tablet's Android
  eMMC (`LABEL=system`, mounted read-only) into `/lib/firmware/silead/gsl3680.fw`. It
  checks the SHA256, and needs the Android partition to still be there. It also sets
  `brcmfmac feature_disable=0x2000`: the wifi firmware's own WPA supplicant breaks WPA2.
- `sanbot-elf-camera` (armhf): the IMX219 gives raw Bayer only and the A83T has no ISP in
  mainline, so `sanbot-camerad` does that work in software and writes 820x616 YUYV into a
  v4l2loopback device, "Sanbot camera", that Cheese and other camera apps can use. The
  v4l2loopback driver comes from `sanbot-elf-bsp-dkms`. Not started by default, because it keeps the sensor streaming:

  ```sh
  sudo systemctl enable --now sanbot-elf-camera
  ```

  It also keeps the head's HD camera (a USB "Webcam gadget", 1d6b:0102) out of USB autosuspend,
  which it doesn't survive. Streaming from that camera still needs Sanbot's own control messages.

```sh
# on armhf, or cross-built with crossbuild-essential-armhf and libc6-dev:armhf
KERNEL_SRC=/path/to/linux-6.18 dpkg-buildpackage -us -uc -b -aarmhf
sudo apt install ../sanbot-elf-*.deb
```

## License

Drivers: GPL-2.0 (see `LICENSE`). Device tree: GPL-2.0-or-later OR MIT.
