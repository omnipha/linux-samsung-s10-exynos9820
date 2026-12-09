// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal LD_PRELOAD shim for Android vendor lhd/gpsd binaries running on
 * mainline Linux without Android init's property service / hwservicemanager.
 * Returns true immediately for android::base::WaitForProperty{,Creation}.
 */

#include <stdbool.h>

bool _ZN7android4base15WaitForPropertyERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEES9_NS1_6chrono8durationIxNS1_5ratioILl1ELl1000EEEEE(
	const void *key, const void *value, long long timeout_ms)
{
	(void)key;
	(void)value;
	(void)timeout_ms;
	return true;
}

bool _ZN7android4base23WaitForPropertyCreationERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEENS1_6chrono8durationIxNS1_5ratioILl1ELl1000EEEEE(
	const void *key, long long timeout_ms)
{
	(void)key;
	(void)timeout_ms;
	return true;
}
