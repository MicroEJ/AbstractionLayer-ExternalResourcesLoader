/*
 * C
 *
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief LLEXT_RES API implementation using LLFS filesystem APIs with LRU cache.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

/*
 * External resource loader - LLFS implementation with cache
 *
 * This implementation combines LLFS APIs (MicroEJ generic FS APIs) with a cache mechanism
 * to improve read performance for frequently accessed data (e.g., font characters).
 *
 * Note: this job runs in the VEE task, contrary to the fs_worker jobs that run in the
 * async worker task. We can't use the fs_worker jobs because the
 * MICROEJ_ASYNC_WORKER_allocate_job() function considers the caller as a native, which
 * is not the case in LLEXT. So this implementation uses its own job.
 */

/* -----------------------------------------------------------------------------
 * Includes
 * -----------------------------------------------------------------------------*/

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#include "fs_helper.h"
#include "fs_configuration.h"
#include "LLFS_File_impl.h"
#include "LLEXT_RES_impl.h"
#include "LLEXT_RES_cache.h"
#include "LLEXT_RES_utils.h"
#include "LLEXT_RES_errors.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -----------------------------------------------------------------------------
 * Static variables
 * -----------------------------------------------------------------------------*/

/** Cache structure for read operations */
struct llext_res_cache g_cache = { 0 };

/** LLFS worker parameters and job for file operations */
/* cppcheck-suppress misra-c2012-19.2 ; FS_worker_param_t is a union defined in external fs_helper.h API */
static FS_worker_param_t llfs_params;

static MICROEJ_ASYNC_WORKER_job_t llfs_job = {
	.params = &llfs_params,
};

/* -----------------------------------------------------------------------------
 * Private functions
 * -----------------------------------------------------------------------------*/

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)

/**
 * @brief Reads data directly from file, bypassing the cache.
 *
 * Used when the request spans multiple cache blocks or exceeds the cacheable offset range.
 *
 * @param slot the resource slot index
 * @param buf output buffer
 * @param[in,out] size requested size on input, actual bytes read on output
 * @param current_pos the current virtual file position
 * @return LLEXT_RES_OK on success, LLEXT_RES_EOF at end of file, LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED on error
 */
static int32_t read_bypassing_cache(int32_t slot, void *buf, int32_t *size, int64_t current_pos) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;

	LLEXT_DEBUG_TRACE("Direct read (offset=%lld, size=%d)",
	                  __func__, __LINE__, (long long)current_pos, *size);

	/* Sync LLFS position with virtual position before I/O */
	{
		FS_seek_t *seek_params = (FS_seek_t *)llfs_job.params;
		seek_params->file_id = llext_res_g_resources[slot].file_id;
		seek_params->n = current_pos;
		LLFS_File_IMPL_seek_action(&llfs_job);
		if (LLFS_NOK == seek_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: seek sync failed", __func__, __LINE__);
			goto end;
		}
	}

	/* Read data */
	{
		FS_write_read_t *read_params = (FS_write_read_t *)llfs_job.params;
		read_params->file_id = llext_res_g_resources[slot].file_id;
		/* cppcheck-suppress misra-c2012-11.5 ; void* to uint8_t* cast required by LLFS read API */
		read_params->data = (uint8_t *)buf;
		read_params->length = *size;
		LLFS_File_IMPL_read_action(&llfs_job);

		if (LLFS_NOK == read_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: read failed (error_code=%d)", __func__, __LINE__, read_params->error_code);
		} else if (LLFS_EOF == read_params->result) {
			*size = 0;
			LLEXT_DEBUG_TRACE("<< EOF", __func__, __LINE__);
			ret_code = LLEXT_RES_EOF;
		} else {
			int32_t bytes_read = read_params->result;
			llext_res_g_resources[slot].virtual_pos = current_pos + (int64_t)bytes_read;
			*size = bytes_read;
			LLEXT_DEBUG_TRACE("<< OK, bytes_read=%d (direct)", __func__, __LINE__, *size);
			ret_code = LLEXT_RES_OK;
		}
	}

