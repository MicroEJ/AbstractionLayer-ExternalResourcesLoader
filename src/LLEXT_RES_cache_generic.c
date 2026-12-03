/*
 * Copyright 2024-2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief Reusable LRU cache engine with key/value store and eviction.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

/*
 * LRU (Least Recently Used) cache implementation.
 *
 * Uses a logical clock (access_counter) to track recency of access.
 * On eviction, the entry with the oldest (lowest) last_access is replaced.
 *
 * Wrap-around handling: When access_counter approaches UINT32_MAX, all
 * last_access values are renormalized to prevent overflow issues.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "LLEXT_RES_cache.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EMPTY_CACHE_KEY ((uintptr_t)0U)

/** Threshold for triggering counter renormalization to prevent wrap-around */
#define ACCESS_COUNTER_RENORM_THRESHOLD (UINT32_MAX - 1000u)

/**
 * @brief Renormalizes all last_access values to prevent counter wrap-around.
 *
 * Finds the minimum last_access among valid entries and subtracts it from all
 * entries, then adjusts the access_counter accordingly.
 *
 * @param[in,out] cache the cache structure to renormalize
 */
static void renormalize_access_counter(struct llext_res_cache *cache) {
	uint32_t min_access = UINT32_MAX;

	/* Find the minimum last_access value among valid entries */
	for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
		if (EMPTY_CACHE_KEY != cache->entries[i].key) {
			if (cache->entries[i].last_access < min_access) {
				min_access = cache->entries[i].last_access;
			}
		}
	}

	if ((0u < min_access) && (UINT32_MAX != min_access)) {
		/* Subtract minimum from all valid entries */
		for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
			if (EMPTY_CACHE_KEY != cache->entries[i].key) {
				cache->entries[i].last_access -= min_access;
			}
		}
		/* Adjust the global counter */
		cache->access_counter -= min_access;
	}
}

/**
 * @brief Gets the next access timestamp, handling wrap-around.
 *
 * @param[in,out] cache the cache structure
 * @return the next access timestamp to use
 */
static uint32_t get_next_access_timestamp(struct llext_res_cache *cache) {
	/* Check if we need to renormalize before incrementing */
	if (cache->access_counter >= ACCESS_COUNTER_RENORM_THRESHOLD) {
		renormalize_access_counter(cache);
	}

	uint32_t timestamp = cache->access_counter;
	cache->access_counter++;
	return timestamp;
}

struct llext_res_cache_entry *LLEXT_RES_CACHE_get(struct llext_res_cache *cache, llext_res_cache_entry_key key,
                                                  size_t size) {
	struct llext_res_cache_entry *ret = NULL;

	/* Find the first entry matching the requested key and holding at least the requested data size. */
	for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
		if ((cache->entries[i].key == key) && (size <= cache->entries[i].size)) {
			ret = &cache->entries[i];
			break;
		}
	}

	/* Update the last access timestamp (LRU) and statistics. */
	if (NULL != ret) {
		LLEXT_RES_CACHE_touch(cache, ret);
	} else {
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
		cache->stats.misses++;
#endif
	}

	return ret;
}

void LLEXT_RES_CACHE_touch(struct llext_res_cache *cache, struct llext_res_cache_entry *entry) {
	entry->last_access = get_next_access_timestamp(cache);
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
	cache->stats.hits++;
#endif
}

struct llext_res_cache_entry *LLEXT_RES_CACHE_reserve(struct llext_res_cache *cache, llext_res_cache_entry_key key) {
	struct llext_res_cache_entry *ret = NULL;

	/* First, search for an existing entry with the same key (to update in place).
	 * This must be done before looking for empty slots to avoid duplicating
	 * data when an empty slot appears before the matching entry. */
	for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
		if (cache->entries[i].key == key) {
			ret = &cache->entries[i];
			break;
		}
	}

	/* If no existing entry was found, use the first empty slot. */
	if (NULL == ret) {
		for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
			if (EMPTY_CACHE_KEY == cache->entries[i].key) {
				ret = &cache->entries[i];
				break;
			}
		}
	}

	if (NULL == ret) {
		/* No existing entry and no empty slot.
		 * LRU eviction: Find the entry with the lowest (oldest) last_access timestamp. */
		ret = &cache->entries[0];
		for (uint32_t i = 1u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
			if (cache->entries[i].last_access < ret->last_access) {
				ret = &cache->entries[i];
			}
		}
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
		cache->stats.evictions++;
#endif
	}

	/* Empty the entry: the caller overwrites its data, so the data no longer matches any key. */
	ret->key = EMPTY_CACHE_KEY;
	ret->size = 0;
	ret->last_access = 0;

	return ret;
}

