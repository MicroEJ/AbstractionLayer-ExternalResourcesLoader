/*
 * Copyright 2026 MicroEJ Corp. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be found with this software.
 * Build: 7E4D1F7C.
 */

/**
 * @file
 * @brief LLEXT_RES error definitions.
 * @author MicroEJ Developer Team
 * @version 1.0.0
 */

#ifndef LLEXT_RES_ERRORS_H
#define LLEXT_RES_ERRORS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes for LLEXT_RES abstraction layer (use as function return values).
 * Generic codes (RETURN_CODE_SUCCESS, RETURN_CODE_ERROR_UNDEFINED) are in veeport_errors.h. */

/** @brief An undefined LLEXT_RES error occurred.
 * Error codes (-1) and (-2) are reserved. */
#define LLEXT_RES_RETURN_CODE_ERROR_UNDEFINED (-3)

#ifdef __cplusplus
}
#endif

#endif /* LLEXT_RES_ERRORS_H */