end:
	return ret_code;
}

/**
 * @brief Copies the requested portion of a cached block to the output buffer, and remembers the entry for the next
 * read of the resource.
 *
 * The entry may hold less than a full block when the file ends inside the block. The copy then stops at the end of
 * the file, as a read from the file would.
 *
 * @param slot the resource slot index
 * @param buf output buffer
 * @param[in,out] size requested size on input, actual bytes read on output
 * @param current_pos the current virtual file position
 * @param block_offset the offset within the cache block. It must be lower than the size of the entry.
 * @param entry the cache entry that holds the block
 */
static void copy_from_entry(int32_t slot, void *buf, int32_t *size, int64_t current_pos, size_t block_offset,
                            struct llext_res_cache_entry *entry) {
	/* Bytes available from the requested offset to the end of the data held */
	size_t available = entry->size - block_offset;
	/* Return the lesser of what was requested and what is available */
	size_t copy_size = ((size_t)*size < available) ? (size_t)*size : available;

	(void)memcpy(buf, &entry->data[block_offset], copy_size);
	*size = (int32_t)copy_size;

	/* Update virtual position - no need to sync LLFS position,
	 * it will be synced lazily on the next I/O operation */
	llext_res_g_resources[slot].virtual_pos = current_pos + (int64_t)copy_size;
	llext_res_g_resources[slot].last_entry = entry;
	llext_res_g_resources[slot].last_key = entry->key;
}

/**
 * @brief Serves a read from the cache entry of the last cached read of the resource, with no key generation and no
 * cache lookup.
 *
 * Sequential reads mostly stay in the block of the previous read. The entry is used only while it still holds the key
 * recorded at the last read: an entry evicted or invalidated since then holds another key, and the read then takes
 * the normal cache path.
 *
 * @param slot the resource slot index
 * @param buf output buffer
 * @param[in,out] size requested size on input, actual bytes read on output
 * @param current_pos the current virtual file position (lower than CACHE_MAX_OFFSET)
 * @return true if the read was served, false if the caller must use the normal cache path
 */
static bool read_last_entry(int32_t slot, void *buf, int32_t *size, int64_t current_pos) {
	bool served = false;
	struct llext_res_cache_entry *entry = llext_res_g_resources[slot].last_entry;
	llext_res_cache_entry_key last_key = llext_res_g_resources[slot].last_key;

	if ((NULL != entry) && (last_key == entry->key)) {
		/* The lower bits of the key hold the block-aligned offset of the block. */
		uintptr_t block_offset = last_key & CACHE_KEY_OFFSET_MASK;
		int64_t block_start = (int64_t)block_offset;
		if (current_pos >= block_start) {
			int64_t pos_delta = current_pos - block_start;
			uint64_t pos_in_block = (uint64_t)pos_delta;
			/* At least one byte past the position is held. A position at the end of the data of a full block
			 * belongs to the next block. */
			if (pos_in_block < (uint64_t)entry->size) {
				LLEXT_RES_CACHE_touch(&g_cache, entry);
				copy_from_entry(slot, buf, size, current_pos, (size_t)pos_in_block, entry);
				LLEXT_DEBUG_TRACE("<< OK, bytes_read=%d (last entry)", __func__, __LINE__, *size);
				served = true;
			}
		}
	}

	return served;
}

/**
 * @brief Reads an entire cache block from file straight into a cache entry,
 *        then copies the requested portion to the output buffer.
 *
 * The block is read into the data of the entry that stores it, so a miss copies the data once only, from the entry
 * to the output buffer. When the read fails, the entry stays empty: no entry holds the key of the failed block.
 *
 * @param slot the resource slot index
 * @param buf output buffer
 * @param[in,out] size requested size on input, actual bytes read on output
 * @param current_pos the current virtual file position
 * @param block_start the block-aligned start offset
 * @param block_offset the offset within the cache block
 * @param cache_key the cache key for the block
 * @return LLEXT_RES_OK on success, LLEXT_RES_EOF at end of file, LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED on error
 */
