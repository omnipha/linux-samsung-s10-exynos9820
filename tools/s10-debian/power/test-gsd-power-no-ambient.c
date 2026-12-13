/* SPDX-License-Identifier: GPL-2.0-only */
#include <gio/gio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
	const gboolean expect_suppressed = (argc > 1 && strcmp(argv[1], "--suppressed") == 0);
	g_autoptr(GSettings) power = NULL;
	g_autoptr(GSettings) iface = NULL;
	g_autoptr(GSettings) dummy = NULL;
	const gchar *schema_dir = g_getenv("TEST_SCHEMA_DIR");
	g_autoptr(GSettingsSchemaSource) src = NULL;
	g_autoptr(GSettingsSchema) dummy_schema = NULL;

	g_setenv("GSETTINGS_BACKEND", "memory", TRUE);

	power = g_settings_new("org.gnome.settings-daemon.plugins.power");
	iface = g_settings_new("org.gnome.desktop.interface");

	g_assert_true(g_settings_set_boolean(power, "ambient-enabled", TRUE));
	g_assert_true(g_settings_set_boolean(power, "idle-dim", TRUE));
	g_assert_true(g_settings_set_boolean(iface, "show-battery-percentage", TRUE));

	if (expect_suppressed)
		g_assert_false(g_settings_get_boolean(power, "ambient-enabled"));
	else
		g_assert_true(g_settings_get_boolean(power, "ambient-enabled"));

	g_assert_true(g_settings_get_boolean(power, "idle-dim"));
	g_assert_true(g_settings_set_boolean(power, "idle-dim", FALSE));
	g_assert_false(g_settings_get_boolean(power, "idle-dim"));
	g_assert_true(g_settings_get_boolean(iface, "show-battery-percentage"));

	if (schema_dir) {
		src = g_settings_schema_source_new_from_directory(schema_dir, NULL, FALSE, NULL);
		g_assert_nonnull(src);
		dummy_schema = g_settings_schema_source_lookup(src, "org.omnipha.test.power", FALSE);
		g_assert_nonnull(dummy_schema);
		dummy = g_settings_new_full(dummy_schema, NULL, NULL);
		g_assert_true(g_settings_set_boolean(dummy, "ambient-enabled", TRUE));
		g_assert_true(g_settings_get_boolean(dummy, "ambient-enabled"));
	}

	return EXIT_SUCCESS;
}
