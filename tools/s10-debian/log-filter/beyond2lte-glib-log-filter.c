/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Suppress specific false-positive GLib g_warning() messages from Debian
 * trixie daemons on Galaxy S10+ (beyond2lte) without modifying distribution
 * binaries (survives apt upgrades):
 *   - BEYOND2LTE_LOG_SUPPRESS=iio-not-switch:
 *     iio-sensor-proxy 3.7 calls input_device_is_switch() on IIO devices
 *     (fixed upstream by filtering subsystem == "input"). Suppresses only
 *     "Not a switch [/sys/devices/.../iio:deviceN/../capabilities/sw]".
 *   - BEYOND2LTE_LOG_SUPPRESS=upower-wireless:
 *     upower 1.90.9 up_device_supply_guess_type() does not recognize kernel
 *     POWER_SUPPLY_TYPE_WIRELESS ("Wireless") before falling back to
 *     UP_DEVICE_KIND_LINE_POWER. Suppresses only
 *     "did not recognize type Wireless, please report".
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <glib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*g_logv_fn)(const gchar *log_domain, GLogLevelFlags log_level,
			  const gchar *format, va_list args);

static g_logv_fn real_g_logv_sym(void)
{
	static g_logv_fn cached;
	g_logv_fn fn = __atomic_load_n(&cached, __ATOMIC_ACQUIRE);

	if (fn)
		return fn;

	fn = (g_logv_fn)dlsym(RTLD_NEXT, "g_logv");
	if (!fn) {
		fprintf(stderr, "libbeyond2lte-glib-log-filter: dlsym(g_logv) failed: %s\n",
			dlerror());
		abort();
	}

	__atomic_store_n(&cached, fn, __ATOMIC_RELEASE);
	return fn;
}

static bool str_ends_with(const char *s, const char *suffix)
{
	size_t slen = strlen(s);
	size_t suflen = strlen(suffix);

	return slen >= suflen && strcmp(s + slen - suflen, suffix) == 0;
}

static bool should_suppress_warning(const gchar *format, va_list args)
{
	const char *mode = getenv("BEYOND2LTE_LOG_SUPPRESS");
	char msg[512];
	int n;

	if (!mode || !format)
		return false;

	if (strcmp(mode, "iio-not-switch") == 0) {
		if (strcmp(format, "Not a switch [%s]") != 0)
			return false;
		n = vsnprintf(msg, sizeof(msg), format, args);
		if (n <= 0 || (size_t)n >= sizeof(msg))
			return false;
		return strncmp(msg, "Not a switch [/sys/devices/", 27) == 0 &&
		       strstr(msg, "/iio:device") != NULL &&
		       str_ends_with(msg, "/../capabilities/sw]");
	}

	if (strcmp(mode, "upower-wireless") == 0) {
		if (strcmp(format, "did not recognize type %s, please report") != 0)
			return false;
		n = vsnprintf(msg, sizeof(msg), format, args);
		if (n <= 0 || (size_t)n >= sizeof(msg))
			return false;
		return strcmp(msg, "did not recognize type Wireless, please report") == 0;
	}

	return false;
}

void g_log(const gchar *log_domain, GLogLevelFlags log_level,
	   const gchar *format, ...)
{
	g_logv_fn real_fn = real_g_logv_sym();
	va_list args;

	if ((log_level & G_LOG_LEVEL_WARNING) != 0) {
		va_list check_args;
		bool suppress;

		va_start(check_args, format);
		suppress = should_suppress_warning(format, check_args);
		va_end(check_args);
		if (suppress)
			return;
	}

	va_start(args, format);
	real_fn(log_domain, log_level, format, args);
	va_end(args);
}
