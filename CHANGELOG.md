# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.1.0] - 2026-12-02

### Changed

- Reduce the RAM used by the loader by one cache block, and copy the data of a cache miss once only.
- Align the data of each cache entry on 32 bytes, so that a file system driver can fill it by DMA.
- Speed up sequential reads that stay in the same cache block.
- Stop reading the last block of a file again when a read reaches the end of the file.
- Move the C sources from `src/main/c` to the `inc` and `src` folders at the root of the repository.

## [1.0.0] - 2026-08-19

### Added

- Initial revision of LLEXT implementation over LLFS using a cache mechanism.
- Make the sources MISRA C:2012 compliant.

---
_Copyright 2023-2026 MicroEJ Corp. All rights reserved._
_Use of this source code is governed by a BSD-style license that can be found with this software._
_Build: 7E4D1F7C._