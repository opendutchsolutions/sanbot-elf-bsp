// SPDX-License-Identifier: GPL-2.0+
/*
 * Panel driver for the "qihan_lcd" 1920x1200 MIPI DSI panel on the Sanbot
 * Elf tablet (Allwinner A83T, board name "octopus_qh106").
 *
 * The power and init sequences follow the stock firmware's panel driver.
 *
 * Supplies: "power" is AXP813 SW ("vcc-lcd-panel") and the optional
 * "vcc-mipi" is AXP813 DLDO2 (3.3V). The 1.8V MIPI rail (ELDO2) is the
 * DSI host's "vcc-dsi" supply, not handled here.
 *
 * Open questions:
 *  - The lane count isn't in the board configuration; 4 lanes is used.
 *  - The panel reset line isn't identified; it is modeled as one optional
 *    "reset" GPIO.
 */

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>

struct qihan_lcd {
	struct drm_panel	panel;
	struct mipi_dsi_device	*dsi;

	struct regulator	*power;		/* AXP813 reg_sw, "vcc-lcd-panel" */
	struct regulator	*vcc_mipi;	/* optional; AXP813 dldo2, "vcc-mipi" */
	struct gpio_desc	*reset;		/* optional */
};

static inline struct qihan_lcd *panel_to_qihan_lcd(struct drm_panel *panel)
{
	return container_of(panel, struct qihan_lcd, panel);
}

/*
 * Power on, with the stock firmware's delays, then a reset pulse.
 */
static int qihan_lcd_power_on(struct qihan_lcd *ctx)
{
	int ret;

	ret = regulator_enable(ctx->power);
	if (ret)
		return ret;
	usleep_range(1000, 2000);

	if (ctx->vcc_mipi) {
		ret = regulator_enable(ctx->vcc_mipi);
		if (ret)
			return ret;
	}
	msleep(110);

	/*
	 * The stock sequence has a third power stage here; its rail is not
	 * identified, so it is left out.
	 */
	msleep(5);

	/* Reset pulse */
	if (ctx->reset) {
		gpiod_set_value_cansleep(ctx->reset, 1);
		usleep_range(10000, 12000);
		gpiod_set_value_cansleep(ctx->reset, 0);
		msleep(20);
	}

	return 0;
}

static void qihan_lcd_power_off(struct qihan_lcd *ctx)
{
	if (ctx->vcc_mipi)
		regulator_disable(ctx->vcc_mipi);
	msleep(5);

	regulator_disable(ctx->power);
}

/*
 * Init: the standard minimal DCS sequence (soft reset, exit sleep,
 * display on), with the stock firmware's delays.
 */
static int qihan_lcd_panel_init(struct qihan_lcd *ctx)
{
	struct mipi_dsi_device *dsi = ctx->dsi;
	int ret;

	ret = mipi_dsi_dcs_soft_reset(dsi);
	if (ret < 0)
		return ret;
	msleep(120);

	ret = mipi_dsi_dcs_exit_sleep_mode(dsi);
	if (ret < 0)
		return ret;
	msleep(150);

	ret = mipi_dsi_dcs_set_display_on(dsi);
	if (ret < 0)
		return ret;
	msleep(10);

	return 0;
}

/*
 * Power on (100ms), then panel init (200ms). The DSI host starts the
 * video stream; the 400ms wait before the backlight is in .enable().
 */
static int qihan_lcd_prepare(struct drm_panel *panel)
{
	struct qihan_lcd *ctx = panel_to_qihan_lcd(panel);
	int ret;

	ret = qihan_lcd_power_on(ctx);
	if (ret)
		return ret;
	msleep(100);

	ret = qihan_lcd_panel_init(ctx);
	if (ret) {
		qihan_lcd_power_off(ctx);
		return ret;
	}
	msleep(200);

	return 0;
}

static int qihan_lcd_enable(struct drm_panel *panel)
{
	/* Wait 400ms after the video stream starts before the backlight */
	msleep(400);

	return 0;
}

/*
 * Power down: display off + 20ms, sleep in + 80ms (200ms total), then
 * power off (500ms).
 */
static int qihan_lcd_disable(struct drm_panel *panel)
{
	struct qihan_lcd *ctx = panel_to_qihan_lcd(panel);
	struct mipi_dsi_device *dsi = ctx->dsi;

	mipi_dsi_dcs_set_display_off(dsi);
	msleep(20);
	mipi_dsi_dcs_enter_sleep_mode(dsi);
	msleep(80);

	return 0;
}

static int qihan_lcd_unprepare(struct drm_panel *panel)
{
	struct qihan_lcd *ctx = panel_to_qihan_lcd(panel);

	msleep(200);
	qihan_lcd_power_off(ctx);
	msleep(500);

	return 0;
}

/*
 * 1920x1200, 150MHz dot clock, htotal 2044, vtotal 1224.
 */
