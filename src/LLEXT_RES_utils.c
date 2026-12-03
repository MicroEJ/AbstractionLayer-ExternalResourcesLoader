/*
 * C
 *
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

/* -----------------------------------------------------------------------------
 * Includes
 * -----------------------------------------------------------------------------*/

#include <string.h>

#include <sni.h>

#include "LLEXT_RES_utils.h"
#include "LLEXT_RES_errors.h"
#include "fs_helper.h"
#include "fs_configuration.h"
#include "LLFS_File_impl.h"
#include "veeport_errors.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Compile-time check: stack buffer size for build_full_path.
 * FS_PATH_LENGTH is used as a stack-allocated buffer; warn if it exceeds a reasonable limit. */
#if (FS_PATH_LENGTH > 1024)
#warning "FS_PATH_LENGTH exceeds 1024 bytes: build_full_path stack usage may be high on constrained targets"
#endif

/* -----------------------------------------------------------------------------
 * Global State
 * -----------------------------------------------------------------------------*/

/** Array of opened resources */
resource_entry llext_res_g_resources[LLEXT_MAX_OPEN_RESOURCES];

/** Initialization flag */
bool llext_res_g_initialized = false;

/* -----------------------------------------------------------------------------
 * Functions
 * -----------------------------------------------------------------------------*/

void LLEXT_RES_utils_initialize_resources(void) {
	for (int32_t i = 0; i < LLEXT_MAX_OPEN_RESOURCES; i++) {
		llext_res_g_resources[i].in_use = LLEXT_RES_SLOT_FREE;
		llext_res_g_resources[i].file_size = 0;
		llext_res_g_resources[i].virtual_pos = 0;
		llext_res_g_resources[i].last_entry = NULL;
		llext_res_g_resources[i].last_key = 0U;
	}
	llext_res_g_initialized = true;
}

int32_t LLEXT_RES_utils_find_free_slot(void) {
	int32_t ret = -1;
	for (int32_t i = 0; i < LLEXT_MAX_OPEN_RESOURCES; i++) {
		if (LLEXT_RES_SLOT_FREE == llext_res_g_resources[i].in_use) {
			ret = i;
			break;
		}
	}
	if (0 > ret) {
		LLEXT_DEBUG_TRACE("ERROR: No free slot available", __func__, __LINE__);
		VEEPORT_ERRORS_throw_runtime_exception(RUNTIME_EXCEPTION_OUT_OF_MEMORY);
	}
	return ret;
}

int32_t LLEXT_RES_utils_validate_resource(RES_ID resourceId, int32_t *out_slot) {
	int32_t slot = (int32_t)resourceId - 1;
	int32_t ret = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;

	if ((0 > slot) || (LLEXT_MAX_OPEN_RESOURCES <= slot)) {
		LLEXT_DEBUG_TRACE("ERROR: Invalid resource ID", __func__, __LINE__);
		VEEPORT_ERRORS_throw_runtime_exception(RUNTIME_EXCEPTION_INVALID_STATE);
	} else if (LLEXT_RES_SLOT_FREE == llext_res_g_resources[slot].in_use) {
		LLEXT_DEBUG_TRACE("ERROR: Resource not open", __func__, __LINE__);
		VEEPORT_ERRORS_throw_runtime_exception(RUNTIME_EXCEPTION_INVALID_STATE);
	} else {
		*out_slot = slot;
		ret = LLEXT_RES_OK;
	}

	return ret;
}

int32_t LLEXT_RES_utils_build_full_path(const char *path, uint8_t *path_param) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	size_t base_len = strlen(LLEXT_FS_BASE_PATH);
	/* cppcheck-suppress knownConditionTrueFalse ; base_len depends on user-defined LLEXT_FS_BASE_PATH, not always
	 * default */
	bool base_ends_with_sep = ((0U < base_len) && ('/' == LLEXT_FS_BASE_PATH[base_len - 1U]));

	/* Normalize the junction between base and path so there is exactly one separator.
	 * Case: base ends with '/' AND path starts with '/' -> advance past path's leading '/' to avoid double separator.
	 * Case: base does NOT end with '/' AND path does NOT start with '/' -> need_sep inserts one.
	 * All other combinations already have exactly one separator and need no adjustment. */
	const char *effective_path = ((true == base_ends_with_sep) && ('/' == path[0])) ? &path[1] : path;
	bool need_sep = (false == base_ends_with_sep) && ('/' != effective_path[0]);

	/* sep_len is 1 when a '/' must be inserted between base and path, 0 otherwise.
	 * Kept as size_t for use in offset arithmetic below. */
	size_t path_len = strlen(effective_path);
	size_t sep_len = (true == need_sep) ? (size_t)1U : (size_t)0U;
	size_t total_len = base_len + sep_len + path_len;

	LLEXT_DEBUG_TRACE(">> path=%s", __func__, __LINE__, path);

	if (total_len >= (size_t)FS_PATH_LENGTH) {
		LLEXT_DEBUG_TRACE("ERROR: Path too long. Total: %zu, Available: %zu",
		                  __func__, __LINE__, total_len, (size_t)FS_PATH_LENGTH);
	} else {
		char path_relative[FS_PATH_LENGTH];
		/* cppcheck-suppress misra-c2012-21.15 ; both pointers point to char type, compatible for memcpy */
		(void)memcpy(path_relative, LLEXT_FS_BASE_PATH, base_len);
		if (true == need_sep) {
			path_relative[base_len] = '/';
		}
		(void)memcpy(&path_relative[base_len + sep_len], effective_path, path_len);
		path_relative[total_len] = '\0';

		if (LLFS_OK == LLFS_set_path_param((uint8_t *)path_relative, path_param)) {
			LLEXT_DEBUG_TRACE("Built full path: %s", __func__, __LINE__, (char *)path_param);
			ret_code = LLEXT_RES_OK;
		} else {
			LLEXT_DEBUG_TRACE("ERROR: LLFS_set_path_param failed", __func__, __LINE__);
		}
	}

	LLEXT_DEBUG_TRACE("<< ret_code=%d", __func__, __LINE__, ret_code);
	return ret_code;
}

#ifdef __cplusplus
}
#endif