static int32_t read_and_cache_block(int32_t slot, void *buf, int32_t *size,
                                    int64_t current_pos, int64_t block_start,
                                    size_t block_offset, llext_res_cache_entry_key cache_key) {
	struct llext_res_cache_entry *entry = NULL;
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int64_t remaining_in_file = 0;
	int32_t read_size = 0;
	int32_t bytes_read = 0;

	LLEXT_DEBUG_TRACE("Cache MISS for key=0x%lx, block_start=%lld, block_offset=%zu, size=%d",
	                  __func__, __LINE__, (unsigned long)cache_key, (long long)block_start,
	                  block_offset, *size);

	/* Seek to block-aligned position */
	{
		FS_seek_t *seek_params = (FS_seek_t *)llfs_job.params;
		seek_params->file_id = llext_res_g_resources[slot].file_id;
		seek_params->n = block_start;
		LLFS_File_IMPL_seek_action(&llfs_job);
		if (LLFS_NOK == seek_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: seek to block start failed",
			                  __func__, __LINE__);
			goto end;
		}
	}

	/* Calculate how much to read (limited by remaining file size) */
	remaining_in_file = llext_res_g_resources[slot].file_size - block_start;
	read_size = CACHE_BLOCK_SIZE;
	if ((int64_t)read_size > remaining_in_file) {
		read_size = (int32_t)remaining_in_file;
	}

	/* Get the entry that will store the block. It stays empty until the block is committed. */
	entry = LLEXT_RES_CACHE_reserve(&g_cache, cache_key);

	/* Read the entire block into the entry */
	{
		FS_write_read_t *read_params = (FS_write_read_t *)llfs_job.params;
		read_params->file_id = llext_res_g_resources[slot].file_id;
		read_params->data = entry->data;
		read_params->length = read_size;
		LLFS_File_IMPL_read_action(&llfs_job);

		if (LLFS_NOK == read_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: read failed (error_code=%d)", __func__, __LINE__, read_params->error_code);
			goto end;
		}

		if (LLFS_EOF == read_params->result) {
			*size = 0;
			LLEXT_DEBUG_TRACE("<< EOF", __func__, __LINE__);
			ret_code = LLEXT_RES_EOF;
			goto end;
		}

		bytes_read = read_params->result;
	}

	/* Make the block available to the next reads. Only the bytes read are stored. */
	if (NULL == LLEXT_RES_CACHE_commit(&g_cache, entry, cache_key, (size_t)bytes_read)) {
		LLEXT_DEBUG_TRACE("ERROR: Failed to cache block at key=0x%lx",
		                  __func__, __LINE__, (unsigned long)cache_key);
		goto end;
	}
	LLEXT_DEBUG_TRACE("Cached %d bytes at key=0x%lx (block_start=%lld)",
	                  __func__, __LINE__, bytes_read, (unsigned long)cache_key,
	                  (long long)block_start);

	/* Extract the caller's requested portion from the cache entry.
	 *
	 * The block was read starting at the block-aligned offset (block_start),
	 * but the caller's actual position (current_pos) may be partway into the
	 * block, at byte offset block_offset.
	 *
	 * Example with CACHE_BLOCK_SIZE=512, current_pos=700, requested_size=100:
	 *   block_start  = 512  (aligned down from 700)
	 *   block_offset = 188  (700 - 512)
	 *   bytes_read   = 512  (full block read from file)
	 *   available    = 512 - 188 = 324 bytes usable from offset
	 *   copy_size    = min(100, 324) = 100 (full request satisfied)
	 *
	 * Near end-of-file, bytes_read may be smaller than the full block, so
	 * available may be less than requested_size (partial read), or bytes_read
	 * may not even reach block_offset (EOF). */
	if ((size_t)bytes_read > block_offset) {
		copy_from_entry(slot, buf, size, current_pos, block_offset, entry);
		LLEXT_DEBUG_TRACE("<< OK, bytes_read=%d (cached block of %d)",
		                  __func__, __LINE__, *size, bytes_read);
		ret_code = LLEXT_RES_OK;
	} else {
		/* The block read returned fewer bytes than block_offset, meaning the
		 * file ended before reaching the caller's position within the block. */
		*size = 0;
		LLEXT_DEBUG_TRACE("<< EOF (block_offset beyond bytes_read)", __func__, __LINE__);
		ret_code = LLEXT_RES_EOF;
	}

