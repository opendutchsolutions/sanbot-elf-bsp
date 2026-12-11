// SPDX-License-Identifier: GPL-2.0
/*
 * One module for the drivers the in-tree build splits over sun4i-drm,
 * sun4i-tcon, sun8i-mixer, sun6i_mipi_dsi and sun8i-drm-hdmi. Keeping them
 * in one module means no exported symbols that clash with the stock ones.
 *
 * The stock drivers may be built in, so this module matches its own
 * "sanbot," compatibles (set in dts/sun8i-a83t.dtsi) and registers its
 * platform drivers under "sanbot-" names.
 */

#include <linux/module.h>
#include <linux/platform_device.h>

#include <drm/drm_drv.h>

extern struct platform_driver sun4i_drv_platform_driver;
extern struct platform_driver sun4i_tcon_platform_driver;
extern struct platform_driver sun8i_mixer_platform_driver;
extern struct platform_driver sun6i_dsi_platform_driver;
extern struct platform_driver sun8i_dw_hdmi_pltfm_driver;
extern struct platform_driver sun8i_hdmi_phy_driver;

static struct platform_driver * const sun8i_drm_drivers[] = {
	&sun8i_hdmi_phy_driver,
	&sun8i_dw_hdmi_pltfm_driver,
	&sun6i_dsi_platform_driver,
	&sun8i_mixer_platform_driver,
	&sun4i_tcon_platform_driver,
	&sun4i_drv_platform_driver,
};

static int __init sun8i_drm_init(void)
{
	if (drm_firmware_drivers_only())
		return -ENODEV;

	return platform_register_drivers(sun8i_drm_drivers,
					 ARRAY_SIZE(sun8i_drm_drivers));
}
module_init(sun8i_drm_init);

static void __exit sun8i_drm_exit(void)
{
	platform_unregister_drivers(sun8i_drm_drivers,
				    ARRAY_SIZE(sun8i_drm_drivers));
}
module_exit(sun8i_drm_exit);

MODULE_DESCRIPTION("Allwinner A83T display pipeline for the Sanbot Elf");
MODULE_LICENSE("GPL");
