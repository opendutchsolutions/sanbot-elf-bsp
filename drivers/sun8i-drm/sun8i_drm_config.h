/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Force-included into every file of this module. Builds only the A83T (DE2)
 * paths, whatever the running kernel's config says: drops the DE1 frontend
 * and the H6/R40 TCON TOP, so nothing links against those stock modules.
 */
#undef CONFIG_DRM_SUN4I_BACKEND
#undef CONFIG_DRM_SUN4I_BACKEND_MODULE
#undef CONFIG_DRM_SUN8I_TCON_TOP
#undef CONFIG_DRM_SUN8I_TCON_TOP_MODULE
