/*
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief Compile-time configuration options for the external resource loader cache.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

#ifndef LLEXT_RES_CACHE_CONFIGURATION_H
#define LLEXT_RES_CACHE_CONFIGURATION_H

#ifdef __cplusplus
extern "C" {
#endif

// -----------------------------------------------------------------------------
// Includes
// -----------------------------------------------------------------------------

#include <stdio.h>

/* -----------------------------------------------------------------------------
 * VEE Port User Configuration
 * -----------------------------------------------------------------------------*/

/* Include VEE Port User configuration file */
#if defined __has_include
	#if __has_include("veeport_configuration.h")
		#include "veeport_configuration.h"
	#endif /* __has_include("veeport_configuration.h") */
#else
/* Ensure 'veeport_configuration.h' exists in your project for custom configurations. */
	#include "veeport_configuration.h"
#endif /* defined __has_include */

/**
 * @brief Compatibility sanity check value.
 */
#if (defined(FS_MAJOR_CFG_VERSION) && ((FS_MAJOR_CFG_VERSION != 2) || (defined(FS_MINOR_CFG_VERSION) && \
	((FS_MINOR_CFG_VERSION != 2) || (defined(FS_PATCH_CFG_VERSION) &&                                   \
	(FS_PATCH_CFG_VERSION != 0))))))
#error "This FS configuration version is different from the one declared in the veeport_configuration.h file."
#endif

/* -----------------------------------------------------------------------------
 * Filesystem Configuration
 * -----------------------------------------------------------------------------*/

/** Base path from where external resources will be retrieved */
#if !defined(LLEXT_FS_BASE_PATH)
#define LLEXT_FS_BASE_PATH "/"
#endif /* !defined(LLEXT_FS_BASE_PATH) */

/* -----------------------------------------------------------------------------
 * Resource Management
 * -----------------------------------------------------------------------------*/

/** Maximum number of concurrently opened resources */
#if !defined(LLEXT_MAX_OPEN_RESOURCES)
#define LLEXT_MAX_OPEN_RESOURCES 10
#endif /* !defined(LLEXT_MAX_OPEN_RESOURCES) */

/* -----------------------------------------------------------------------------
 * Cache Configuration
 *
 * The LRU cache is enabled by default.
 * To disable: define LLEXT_RES_CACHE_DISABLE_CACHE in veeport_configuration.h
 * or at compile time.
 * -----------------------------------------------------------------------------*/

/* Define LLEXT_RES_CACHE_DISABLE_CACHE in veeport_configuration.h to disable the LRU cache. */
/* #define LLEXT_RES_CACHE_DISABLE_CACHE */

/** The maximum amount of entries in the cache. When caching more data than the amount of possible entries, existing
 * cache entries will be removed arbitrarily. */
#if !defined(LLEXT_RES_CACHE_MAX_ENTRIES)
#define LLEXT_RES_CACHE_MAX_ENTRIES 10u
#endif /* !defined(LLEXT_RES_CACHE_MAX_ENTRIES) */
/** The maximum data size for a single cache entry. */
/** CACHE_BLOCK_SIZE must be a power of 2 */
#if !defined(LLEXT_RES_CACHE_ENTRY_DATA_SIZE)
#define LLEXT_RES_CACHE_ENTRY_DATA_SIZE 512u
#endif /* !defined(LLEXT_RES_CACHE_ENTRY_DATA_SIZE) */

/** Enable cache statistics monitoring.
 * To enable: define LLEXT_RES_CACHE_ENABLE_STATS in veeport_configuration.h or at compile time. */
/* #define LLEXT_RES_CACHE_ENABLE_STATS */

/* -----------------------------------------------------------------------------
 * Debug Configuration
 * -----------------------------------------------------------------------------*/

/* Define LLEXT_DEBUG in veeport_configuration.h to enable debug traces. */
/* #define LLEXT_DEBUG */

/** Debug logging macro - define LLEXT_DEBUG to enable */
#if defined(LLEXT_DEBUG)
#define LLEXT_DEBUG_TRACE(msg, func, line, ...) \
		(void)printf("[LLEXT_RES_CACHE_LLFS] %s +%d: " msg "\n", func, line, ## __VA_ARGS__)
#else
#define LLEXT_DEBUG_TRACE(msg, func, line, ...) ((void)(0))
#endif

#ifdef __cplusplus
}
#endif

#endif /* LLEXT_RES_CACHE_CONFIGURATION_H */
