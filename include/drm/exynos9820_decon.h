/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _DRM_EXYNOS9820_DECON_H_
#define _DRM_EXYNOS9820_DECON_H_

#include <linux/kconfig.h>
#include <linux/notifier.h>

#if IS_REACHABLE(CONFIG_DRM_EXYNOS9820_DECON)
int s10_panel_backlight_register_notifier(struct notifier_block *nb);
void s10_panel_backlight_unregister_notifier(struct notifier_block *nb);
#else
static inline int s10_panel_backlight_register_notifier(struct notifier_block *nb)
{
	return 0;
}

static inline void s10_panel_backlight_unregister_notifier(struct notifier_block *nb)
{
}
#endif

#endif /* _DRM_EXYNOS9820_DECON_H_ */
