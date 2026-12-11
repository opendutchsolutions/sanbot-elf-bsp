################################################################################
#
# sanbot-elf-bsp
#
################################################################################

SANBOT_ELF_BSP_VERSION = local
SANBOT_ELF_BSP_SITE = $(BR2_EXTERNAL_SANBOT_ELF_PATH)/..
SANBOT_ELF_BSP_SITE_METHOD = local
SANBOT_ELF_BSP_LICENSE = GPL-2.0
SANBOT_ELF_BSP_LICENSE_FILES = LICENSE

define SANBOT_ELF_BSP_INSTALL_MODPROBE_CONF
	$(INSTALL) -D -m 0644 $(@D)/modprobe.d/sanbot-elf-bsp.conf \
		$(TARGET_DIR)/etc/modprobe.d/sanbot-elf-bsp.conf
endef
SANBOT_ELF_BSP_POST_INSTALL_TARGET_HOOKS += SANBOT_ELF_BSP_INSTALL_MODPROBE_CONF

$(eval $(kernel-module))
$(eval $(generic-package))
