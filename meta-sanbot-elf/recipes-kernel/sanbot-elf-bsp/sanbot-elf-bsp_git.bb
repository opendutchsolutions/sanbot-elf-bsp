SUMMARY = "Out-of-tree kernel drivers for the Sanbot Elf robot"
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://LICENSE;md5=cddb1ca8562c38d09e789a0725fe5d7f"

inherit module

SRC_URI = "git://github.com/opendutchsolutions/sanbot-elf-bsp.git;protocol=https;branch=main"
SRCREV = "${AUTOREV}"
PV = "0.1+git"

S = "${WORKDIR}/git"

do_install:append() {
	install -Dm 0644 ${S}/modprobe.d/sanbot-elf-bsp.conf ${D}${sysconfdir}/modprobe.d/sanbot-elf-bsp.conf
}
FILES:${PN} += "${sysconfdir}/modprobe.d/sanbot-elf-bsp.conf"
