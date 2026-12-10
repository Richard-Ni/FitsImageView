/**
 * @file eds_types.h
 * @brief Minimal EDS SDK type shim for the vendored RGB stretch module
 *
 * The full edssdk edssdk/include/eds_types.h pulls in camera, ISP and pthread
 * headers that are not needed by eds_rgb_stretch.c / eds_histogram.c.  This
 * shim keeps only the error enum used by those two translation units so the
 * viewer remains self-contained (notably no pthread dependency on Windows).
 */

#ifndef EDS_TYPES_H
#define EDS_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EDS_SUCCESS = 0,
    EDS_ERROR_INVALID_PARAM = -1,
    EDS_ERROR_DEVICE_NOT_FOUND = -2,
    EDS_ERROR_DEVICE_BUSY = -3,
    EDS_ERROR_TIMEOUT = -4,
    EDS_ERROR_IO_ERROR = -5,
    EDS_ERROR_MEMORY_ERROR = -6,
    EDS_ERROR_NOT_SUPPORTED = -7,
    EDS_ERROR_UNKNOWN = -99
} eds_error_t;

#ifdef __cplusplus
}
#endif

#endif /* EDS_TYPES_H */
