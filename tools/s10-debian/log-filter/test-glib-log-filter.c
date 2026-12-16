/* SPDX-License-Identifier: GPL-2.0-only */
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int warned_count;
static char last_warning[512];

static void capture_handler(const gchar *log_domain, GLogLevelFlags log_level,
			    const gchar *message, gpointer user_data)
{
	(void)log_domain;
	(void)log_level;
	(void)user_data;

	warned_count++;
	snprintf(last_warning, sizeof(last_warning), "%s", message ? message : "");
}

int main(int argc, char **argv)
{
	const gboolean suppressed = (argc > 1 && strcmp(argv[1], "--suppressed") == 0);

	g_log_set_handler(NULL, G_LOG_LEVEL_WARNING, capture_handler, NULL);

	/* 1. iio-not-switch mode */
	g_setenv("BEYOND2LTE_LOG_SUPPRESS", "iio-not-switch", TRUE);
	warned_count = 0;
	g_warning("Not a switch [%s]",
		  "/sys/devices/platform/soc@0/104f00c0.usi/104f0000.i2c/i2c-3/3-0028/iio:device8/../capabilities/sw");
	if (suppressed)
		g_assert_cmpint(warned_count, ==, 0);
	else
		g_assert_cmpint(warned_count, ==, 1);

	/* Real input device warning must still be emitted */
	warned_count = 0;
	g_warning("Not a switch [%s]",
		  "/sys/devices/platform/gpio-keys/input/input5/event5/../capabilities/sw");
	g_assert_cmpint(warned_count, ==, 1);

	/* 2. upower-wireless mode */
	g_setenv("BEYOND2LTE_LOG_SUPPRESS", "upower-wireless", TRUE);
	warned_count = 0;
	g_warning("did not recognize type %s, please report", "Wireless");
	if (suppressed)
		g_assert_cmpint(warned_count, ==, 0);
	else
		g_assert_cmpint(warned_count, ==, 1);

	/* Unknown non-Wireless type must still be emitted */
	warned_count = 0;
	g_warning("did not recognize type %s, please report", "BogusType");
	g_assert_cmpint(warned_count, ==, 1);
	g_assert_cmpstr(last_warning, ==, "did not recognize type BogusType, please report");

	/* Unrelated warning must still be emitted */
	warned_count = 0;
	g_warning("unrelated warning %d", 42);
	g_assert_cmpint(warned_count, ==, 1);

	return EXIT_SUCCESS;
}