end:
	return ret_code;
}

/**
 * @brief Reads data using the block cache for single-block requests.
 *
 * First checks the cache for a hit. On cache miss, reads the entire block from
 * file, stores it in cache, and copies the requested portion.
 *
 * @param slot the resource slot index
 * @param buf output buffer
 * @param[in,out] size requested size on input, actual bytes read on output
 * @param current_pos the current virtual file position
 * @param block_offset the offset within the cache block
 * @param cache_key the cache key for the block
 * @return LLEXT_RES_OK on success, LLEXT_RES_EOF at end of file, LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED on error
 */
static int32_t read_cached_block(int32_t slot, void *buf, int32_t *size,
                                 int64_t current_pos, size_t block_offset,
                                 llext_res_cache_entry_key cache_key) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	/* An entry that holds at least one byte past the position serves the read. It holds a full block, or the part of
	 * the block up to the end of the file: the read then returns the bytes up to the end of the file, with no need to
	 * read the block again. */
	size_t required_cached_size = block_offset + 1U;
	struct llext_res_cache_entry *entry =
		LLEXT_RES_CACHE_get(&g_cache, cache_key, required_cached_size);

	if (NULL != entry) {
		/* Cache hit - copy data from the correct offset within the cached block.
		 * Only update virtual_pos, NO LLFS call needed. The real LLFS file
		 * position will be synced lazily on the next cache miss or direct read. */
		LLEXT_DEBUG_TRACE("Cache HIT for key=0x%lx, block_offset=%zu, size=%d",
		                  __func__, __LINE__, (unsigned long)cache_key, block_offset, *size);
		copy_from_entry(slot, buf, size, current_pos, block_offset, entry);
		ret_code = LLEXT_RES_OK;
	} else {
		/* Cache miss - read entire block from block-aligned offset */
		uint64_t pos_u = (uint64_t)current_pos;
		uint64_t blk_size = (uint64_t)CACHE_BLOCK_SIZE;
		uint64_t blk_mask = ~(blk_size - 1U);
		uint64_t blk_aligned = pos_u & blk_mask;
		int64_t block_start = (int64_t)blk_aligned;
		ret_code = read_and_cache_block(slot, buf, size, current_pos, block_start, block_offset, cache_key);
	}

	return ret_code;
}

#endif /* !LLEXT_RES_CACHE_DISABLE_CACHE */

/* -----------------------------------------------------------------------------
 * LLEXT_RES_impl.h functions
 * -----------------------------------------------------------------------------*/