struct llext_res_cache_entry *LLEXT_RES_CACHE_commit(struct llext_res_cache *cache,
                                                     struct llext_res_cache_entry *entry,
                                                     llext_res_cache_entry_key key, size_t size) {
	struct llext_res_cache_entry *ret = NULL;

	if (size <= (size_t)LLEXT_RES_CACHE_ENTRY_DATA_SIZE) {
		entry->key = key;
		entry->size = size;
		entry->last_access = get_next_access_timestamp(cache);
		ret = entry;
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
		cache->stats.puts++;
#endif
	}

	return ret;
}

struct llext_res_cache_entry *LLEXT_RES_CACHE_put(struct llext_res_cache *cache, llext_res_cache_entry_key key,
                                                  const void *data, size_t size) {
	struct llext_res_cache_entry *ret = NULL;

	/* Check the size before the reservation, so that a put that cannot store its data keeps the cache unchanged. */
	if (size <= (size_t)LLEXT_RES_CACHE_ENTRY_DATA_SIZE) {
		struct llext_res_cache_entry *entry = LLEXT_RES_CACHE_reserve(cache, key);
		(void)memcpy(entry->data, data, size);
		ret = LLEXT_RES_CACHE_commit(cache, entry, key, size);
	}

	return ret;
}

void LLEXT_RES_CACHE_invalidate(struct llext_res_cache *cache, llext_res_cache_entry_key key_prefix,
                                uintptr_t mask) {
	/* Invalidate all entries where (key & mask) matches key_prefix */
	for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
		if (EMPTY_CACHE_KEY != cache->entries[i].key) {
			if ((cache->entries[i].key & mask) == key_prefix) {
				cache->entries[i].key = EMPTY_CACHE_KEY;
				cache->entries[i].size = 0;
				cache->entries[i].last_access = 0;
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
				cache->stats.invalidations++;
#endif
			}
		}
	}
}

void LLEXT_RES_CACHE_clear(struct llext_res_cache *cache) {
	for (uint32_t i = 0u; i < (uint32_t)LLEXT_RES_CACHE_MAX_ENTRIES; i++) {
		cache->entries[i].key = EMPTY_CACHE_KEY;
		cache->entries[i].size = 0;
		cache->entries[i].last_access = 0;
	}
	cache->access_counter = 0;
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
	cache->stats.hits = 0;
	cache->stats.misses = 0;
	cache->stats.evictions = 0;
	cache->stats.puts = 0;
	cache->stats.invalidations = 0;
#endif /* LLEXT_RES_CACHE_ENABLE_STATS */
}

#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
void LLEXT_RES_CACHE_get_stats(const struct llext_res_cache *cache, struct llext_res_cache_stats *stats) {
	if (NULL != stats) {
		stats->hits = cache->stats.hits;
		stats->misses = cache->stats.misses;
		stats->evictions = cache->stats.evictions;
		stats->puts = cache->stats.puts;
		stats->invalidations = cache->stats.invalidations;
	}
}

#endif /* LLEXT_RES_CACHE_ENABLE_STATS */

/* -----------------------------------------------------------------------------
 * Cache Key Addressing
 * -----------------------------------------------------------------------------*/

llext_res_cache_entry_key LLEXT_RES_CACHE_generate_key(int32_t resource_id, int64_t offset) {
	assert(offset < CACHE_MAX_OFFSET);

	/* Align offset to block boundary */
	uint64_t offset_u = (uint64_t)offset;
	uint64_t block_size = (uint64_t)CACHE_BLOCK_SIZE;
	uint64_t mask = ~(block_size - 1U);
	uint64_t aligned_u = offset_u & mask;
	/* Combine resource ID and aligned offset into a unique key.
	 * Add 1 to resource_id to ensure key is never 0, since 0 is used
	 * as EMPTY_CACHE_KEY to mark empty cache slots. */
	int32_t rid_inc = resource_id + 1;
	uintptr_t resource_key = (uintptr_t)rid_inc;
	uintptr_t offset_part = (uintptr_t)aligned_u & CACHE_KEY_OFFSET_MASK;
	llext_res_cache_entry_key key = (resource_key << 24U) | offset_part;
	return key;
}

llext_res_cache_entry_key LLEXT_RES_CACHE_generate_key_prefix(int32_t resource_id) {
	int32_t rid_inc = resource_id + 1;
	uintptr_t resource_key = (uintptr_t)rid_inc;
	llext_res_cache_entry_key key_prefix = resource_key << 24U;
	return key_prefix;
}

size_t LLEXT_RES_CACHE_get_block_offset(int64_t file_pos) {
	uint64_t off_u = (uint64_t)file_pos;
	uint64_t mask_val = (uint64_t)CACHE_BLOCK_SIZE - 1U;
	uint64_t result = off_u & mask_val;
	return (size_t)result;
}

#ifdef __cplusplus
}
#endif
