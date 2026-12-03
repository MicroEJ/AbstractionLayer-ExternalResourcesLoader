/*
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief LRU cache data structures and API declarations for external resource loader.
 * @author MicroEJ Developer Team
 * @version 1.1.0
 */

#ifndef LLEXT_RES_CACHE_H
#define LLEXT_RES_CACHE_H

#ifdef __cplusplus
extern "C" {
#endif

// -----------------------------------------------------------------------------
// Includes
// -----------------------------------------------------------------------------

#include <stddef.h>
#include <stdint.h>
#include "LLEXT_RES_cache_configuration.h"

/* -----------------------------------------------------------------------------
 * Cache Data Structures
 * -----------------------------------------------------------------------------*/

/** Type for a key identifying a cache entry. */
typedef uintptr_t llext_res_cache_entry_key;

#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
/**
 * @brief Statistics for the cache
 */
struct llext_res_cache_stats {
	/** Number of successful cache lookups (hits) */
	uint32_t hits;
	/** Number of failed cache lookups (misses) */
	uint32_t misses;
	/** Number of cache entries evicted to make room for new data */
	uint32_t evictions;
	/** Number of put operations */
	uint32_t puts;
	/** Number of entries invalidated */
	uint32_t invalidations;
};

#endif /* LLEXT_RES_CACHE_ENABLE_STATS */

/** Alignment in bytes of the data of every cache entry.
 * 32 bytes is the data cache line size of the Cortex-M7 and Cortex-M33 cores. A file system driver can then transfer
 * a block by DMA straight into an entry, with no bounce buffer and no cache maintenance on a line shared with another
 * variable. */
#define CACHE_ENTRY_DATA_ALIGNMENT 32u

/** Aligns the declared object on CACHE_ENTRY_DATA_ALIGNMENT bytes. */
#if defined(__GNUC__) || defined(__ICCARM__)
#define CACHE_ENTRY_DATA_ALIGNED __attribute__((aligned(CACHE_ENTRY_DATA_ALIGNMENT)))
#else
#define CACHE_ENTRY_DATA_ALIGNED _Alignas(CACHE_ENTRY_DATA_ALIGNMENT)
#endif

/**
 * @brief A cache entry for llext_res_cache
 *
 * The data is the first member, so the alignment of the entry is the alignment of its data. The compiler pads the
 * entry to a multiple of CACHE_ENTRY_DATA_ALIGNMENT, so the data of every entry of an array is aligned too.
 */
struct llext_res_cache_entry {
	/** The data stored */
	CACHE_ENTRY_DATA_ALIGNED unsigned char data[LLEXT_RES_CACHE_ENTRY_DATA_SIZE];
	/** The key identifying the entry */
	llext_res_cache_entry_key key;
	/** Size of the data stored */
	size_t size;
	/** Logical timestamp of last access (higher = more recent) */
	uint32_t last_access;
};

/**
 * @brief A structure holding cache entries for cached data reads
 */
struct llext_res_cache {
	/** An array of entries */
	struct llext_res_cache_entry entries[LLEXT_RES_CACHE_MAX_ENTRIES];
	/** Global access counter (logical clock for LRU) */
	uint32_t access_counter;
#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
	/** Cache statistics */
	struct llext_res_cache_stats stats;
#endif /* LLEXT_RES_CACHE_ENABLE_STATS */
};

/* -----------------------------------------------------------------------------
 * Cache Key Addressing
 * -----------------------------------------------------------------------------*/

/** Cache block size for alignment (must match LLEXT_RES_CACHE_ENTRY_DATA_SIZE) */
#define CACHE_BLOCK_SIZE LLEXT_RES_CACHE_ENTRY_DATA_SIZE

/** Maximum file offset that can be uniquely encoded in the cache key (24-bit offset field).
 * Reads beyond this offset bypass the cache to avoid key collisions. */
#define CACHE_MAX_OFFSET ((int64_t)0x1000000)

/** Mask for extracting resource ID portion of cache key (upper 8 bits) */
#define CACHE_KEY_RESOURCE_MASK ((uintptr_t)0xFF000000u)

/** Mask for extracting the block-aligned offset portion of cache key (lower 24 bits) */
#define CACHE_KEY_OFFSET_MASK ((uintptr_t)0x00FFFFFFu)

/* Compile-time check: CACHE_BLOCK_SIZE must be a power of 2 */
/* cppcheck-suppress misra-c2012-2.5 ; compile-time assertion macro used only at definition */
/* cppcheck-suppress misra-c2012-10.4 ; both operands are essentially unsigned, macro expands to unsigned int literal */
/* cppcheck-suppress misra-c2012-17.3 ; _Static_assert is a C11 keyword, and the build compiles with -std=c99 where
 * GCC accepts it as an extension; cppcheck parses it as a call to an undeclared function */
_Static_assert(((CACHE_BLOCK_SIZE) > 0u) && (((CACHE_BLOCK_SIZE)&((CACHE_BLOCK_SIZE)-1u)) == 0u),
               "CACHE_BLOCK_SIZE must be a power of 2");

/**
 * @brief Generates a block-aligned cache key based on resource ID and offset.
 *
 * The cache key combines the resource ID and the block-aligned offset to create
 * a unique identifier for cached data. This ensures that reads within the same
 * block share the same cache entry.
 *
 * @param resource_id The resource identifier (must be < 254)
 * @param offset The current file offset (must be < CACHE_MAX_OFFSET; will be aligned to block boundary)
 * @return A unique cache key for the aligned block
 */
llext_res_cache_entry_key LLEXT_RES_CACHE_generate_key(int32_t resource_id, int64_t offset);

/**
 * @brief Generates the cache key prefix for a given resource ID.
 *
 * Used to invalidate all cache entries belonging to a resource.
 * Use with CACHE_KEY_RESOURCE_MASK in LLEXT_RES_CACHE_invalidate().
 *
 * @param resource_id The resource identifier
 * @return The key prefix (upper 8 bits set, lower 24 bits zero)
 */
llext_res_cache_entry_key LLEXT_RES_CACHE_generate_key_prefix(int32_t resource_id);

/**
 * @brief Returns the byte position within the cache block that contains the given file position.
 *
 * Equivalent to: file_pos % CACHE_BLOCK_SIZE
 *
 * For example, with CACHE_BLOCK_SIZE=512 and file_pos=700:
 *   - the block starts at 512, so the intra-block position is 700 - 512 = 188
 *
 * @param file_pos The current file position (must be non-negative)
 * @return The intra-block position (0 to CACHE_BLOCK_SIZE-1)
 */
size_t LLEXT_RES_CACHE_get_block_offset(int64_t file_pos);

/* -----------------------------------------------------------------------------
 * Cache API
 * -----------------------------------------------------------------------------*/

/**
 * @brief Retrieves a cache entry
 * @param[in] cache the cache structure
 * @param[in] key the key under which the data is stored
 * @param[in] size the number of bytes to retrieve
 * @return a pointer to the cache entry, or NULL if no matching entry was found
 */
struct llext_res_cache_entry *LLEXT_RES_CACHE_get(struct llext_res_cache *cache, llext_res_cache_entry_key key,
                                                  size_t size);

/**
 * @brief Stores data into a cache entry
 * @param[in] cache the cache structure
 * @param[in] key the key under which the data will be stored
 * @param[in] data the data to store
 * @param[in] size the number of bytes to store
 * @return a pointer to the cache entry holding the stored data, or NULL if it could not be stored
 */
struct llext_res_cache_entry *LLEXT_RES_CACHE_put(struct llext_res_cache *cache, llext_res_cache_entry_key key,
                                                  const void *data, size_t size);

/**
 * @brief Records an access to an entry found without LLEXT_RES_CACHE_get(), as LLEXT_RES_CACHE_get() does for the
 * entry it returns.
 *
 * Updates the LRU timestamp of the entry, so that an entry read through a remembered pointer is not evicted as if it
 * was unused, and counts a hit.
 *
 * @param[in] cache the cache structure
 * @param[in] entry an entry of the cache that holds data
 */
void LLEXT_RES_CACHE_touch(struct llext_res_cache *cache, struct llext_res_cache_entry *entry);

/**
 * @brief Gives the cache entry that will store the data of a key, so that the caller can fill it in place.
 *
 * Selects the entry that already holds the key, else an empty entry, else the least recently used entry. The entry is
 * emptied before it is returned: until LLEXT_RES_CACHE_commit() is called, no entry holds the key. A caller that
 * cannot fill the entry does not call LLEXT_RES_CACHE_commit(), and the entry stays empty.
 *
 * Use this function instead of LLEXT_RES_CACHE_put() to read a block straight into the cache, with no intermediate
 * buffer and no copy.
 *
 * @param[in] cache the cache structure
 * @param[in] key the key under which the data will be stored
 * @return a pointer to the empty cache entry. Its data member can receive up to LLEXT_RES_CACHE_ENTRY_DATA_SIZE bytes.
 */
struct llext_res_cache_entry *LLEXT_RES_CACHE_reserve(struct llext_res_cache *cache, llext_res_cache_entry_key key);

/**
 * @brief Makes the data written into an entry given by LLEXT_RES_CACHE_reserve() available to LLEXT_RES_CACHE_get().
 *
 * @param[in] cache the cache structure
 * @param[in] entry the entry given by LLEXT_RES_CACHE_reserve()
 * @param[in] key the key given to LLEXT_RES_CACHE_reserve()
 * @param[in] size the number of bytes written into the data of the entry
 * @return the entry, or NULL if size is larger than LLEXT_RES_CACHE_ENTRY_DATA_SIZE. The entry then stays empty.
 */
struct llext_res_cache_entry *LLEXT_RES_CACHE_commit(struct llext_res_cache *cache,
                                                     struct llext_res_cache_entry *entry,
                                                     llext_res_cache_entry_key key, size_t size);

/**
 * @brief Invalidates all cache entries matching a key prefix
 * @param[in] cache the cache structure
 * @param[in] key_prefix the key prefix to match (upper bits identify the resource)
 * @param[in] mask the mask to apply to keys before comparing with prefix
 *
 * This function removes all cache entries where (entry->key & mask) == key_prefix.
 * Useful for invalidating all entries for a specific resource when it is closed.
 */
void LLEXT_RES_CACHE_invalidate(struct llext_res_cache *cache, llext_res_cache_entry_key key_prefix,
                                uintptr_t mask);

/**
 * @brief Clears all cache entries and resets statistics.
 *
 * Sets all entries to empty, resets the access counter, and clears all
 * statistics counters. Use this to ensure benchmark isolation between
 * test runs.
 *
 * @param[in,out] cache the cache structure to clear
 */
void LLEXT_RES_CACHE_clear(struct llext_res_cache *cache);

#if defined(LLEXT_RES_CACHE_ENABLE_STATS)
/**
 * @brief Gets the current cache statistics
 * @param[in] cache the cache structure
 * @param[out] stats pointer to a statistics structure to fill
 */
void LLEXT_RES_CACHE_get_stats(const struct llext_res_cache *cache, struct llext_res_cache_stats *stats);
#endif /* LLEXT_RES_CACHE_ENABLE_STATS */

/** Cache instance defined in LLEXT_RES_cache_LLFS_impl.c */
extern struct llext_res_cache g_cache;

#ifdef __cplusplus
}
#endif

#endif /* LLEXT_RES_CACHE_H */