RES_ID LLEXT_RES_open(const char *path) {
	RES_ID ret = (RES_ID)LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = -1;
	int32_t build_result = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t file_id = -1;
	int64_t fsize = 0;

	LLEXT_DEBUG_TRACE(">> path=%s", __func__, __LINE__, (NULL != path) ? path : "NULL");

	/* Initialize on first call */
	if (false == llext_res_g_initialized) {
		LLFS_IMPL_initialize();
		LLEXT_RES_utils_initialize_resources();
	}

	if (NULL == path) {
		LLEXT_DEBUG_TRACE("ERROR: NULL path provided", __func__, __LINE__);
		goto end;
	}

	/* Find a free slot */
	slot = LLEXT_RES_utils_find_free_slot();
	if (0 > slot) {
		goto end;
	}

	/* Build the full path and check file existence */
	{
		FS_path_operation_t *path_params = (FS_path_operation_t *)llfs_job.params;
		build_result = LLEXT_RES_utils_build_full_path(path, path_params->path);
		if (LLEXT_RES_OK != build_result) {
			LLEXT_DEBUG_TRACE("ERROR: Failed to build full path", __func__, __LINE__);
			ret = (RES_ID)build_result;
			goto end;
		}

		/* Check whether the file exists before calling open to avoid runtime logs */
		LLFS_IMPL_exist_action(&llfs_job);
		if (LLFS_OK != path_params->result) {
			goto end;
		}
	}

	/* Open the file in read-only mode */
	{
		FS_open_t *open_params = (FS_open_t *)llfs_job.params;
		open_params->mode = LLFS_FILE_MODE_READ;
		LLFS_File_IMPL_open_action(&llfs_job);
		if (LLFS_NOK == open_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: open failed for %s (error_code=%d)",
			                  __func__, __LINE__, (char *)open_params->path, open_params->error_code);
			goto end;
		}
		file_id = open_params->result;
	}

	/* Get file size */
	{
		FS_get_length_with_fd_t *len_params = (FS_get_length_with_fd_t *)llfs_job.params;
		len_params->file_id = file_id;
		LLFS_File_IMPL_get_length_with_fd_action(&llfs_job);
		if (0 > len_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: get_length_with_fd failed (error_code=%d)",
			                  __func__, __LINE__, len_params->error_code);
			/* Close the file since we failed to get its size */
			{
				FS_close_t *close_params = (FS_close_t *)llfs_job.params;
				close_params->file_id = file_id;
				LLFS_File_IMPL_close_action(&llfs_job);
			}
			goto end;
		}
		fsize = len_params->result;
	}

	/* Mark slot as used */
	llext_res_g_resources[slot].file_id = file_id;
	llext_res_g_resources[slot].file_size = fsize;
	llext_res_g_resources[slot].virtual_pos = 0;
	llext_res_g_resources[slot].last_entry = NULL;
	llext_res_g_resources[slot].last_key = 0U;
	llext_res_g_resources[slot].in_use = LLEXT_RES_SLOT_USED;

	LLEXT_DEBUG_TRACE("File opened. Size: %lld bytes", __func__, __LINE__, (long long)fsize);
	LLEXT_DEBUG_TRACE("<< returning resourceId=%d (slot=%d)", __func__, __LINE__, slot + 1, slot);
	ret = (RES_ID)(slot + 1);

end:
	return ret;
}

int32_t LLEXT_RES_close(RES_ID resourceId) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = 0;

	LLEXT_DEBUG_TRACE(">> resourceId=%d", __func__, __LINE__, resourceId);

	if (LLEXT_RES_OK != LLEXT_RES_utils_validate_resource(resourceId, &slot)) {
		goto end;
	}

	{
		FS_close_t *close_params = (FS_close_t *)llfs_job.params;
		close_params->file_id = llext_res_g_resources[slot].file_id;
		LLFS_File_IMPL_close_action(&llfs_job);
		if (LLFS_NOK == close_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: close failed (error_code=%d)", __func__, __LINE__, close_params->error_code);
			goto end;
		}
	}

	/* Mark slot as free */
	llext_res_g_resources[slot].in_use = LLEXT_RES_SLOT_FREE;
	llext_res_g_resources[slot].file_size = 0;
	llext_res_g_resources[slot].virtual_pos = 0;
	llext_res_g_resources[slot].last_entry = NULL;
	llext_res_g_resources[slot].last_key = 0U;

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)
	{
		/* Invalidate all cache entries for this resource to prevent stale data
		 * if the slot is reused for a different file */
		llext_res_cache_entry_key key_prefix = LLEXT_RES_CACHE_generate_key_prefix(resourceId);
		LLEXT_RES_CACHE_invalidate(&g_cache, key_prefix, CACHE_KEY_RESOURCE_MASK);
		LLEXT_DEBUG_TRACE("Invalidated cache entries for resourceId=%d", __func__, __LINE__, resourceId);
	}
#endif

	LLEXT_DEBUG_TRACE("<< OK", __func__, __LINE__);
	ret_code = LLEXT_RES_OK;

end:
	return ret_code;
}

int32_t LLEXT_RES_getBaseAddress(RES_ID resourceId) {
	(void)resourceId; /* Unused - file system resources are outside of CPU address space range */
	LLEXT_DEBUG_TRACE(">> resourceId=%d (always returns -1 for FS)", __func__, __LINE__, resourceId);
	return -1; /* Return -1 when address is outside CPU address space range. */
}

