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

$(eval $(kernel-module))
$(eval $(generic-package))
