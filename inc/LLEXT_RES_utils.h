/*
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief Utility functions for the LLEXT_RES external resource loader.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

#ifndef LLEXT_RES_UTILS_H
#define LLEXT_RES_UTILS_H

#ifdef __cplusplus
extern "C" {
#endif

/* -----------------------------------------------------------------------------
 * Includes
 * -----------------------------------------------------------------------------*/

#include <stdint.h>
#include <stdbool.h>

#include "LLEXT_RES_cache_configuration.h"
#include "LLEXT_RES_cache.h"
#include "LLEXT_RES_impl.h"

/* -----------------------------------------------------------------------------
 * Macros and Constants
 * -----------------------------------------------------------------------------*/

/** Marker for free resource slot */
#define LLEXT_RES_SLOT_FREE 0U
#define LLEXT_RES_SLOT_USED 1U

/* Compile-time check: LLEXT_MAX_OPEN_RESOURCES must fit in the 8-bit resource ID field of the cache key.
 * resource_id + 1 is stored in the upper 8 bits, so the maximum allowed value is 254. */
/* cppcheck-suppress misra-c2012-17.3 ; _Static_assert is a C11 keyword, and the build compiles with -std=c99 where
 * GCC accepts it as an extension; cppcheck parses it as a call to an undeclared function */
_Static_assert(LLEXT_MAX_OPEN_RESOURCES <= 254,
               "LLEXT_MAX_OPEN_RESOURCES must be <= 254 to fit in the 8-bit cache key resource field");

/* -----------------------------------------------------------------------------
 * Types
 * -----------------------------------------------------------------------------*/

/**
 * @brief Structure to track an opened resource
 *
 * last_entry and last_key sit next to the 32-bit members, in the space that the alignment of the 64-bit members
 * leaves free, so that they add no RAM on a 32-bit target.
 */
typedef struct {
	int32_t file_id;                          /**< LLFS file descriptor */
	struct llext_res_cache_entry *last_entry; /**< Cache entry of the last cached read, or NULL */
	int64_t file_size;                        /**< Total file size in bytes */
	int64_t virtual_pos;                      /**< Virtual file position (deferred from LLFS to avoid seeks on cache
	                                           * hits) */
	llext_res_cache_entry_key last_key;       /**< Key of last_entry at the last cached read. The entry is valid for
	                                           * this resource only while it still holds this key. */
	uint8_t in_use;                           /**< Flag: LLEXT_RES_SLOT_FREE or LLEXT_RES_SLOT_USED */
} resource_entry;

/* -----------------------------------------------------------------------------
 * Global State
 * -----------------------------------------------------------------------------*/

/** Array of opened resources */
extern resource_entry llext_res_g_resources[LLEXT_MAX_OPEN_RESOURCES];

/** Initialization flag */
extern bool llext_res_g_initialized;

/* -----------------------------------------------------------------------------
 * Functions
 * -----------------------------------------------------------------------------*/

/**
 * @brief Initializes the resource table
 */
void LLEXT_RES_utils_initialize_resources(void);

/**
 * @brief Finds a free slot in the resource table
 * @return Index of free slot, or -1 if none available
 */
int32_t LLEXT_RES_utils_find_free_slot(void);

/**
 * @brief Validates a resource ID and returns the corresponding slot index.
 * @param resourceId the resource identifier
 * @param[out] out_slot pointer to store the validated slot index
 * @return LLEXT_RES_OK if valid, LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED if invalid
 */
int32_t LLEXT_RES_utils_validate_resource(RES_ID resourceId, int32_t *out_slot);

/**
 * @brief Builds the full path by prepending the base path to the relative path,
 *        then copies it into the LLFS path parameter buffer using LLFS_set_path_param.
 * @param path relative path (assumed not NULL)
 * @param path_param output buffer (typically open_params->path) where the full path will be stored
 * @return LLEXT_RES_OK on success, LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED on failure
 */
int32_t LLEXT_RES_utils_build_full_path(const char *path, uint8_t *path_param);

#ifdef __cplusplus
}
#endif

#endif /* LLEXT_RES_UTILS_H */