int32_t LLEXT_RES_read(RES_ID resourceId, void *buf, int32_t *size) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = 0;

	LLEXT_DEBUG_TRACE(">> resourceId=%d, requested size=%d",
	                  __func__, __LINE__, resourceId, (NULL != size) ? *size : -1);

	if ((NULL == buf) || (NULL == size) || (0 >= *size)) {
		LLEXT_DEBUG_TRACE("ERROR: Invalid parameters", __func__, __LINE__);
		goto end;
	}

	if (LLEXT_RES_OK != LLEXT_RES_utils_validate_resource(resourceId, &slot)) {
		goto end;
	}

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)
	{
		/* Use virtual position for cache key generation (avoids LLFS call) */
		int64_t current_pos = llext_res_g_resources[slot].virtual_pos;
		size_t block_offset = LLEXT_RES_CACHE_get_block_offset(current_pos);

		/* Check if request fits within a single cacheable block */
		size_t available_in_block = (size_t)CACHE_BLOCK_SIZE - block_offset;
		bool spans_blocks = ((size_t)*size > available_in_block);
		bool beyond_cache_range = (current_pos >= CACHE_MAX_OFFSET);

		if (current_pos >= llext_res_g_resources[slot].file_size) {
			/* Nothing to read: the file ends at or before the position. No LLFS call needed. */
			*size = 0;
			LLEXT_DEBUG_TRACE("<< EOF (position at end of file)", __func__, __LINE__);
			ret_code = LLEXT_RES_EOF;
		} else if (spans_blocks || beyond_cache_range) {
			/* Request spans multiple blocks or exceeds cacheable offset range - read directly */
			ret_code = read_bypassing_cache(slot, buf, size, current_pos);
		} else if (true == read_last_entry(slot, buf, size, current_pos)) {
			/* Served from the block of the previous read */
			ret_code = LLEXT_RES_OK;
		} else {
			/* Request fits within a single block - use cache */
			llext_res_cache_entry_key cache_key = LLEXT_RES_CACHE_generate_key(resourceId, current_pos);
			ret_code = read_cached_block(slot, buf, size, current_pos, block_offset, cache_key);
		}
	}
#else /* LLEXT_RES_CACHE_DISABLE_CACHE */
	{
		/* Direct read without cache - LLFS position is always in sync */
		FS_write_read_t *read_params = (FS_write_read_t *)llfs_job.params;
		read_params->file_id = llext_res_g_resources[slot].file_id;
		/* cppcheck-suppress misra-c2012-11.5 ; void* to uint8_t* cast required by LLFS read API */
		read_params->data = (uint8_t *)buf;
		read_params->length = *size;
		LLFS_File_IMPL_read_action(&llfs_job);

		LLEXT_DEBUG_TRACE("read: requested=%d, result=%d", __func__, __LINE__, *size, read_params->result);

		if (LLFS_NOK == read_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: read failed (error_code=%d)", __func__, __LINE__, read_params->error_code);
		} else if (LLFS_EOF == read_params->result) {
			*size = 0;
			LLEXT_DEBUG_TRACE("<< EOF", __func__, __LINE__);
			ret_code = LLEXT_RES_EOF;
		} else {
			*size = read_params->result;
			LLEXT_DEBUG_TRACE("<< OK, bytes_read=%d", __func__, __LINE__, *size);
			ret_code = LLEXT_RES_OK;
		}
	}
#endif /* !LLEXT_RES_CACHE_DISABLE_CACHE */

end:
	return ret_code;
}

int32_t LLEXT_RES_available(RES_ID resourceId) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = 0;
	int64_t current_pos = 0;

	LLEXT_DEBUG_TRACE(">> resourceId=%d", __func__, __LINE__, resourceId);

	if (LLEXT_RES_OK != LLEXT_RES_utils_validate_resource(resourceId, &slot)) {
		goto end;
	}

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)
	/* Use virtual position (no LLFS call needed) */
	current_pos = llext_res_g_resources[slot].virtual_pos;
