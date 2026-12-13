/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Disable gsd-power (GNOME 48) ALS ambient-brightness control in the deck
 * session while keeping org.gnome.settings-daemon.plugins.power ambient-enabled
 * active for deck's PhoshBrightnessManager, phosh-mobile-settings, and
 * gnome-control-center.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef gboolean (*g_settings_get_boolean_fn)(GSettings *settings, const gchar *key);

static g_settings_get_boolean_fn real_g_settings_get_boolean_sym(void)
{
	static g_settings_get_boolean_fn cached;
	g_settings_get_boolean_fn fn = __atomic_load_n(&cached, __ATOMIC_ACQUIRE);

	if (fn)
		return fn;

	fn = (g_settings_get_boolean_fn)dlsym(RTLD_NEXT, "g_settings_get_boolean");
	if (!fn) {
		fprintf(stderr, "libbeyond2lte-gsd-no-ambient: dlsym(g_settings_get_boolean) failed: %s\n",
			dlerror());
		abort();
	}

	__atomic_store_n(&cached, fn, __ATOMIC_RELEASE);
	return fn;
}

gboolean g_settings_get_boolean(GSettings *settings, const gchar *key)
{
	g_settings_get_boolean_fn real_fn = real_g_settings_get_boolean_sym();

	if (G_IS_SETTINGS(settings) && key && strcmp(key, "ambient-enabled") == 0) {
		gchar *schema_id = NULL;

		g_object_get(settings, "schema-id", &schema_id, NULL);
		if (schema_id && strcmp(schema_id, "org.gnome.settings-daemon.plugins.power") == 0) {
			g_free(schema_id);
			return FALSE;
		}
		g_free(schema_id);
	}

	return real_fn(settings, key);
}