static const struct drm_display_mode qihan_lcd_default_mode = {
	.clock		= 150000,

	/*
	 * The board's hbp/vbp (80/16) include the sync pulse width:
	 *   h: 80 = hsync 16 + back porch 64, so hfp = 2044 - 1920 - 16 - 64 = 44
	 *   v: 16 = vsync 8 + back porch 8,   so vfp = 1224 - 1200 - 8 - 8 = 8
	 */
	.hdisplay	= 1920,
	.hsync_start	= 1920 + 44,
	.hsync_end	= 1920 + 44 + 16,
	.htotal		= 2044,

	.vdisplay	= 1200,
	.vsync_start	= 1200 + 8,
	.vsync_end	= 1200 + 8 + 8,
	.vtotal		= 1224,

	.width_mm	= 188,
	.height_mm	= 117,

	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int qihan_lcd_get_modes(struct drm_panel *panel,
				struct drm_connector *connector)
{
	struct qihan_lcd *ctx = panel_to_qihan_lcd(panel);
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &qihan_lcd_default_mode);
	if (!mode) {
		dev_err(&ctx->dsi->dev, "failed to add mode %ux%u@%u\n",
			qihan_lcd_default_mode.hdisplay,
			qihan_lcd_default_mode.vdisplay,
			drm_mode_vrefresh(&qihan_lcd_default_mode));
		return -ENOMEM;
	}

	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);

	connector->display_info.width_mm = mode->width_mm;
	connector->display_info.height_mm = mode->height_mm;

	return 1;
}

static const struct drm_panel_funcs qihan_lcd_funcs = {
	.prepare = qihan_lcd_prepare,
	.enable = qihan_lcd_enable,
	.disable = qihan_lcd_disable,
	.unprepare = qihan_lcd_unprepare,
	.get_modes = qihan_lcd_get_modes,
};

static int qihan_lcd_dsi_probe(struct mipi_dsi_device *dsi)
{
	struct qihan_lcd *ctx;
	int ret;

	ctx = devm_kzalloc(&dsi->dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, ctx);
	ctx->dsi = dsi;

	dev_info(&dsi->dev, "qihan_lcd: probe entered\n");

	drm_panel_init(&ctx->panel, &dsi->dev, &qihan_lcd_funcs,
		       DRM_MODE_CONNECTOR_DSI);

	ctx->power = devm_regulator_get(&dsi->dev, "power");
	if (IS_ERR(ctx->power))
		return dev_err_probe(&dsi->dev, PTR_ERR(ctx->power),
				     "Couldn't get power regulator\n");
	dev_info(&dsi->dev, "qihan_lcd: got power regulator\n");

	ctx->vcc_mipi = devm_regulator_get_optional(&dsi->dev, "vcc-mipi");
	if (IS_ERR(ctx->vcc_mipi))
		ctx->vcc_mipi = NULL;

	ctx->reset = devm_gpiod_get_optional(&dsi->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(&dsi->dev, PTR_ERR(ctx->reset),
				     "Couldn't get reset GPIO\n");
	dev_info(&dsi->dev, "qihan_lcd: got reset gpio (or none), about to check backlight\n");

	ret = drm_panel_of_backlight(&ctx->panel);
	if (ret)
		return dev_err_probe(&dsi->dev, ret,
				     "drm_panel_of_backlight failed\n");
	dev_info(&dsi->dev, "qihan_lcd: got backlight, adding panel\n");

	drm_panel_add(&ctx->panel);
	dev_info(&dsi->dev, "qihan_lcd: panel added, attaching mipi_dsi\n");

	/*
	 * Non-burst video mode, RGB888: the board configuration sets neither,
	 * so the stock driver's defaults apply.
	 */
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO;
	dsi->format = MIPI_DSI_FMT_RGB888;
	/*
	 * 4 lanes: the D-PHY PLL doesn't lock at 2 lanes, which would need
	 * 1.8Gbps per lane.
	 */
	dsi->lanes = 4;

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		dev_err_probe(&dsi->dev, ret, "qihan_lcd: mipi_dsi_attach failed\n");
		drm_panel_remove(&ctx->panel);
		return ret;
	}
	dev_info(&dsi->dev, "qihan_lcd: mipi_dsi_attach succeeded, probe complete\n");

	return 0;
}

static void qihan_lcd_dsi_remove(struct mipi_dsi_device *dsi)
{
	struct qihan_lcd *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id qihan_lcd_of_match[] = {
	{ .compatible = "qihan,qihan-lcd", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, qihan_lcd_of_match);

static struct mipi_dsi_driver qihan_lcd_driver = {
	.probe = qihan_lcd_dsi_probe,
	.remove = qihan_lcd_dsi_remove,
	.driver = {
		.name = "panel-qihan-lcd",
		.of_match_table = qihan_lcd_of_match,
	},
};
module_mipi_dsi_driver(qihan_lcd_driver);

MODULE_DESCRIPTION("Qihan MIPI-DSI LCD panel (Sanbot Elf / octopus_qh106)");
MODULE_LICENSE("GPL");