#else
	{
		FS_getfp_t *fp_params = (FS_getfp_t *)llfs_job.params;
		fp_params->file_id = llext_res_g_resources[slot].file_id;
		LLFS_File_IMPL_get_file_pointer_action(&llfs_job);
		if (0 > fp_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: get_file_pointer failed", __func__, __LINE__);
			goto end;
		}
		current_pos = fp_params->result;
	}
#endif

	/* Calculate available bytes. file_size is int64_t to handle files larger than 2 GB.
	 * The result is clamped to INT32_MAX because the API returns int32_t; the caller
	 * can read the remainder by calling available() again after consuming a chunk. */
	{
		int64_t available_64 = llext_res_g_resources[slot].file_size - current_pos;
		if (0 >= available_64) {
			ret_code = 0;
		} else if (available_64 > (int64_t)INT32_MAX) {
			ret_code = INT32_MAX;
		} else {
			ret_code = (int32_t)available_64;
		}
	}
	LLEXT_DEBUG_TRACE("<< %d bytes available", __func__, __LINE__, ret_code);

end:
	return ret_code;
}

int32_t LLEXT_RES_seek(RES_ID resourceId, int64_t offset) {
	int32_t ret_code = LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = 0;

	LLEXT_DEBUG_TRACE(">> resourceId=%d, offset=%lld",
	                  __func__, __LINE__, resourceId, (long long)offset);

	if (LLEXT_RES_OK != LLEXT_RES_utils_validate_resource(resourceId, &slot)) {
		goto end;
	}

	if (0 > offset) {
		LLEXT_DEBUG_TRACE("ERROR: Negative offset: %lld", __func__, __LINE__, (long long)offset);
		goto end;
	}

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)
	/* Deferred seek: only update virtual position.
	 * The actual LLFS seek will be performed lazily
	 * when the next read operation requires real I/O. */
	llext_res_g_resources[slot].virtual_pos = offset;
	LLEXT_DEBUG_TRACE("<< OK, new virtual position=%lld", __func__, __LINE__, (long long)offset);
	ret_code = LLEXT_RES_OK;
#else
	{
		FS_seek_t *seek_params = (FS_seek_t *)llfs_job.params;
		seek_params->file_id = llext_res_g_resources[slot].file_id;
		seek_params->n = offset;
		LLFS_File_IMPL_seek_action(&llfs_job);
		if (LLFS_NOK == seek_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: seek failed (error_code=%d)", __func__, __LINE__, seek_params->error_code);
		} else {
			LLEXT_DEBUG_TRACE("<< OK, new position=%lld", __func__, __LINE__, (long long)offset);
			ret_code = LLEXT_RES_OK;
		}
	}
#endif

end:
	return ret_code;
}

int64_t LLEXT_RES_tell(RES_ID resourceId) {
	int64_t ret_code = (int64_t)LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED;
	int32_t slot = 0;
	int64_t pos = 0;

	LLEXT_DEBUG_TRACE(">> resourceId=%d", __func__, __LINE__, resourceId);

	if (LLEXT_RES_OK != LLEXT_RES_utils_validate_resource(resourceId, &slot)) {
		goto end;
	}

#if !defined(LLEXT_RES_CACHE_DISABLE_CACHE)
	/* Return virtual position (no LLFS call needed) */
	pos = llext_res_g_resources[slot].virtual_pos;
#else
	{
		FS_getfp_t *fp_params = (FS_getfp_t *)llfs_job.params;
		fp_params->file_id = llext_res_g_resources[slot].file_id;
		LLFS_File_IMPL_get_file_pointer_action(&llfs_job);
		if (0 > fp_params->result) {
			LLEXT_DEBUG_TRACE("ERROR: get_file_pointer failed", __func__, __LINE__);
			goto end;
		}
		pos = fp_params->result;
	}
#endif
	LLEXT_DEBUG_TRACE("<< position=%lld", __func__, __LINE__, (long long)pos);
	ret_code = pos;

end:
	return ret_code;
}

#ifdef __cplusplus
}
#endif
