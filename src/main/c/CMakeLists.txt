# CMake
#
# Copyright 2026 MicroEJ Corp. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be found with this software.
# Build: 7E4D1F7C.

target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_LIST_DIR}/inc)
target_sources(${target}
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/LLEXT_RES_cache_debug_impl.c
    ${CMAKE_CURRENT_LIST_DIR}/src/LLEXT_RES_cache_LLFS_impl.c
    ${CMAKE_CURRENT_LIST_DIR}/src/LLEXT_RES_cache_generic.c
    ${CMAKE_CURRENT_LIST_DIR}/src/LLEXT_RES_utils.c
)
