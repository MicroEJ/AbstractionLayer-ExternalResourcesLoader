/*
 * C
 *
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief SNI native functions exposing cache statistics and clear operations to Managed Code.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

#include <sni.h>

#include "LLEXT_RES_cache.h"
#include "veeport_errors.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LLEXT_RES_CACHE_debug_getStats Java_com_microej_externalresources_ExternalResourcesDebugNatives_getStats
#define LLEXT_RES_CACHE_debug_clearCache Java_com_microej_externalresources_ExternalResourcesDebugNatives_clearCache

/** Forward declaration for SNI native function (MISRA 8.4) */
void LLEXT_RES_CACHE_debug_getStats(jlong *buffer, jint buffer_length);
void LLEXT_RES_CACHE_debug_clearCache(void);

void LLEXT_RES_CACHE_debug_getStats(jlong *buffer, jint buffer_length) {
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
	/* Number of uint32_t fields in the stats structure */
	const uint32_t required_length = sizeof(struct llext_res_cache_stats) / sizeof(uint32_t);

	if ((0 > buffer_length) || ((uint32_t)buffer_length < required_length)) {
		VEEPORT_ERRORS_throw_runtime_exception(RUNTIME_EXCEPTION_INVALID_ARGUMENT);
	} else {
		struct llext_res_cache_stats stats;
		LLEXT_RES_CACHE_get_stats(&g_cache, &stats);
		buffer[0] = (jlong)stats.hits;
		buffer[1] = (jlong)stats.misses;
		buffer[2] = (jlong)stats.evictions;
		buffer[3] = (jlong)stats.puts;
		buffer[4] = (jlong)stats.invalidations;
	}
#else
	(void)buffer;
	(void)buffer_length;
#endif /* LLEXT_RES_CACHE_ENABLE_STATS */
}

void LLEXT_RES_CACHE_debug_clearCache(void) {
	LLEXT_RES_CACHE_clear(&g_cache);
}

#ifdef __cplusplus
}
#endif
