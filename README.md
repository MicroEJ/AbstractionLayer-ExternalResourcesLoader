![ARCH](https://shields.microej.com/endpoint?url=https://repository.microej.com/packages/badges/arch_8.0.json)
![FS](https://shields.microej.com/endpoint?url=https://repository.microej.com/packages/badges/fs_6.json)

# Abstraction Layer for External Resources Loader - LLFS Cache Based

# Overview

This implementation uses MicroEJ FS Pack Low Level APIs (LLFS) to load external resources from the filesystem. 
It includes an LRU cache to improve performance for frequently accessed resources like fonts or translations.

The following performance improvements have been noticed, compared to an implementation over filesystem with no cache:

- Fonts are up to 1.9x faster to load.
- Translations are up to 10x faster to load.

> Test Conditions: STM32F7508-DK (Cortex-M7, 216MHz) with 10x512Byte cache blocks.

## Component layers

<img src="./images/architecture-overview.png" alt="Architecture Overview" style="width:550px; height:auto;">

## Features

- **LLFS API integration**: Uses `*_action()` functions from the FS Abstration Layers.
- **LRU cache**: Block-aligned cache with configurable entry count and block size.
- **Deferred seeks**: Seek operations only update a virtual position; the actual LLFS seek is deferred until the next cache miss, eliminating I/O on cache hits.
- **Cache statistics**: Optional monitoring of hits, misses, evictions.

# Usage

## Integration

A ready to use ``CMakeLists.txt`` is provided to ease the integration of this component.

## Configuration

All compile-time options are in `inc/LLEXT_RES_cache_configuration.h`.
To override default values, create a `veeport_configuration.h` file in your VEE Port project's include path and define the macros you want to change.
The configuration header will automatically include this file if it exists (via `__has_include`), and any macro defined there takes precedence over the defaults.

| Define | Default | Description |
|--------|---------|-------------|
| `LLEXT_FS_BASE_PATH` | `"/"` | Base path prepended to resource paths. External resources should be located under this folder |
| `LLEXT_MAX_OPEN_RESOURCES` | `10` | Maximum number of concurrently opened resources (must be <= 254) |
| `LLEXT_RES_CACHE_DISABLE_CACHE` | *(not defined)* | Define to disable the cache entirely (direct LLFS reads) |
| `LLEXT_RES_CACHE_MAX_ENTRIES` | `10u` | Number of cache entries |
| `LLEXT_RES_CACHE_ENTRY_DATA_SIZE` | `512u` | Block size in bytes per cache entry |
| `LLEXT_RES_CACHE_ENABLE_STATS` | *(not defined)* | Define to enable cache statistics tracking |
| `LLEXT_DEBUG` | *(not defined)* | Define to enable debug traces via `printf` |

## RAM Footprint

The cache is allocated statically and its RAM usage is determined at compile time by two parameters: the number of entries (`LLEXT_RES_CACHE_MAX_ENTRIES`) and the block size (`LLEXT_RES_CACHE_ENTRY_DATA_SIZE`).

The data of each cache entry starts at a multiple of 32 bytes, so a file system driver can transfer a block by DMA straight into it.
On a 32-bit target, each cache entry uses:

```
sizeof(llext_res_cache_entry) = LLEXT_RES_CACHE_ENTRY_DATA_SIZE + 12 bytes (key + size + last_access),
                                rounded up to a multiple of 32 bytes
```

Total cache RAM:

```
Total = LLEXT_RES_CACHE_MAX_ENTRIES × sizeof(llext_res_cache_entry)
        + 32 bytes (access_counter, statistics if LLEXT_RES_CACHE_ENABLE_STATS is defined, and padding)
```

A cache miss reads the block straight into the cache entry that stores it, so the loader uses no other block buffer.

| Entries | Block size | RAM usage           |
|---------|------------|---------------------|
| 5       | 128 B      | 832 B               |
| 16      | 256 B      | ~4.5 KB             |
| 32      | 256 B      | ~9.0 KB             |

### Sizing Guidelines

The cache is primarily beneficial for resources loaded by chunks (e.g. fonts, translations), 
where the same small regions of a file are read repeatedly 
(e.g., glyph data for frequently displayed characters). 
For these use cases, even a small cache (5-16 entries) provides a significant hit rate.

**Image loading will bypass the cache automatically when the its size is bigger than a cache block.**
Images are read sequentially and stored in the ``Images Heap``.
For more information, refer to [Image Loading from External Memory](https://docs.microej.com/en/latest/VEEPortingGuide/uiImageLoader.html#section-image-external-memory).

When dimensioning the cache, consider the following:

- **Block size** (`LLEXT_RES_CACHE_ENTRY_DATA_SIZE`): Should be large enough to cover typical font read patterns. 256 B or 512 B are good starting points. Larger blocks improve the chance that consecutive small reads hit the same cached block, but waste RAM if only a small portion of each block is used.
- **Number of entries** (`LLEXT_RES_CACHE_MAX_ENTRIES`): Determines how many distinct blocks can be cached simultaneously. For font rendering, the working set depends on the number of distinct characters and fonts displayed on screen.
  Use the cache statistics to check the number of cache evictions and set `LLEXT_RES_CACHE_MAX_ENTRIES` accordingly.

Enable `LLEXT_RES_CACHE_ENABLE_STATS` during development to monitor hits, misses, and evictions, and use these metrics to fine-tune the configuration for your application.

To retrieve cache statistics from Managed Code, refer to the ``ExternalResourcesBenchmark`` sample provided in the [Example-ExternalResourceLoader](https://github.com/MicroEJ/Example-ExternalResourceLoader) repository.

# Requirements

- MicroEJ Architecture 8.0 or higher
- MicroEJ Pack FS 6.0 or higher and AbstractionLayer-FS-Generic 2.2.0
- AbstractionLayer-CORE 1.0.0 or higher

# Validation

Here is a non exhaustive list of tested environments:

- VEE Ports:
  - VEEPort-STM32F7508-DK 2.3.3 (FatFS back-end)
  - VEEPort-Zephyr 3.0.0 (Zephyr FS over FatFS back-end)
  - VEEPort-Linux 3.3.1 (LLFS over FS POSIX back-end)
- C Modules:
  - AbstractionLayer-FS-Generic 2.2.0
  - AbstractionLayer-CORE 1.0.0

# MISRA Compliance

This Abstraction Layer implementation is MISRA-compliant (MISRA C:2012) with some noted exceptions.
It has been verified with Cppcheck v2.19. Here is the list of deviations from MISRA standard:

| Deviation  | Category | Justification                                                                                     |
|:----------:|:--------:|:------------------------------------------------------------------------------------------------- |
|  Rule 2.5  | Advisory | A macro can be defined at API level and not used by the application.                              |
|  Rule 8.7  | Advisory | The `LLEXT_RES_*` functions are the LLAPI of the Core Engine, and Java calls the `LLEXT_RES_CACHE_debug_*` functions. The analysis does not see these callers. |
| Rule 10.4  | Required | Both operands are essentially unsigned: the macro expands to an unsigned literal.                 |
| Rule 11.5  | Advisory | `void*` to `uint8_t*` cast required by LLFS read API.                                            |
| Rule 15.1  | Advisory | Used to favor a linear code progression and single exit point functions.                          |
| Rule 17.3  | Mandatory | `_Static_assert` is a C11 keyword, which the analysis reads as an implicit function call in C99. |
| Rule 19.2  | Advisory | `FS_worker_param_t` is a union defined in external `fs_helper.h` API.                            |
| Rule 21.6  | Required | Used for debug trace logging via `printf`.                                                        |
| Rule 21.15 | Required | Both pointers point to `char` type, compatible for `memcpy`.                                      |

# Known Issues/Limitations

- This External Resources Loader performs file system accesses in the context of MICROEJ VEE task.
  Too long file access times can lead to long idle times of MICROEJ VEE.

# Dependencies

See [Requirements section](#requirements).

# Source

## Project Structure

| File | Role |
|------|------|
| `inc/LLEXT_RES_cache_configuration.h` | All compile-time options and cache tuning defines |
| `inc/LLEXT_RES_cache.h` | Cache data structures, API declarations, and cache key addressing (key generation, block offset) |
| `inc/LLEXT_RES_utils.h` | Utility function declarations, compile-time guards |
| `src/LLEXT_RES_cache_LLFS_impl.c` | LLEXT_RES API implementation: read routing, virtual position tracking, calls to LLFS APIs |
| `src/LLEXT_RES_cache_generic.c` | Reusable LRU cache engine (key/value store with eviction) and cache key addressing |
| `src/LLEXT_RES_utils.c` | Resource table management (`llext_res_g_resources`), slot allocation/validation, path construction |
| `src/LLEXT_RES_cache_debug_impl.c` | SNI native implementation for exposing cache statistics to Managed Code |

## Read Flow

When `LLEXT_RES_read()` is called, the implementation selects one of three paths depending on the request:

```
  LLEXT_RES_read(resourceId, buf, size)
         |
         v
  +-------------------+       +-------------------+
  | Compute           |       | Cache disabled?   |--- yes ---> Direct LLFS read
  | block_offset,     |       | (compile-time)    |
  | available_in_block|       +-------------------+
  +-------------------+              | no
         |                           v
         |                  +-----------------+
         +--- spans ------->| Bypass cache:   |
         |    multiple      | LLFS seek +     |
         |    blocks?       | LLFS read       |
         |                  +-----------------+
         |                  +-----------------+
         +--- offset ------>| Bypass cache:   |
         |   >= 16 MB?      | (same)          |
         |   (key limit)    +-----------------+
         |
         v
  +-------------------+
  | Generate cache    |
  | key from          |
  | resourceId +      |
  | aligned offset    |
  +-------------------+
         |
         v
  +-------------------+
  | CACHE_get(key)    |
  +-------------------+
       /         \
    found       not found
      |              |
      v              v
  +-----------+  +---------------------+
  | Cache HIT |  | Cache MISS          |
  | memcpy()  |  | LLFS seek           |
  | from      |  | CACHE_reserve(key)  |
  | cached    |  | LLFS read into entry|
  | block     |  | CACHE_commit(key)   |
  +-----------+  | memcpy(requested    |
                 |   portion)          |
      |          +---------------------+
      v              |
  +-------------------+
  | Update            |
  | virtual_pos       |
  | (no LLFS call)    |
  +-------------------+
```

**Key points:**
- On a **cache hit**, no LLFS call is made at all: data is copied from the cached block and only `virtual_pos` is updated.
- Each open resource remembers the cache entry of its last cached read. A read that stays in that block is served from it with no key generation and no cache lookup, as long as the entry still holds the same key.
- A read that reaches the end of the file returns the bytes up to the end of the file from the cached last block, and a read at the end of the file returns `LLEXT_RES_EOF` with no LLFS call.
- On a **cache miss**, an entire block-sized chunk is read from storage (starting at the block-aligned offset) straight into a cache entry, and the requested portion is copied out. The data is copied once only. If the read fails, the entry stays empty.
- Requests that **span multiple blocks** or exceed the **16 MB cacheable offset limit** (24-bit offset field in the cache key) bypass the cache entirely to avoid complexity and key collisions.

## Resource Table

Opened resources are tracked in a fixed-size table (`llext_res_g_resources[LLEXT_MAX_OPEN_RESOURCES]`), defined in `LLEXT_RES_utils.c`. The resource ID returned to the caller is `slot_index + 1` (so it is never zero). A compile-time assertion enforces `LLEXT_MAX_OPEN_RESOURCES <= 254` to fit in the 8-bit cache key resource field.

```
  llext_res_g_resources[]
  +-------+----------+-----------+-------------+---------+
  | Index | in_use   | file_id   | file_size   | virtual |
  |       |          |           |             | _pos    |
  +-------+----------+-----------+-------------+---------+
  |   0   | USED     |     3     | 48000       |   256   |  --> resourceId = 1
  |   1   | FREE     |    -      |     0       |     0   |
  |   2   | USED     |     7     | 12345       |  1024   |  --> resourceId = 3
  |  ...  |   ...    |   ...     |    ...      |   ...   |
  +-------+----------+-----------+-------------+---------+
```

- `file_id`: The LLFS file descriptor for this resource.
- `file_size`: Captured at open time via `LLFS_File_IMPL_get_length_with_fd_action()`, used to compute available bytes and to clamp cache block reads near end-of-file.
- `virtual_pos`: The caller-visible file position. Updated on every read/seek but the LLFS internal position is only synced lazily on cache misses, saving I/O syscalls on cache hits.

## Cache Key Encoding

Each cache key is a 32-bit value that uniquely identifies a block of data for a given resource. Key generation and block offset calculation are implemented in `LLEXT_RES_cache_generic.c` via `LLEXT_RES_CACHE_generate_key()` and `LLEXT_RES_CACHE_get_block_offset()`:

```
  31        24 23                           0
  +----------+------------------------------+
  | resource |     block-aligned offset     |
  | ID + 1   |     (lower 24 bits)          |
  +----------+------------------------------+
       8 bits            24 bits

  Example: resourceId=2, file offset=300
    - Block-aligned offset = 300 & ~(BLOCK_SIZE-1) = 256  (0x100)
    - Key = (2+1) << 24 | 0x000100 = 0x03000100
```

- The resource ID is incremented by 1 before encoding, so that key `0x00000000` is never produced (it is reserved as `EMPTY_CACHE_KEY` to mark free cache slots).
- The 24-bit offset field supports unique keys up to offset 16 MB (`0x1000000`). Reads beyond this limit bypass the cache to avoid collisions. An `assert()` in `LLEXT_RES_CACHE_generate_key()` guards against out-of-range offsets.
- A compile-time `_Static_assert` enforces that `CACHE_BLOCK_SIZE` (= `LLEXT_RES_CACHE_ENTRY_DATA_SIZE`) is a power of 2, which is required for the block alignment bitmask to work correctly.
- On `LLEXT_RES_close()`, all cache entries for the closed resource are invalidated via `LLEXT_RES_CACHE_generate_key_prefix()`: `(entry->key & 0xFF000000) == key_prefix`.

## Virtual Position (Deferred Seek)

To avoid unnecessary LLFS I/O, the implementation maintains a `virtual_pos` per resource that tracks the caller-visible file position independently from LLFS's internal position:

```
  Caller:  seek(offset=500)  -->  virtual_pos = 500  (no LLFS seek)
  Caller:  read(buf, 20)
              |
              v
         Is data in cache?
            /          \
         yes            no
          |              |
   memcpy from       LLFS seek(500)   <-- lazy sync happens here
   cached block      LLFS read(...)
          |              |
   virtual_pos=520   virtual_pos=520
   (LLFS unchanged)  (LLFS synced)
```

This means that a sequence of seek+read operations that hit the cache will never call LLFS seek or read at all, which is the common case during font rendering where the same character glyphs are accessed repeatedly.

## LRU Cache Structure

The cache is a flat array of `LLEXT_RES_CACHE_MAX_ENTRIES` entries, shared across all open resources:

```
  g_cache
  +-------------------+
  | access_counter: 7 |  (global logical clock)
  +-------------------+
  | entries[]         |
  | +---+------+----+ |
  | |key| data |acc | |  acc = last_access timestamp
  | +---+------+----+ |
  | [0] 0x02000100  5 |  <-- oldest (LRU victim candidate)
  | [1] 0x03000000  7 |  <-- most recent
  | [2] 0x02000000  6 |
  | [3] 0x00000000  0 |  <-- empty (key = EMPTY_CACHE_KEY)
  | [4] 0x02000200  5 |
  | +---+------+---+  |
  +-------------------+
```

**Eviction policy**: When a `put` finds no empty slot and no matching key to update, it scans all entries and evicts the one with the lowest `last_access` value (least recently used).

**Counter wrap-around**: The `access_counter` is a `uint32_t` that increments on every `get` hit or `put`. When it approaches `UINT32_MAX` (threshold: `UINT32_MAX - 1000`), all `last_access` values are renormalized by subtracting the minimum, preserving relative ordering while resetting the counter to a safe range.

## Cache Invalidation on Close

When a resource is closed, all its cache entries must be removed to prevent stale data if the slot is later reused for a different file:

```
  LLEXT_RES_close(resourceId=2)
         |
         v
  key_prefix = (2+1) << 24 = 0x03000000
  mask       = 0xFF000000

  For each entry:
    if (entry.key & 0xFF000000) == 0x03000000  --> invalidate
```

This ensures that only entries belonging to the closed resource are removed, leaving entries for other resources untouched.

# Restrictions

None.

---

_Copyright 2023-2026 MicroEJ Corp. All rights reserved._
_Use of this source code is governed by a BSD-style license that can be found with this software._
_Build: 7E4D1F7C._
