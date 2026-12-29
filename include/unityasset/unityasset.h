#ifndef UNITYASSET_UNITYASSET_H
#define UNITYASSET_UNITYASSET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#if defined(UNITYASSETBUNDLE_EXPORTS)
#define UA_API __declspec(dllexport)
#else
#define UA_API __declspec(dllimport)
#endif
#else
#define UA_API
#endif

#define UA_VERSION_STRING "0.1.0-dev"

/* Status codes returned by all fallible C API functions. */
typedef enum ua_status {
    UA_STATUS_OK = 0,
    UA_STATUS_INVALID_ARGUMENT = 1,
    UA_STATUS_IO_ERROR = 2,
    UA_STATUS_NOT_IMPLEMENTED = 3,
    UA_STATUS_FORMAT_ERROR = 4,
    UA_STATUS_OUT_OF_MEMORY = 5,
    UA_STATUS_INTERNAL_ERROR = 6
} ua_status;

/*
 * Opaque session handle. A context owns the last error message and, later,
 * the currently open bundle. It is not thread-safe; use one context per
 * thread or serialize access externally.
 */
typedef struct ua_context ua_context;

/* Returns the library version, e.g. "0.1.0-dev". The string is static. */
UA_API const char* ua_version(void);

/* Returns a static English description of a status code. */
UA_API const char* ua_status_message(ua_status status);

/* Creates a context. On success *out_context receives the new handle. */
UA_API ua_status ua_context_create(ua_context** out_context);

/* Destroys a context and closes any open bundle. NULL is accepted. */
UA_API void ua_context_destroy(ua_context* context);

/*
 * Returns the last error for this context as UTF-8, or an empty string if
 * no error has been recorded. The pointer is invalidated by the next call
 * that uses the same context. Returns NULL when context is NULL.
 */
UA_API const char* ua_context_last_error(const ua_context* context);

/*
 * Opens a bundle from a UTF-8 file path. Parsing is not implemented in the
 * scaffold: an existing file returns UA_STATUS_NOT_IMPLEMENTED and a missing
 * or unreadable file returns UA_STATUS_IO_ERROR.
 */
UA_API ua_status ua_bundle_open(ua_context* context, const char* utf8_path);

/* Closes the bundle owned by context, if any, and clears the last error. */
UA_API void ua_bundle_close(ua_context* context);

#ifdef __cplusplus
}
#endif

#endif /* UNITYASSET_UNITYASSET_H */
