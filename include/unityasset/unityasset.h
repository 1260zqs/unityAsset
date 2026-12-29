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

#define UA_VERSION_STRING "0.2.0-dev"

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

/* How ua_bundle_write writes the open bundle back to disk. */
typedef enum ua_write_mode {
    /* Re-emit the parsed header and copy stored blocks info/data in place. */
    UA_WRITE_PRESERVE = 0,
    /* Rebuild the container with uncompressed blocks and blocks info. */
    UA_WRITE_REPACK = 1
} ua_write_mode;

/*
 * Opaque session handle. A context owns the last error message and the
 * currently open ArchiveStorageReader. It is not thread-safe; use one
 * context per thread or serialize access externally.
 */
typedef struct ua_context ua_context;

/* Parsed UnityFS header and archive layout. All pointers are owned by the
 * context and remain valid until ua_bundle_close or ua_context_destroy. */
typedef struct ua_bundle_info {
    const char* signature;
    const char* unity_version;
    const char* unity_revision;
    uint32_t version;
    uint32_t flags;
    uint32_t compression_type;
    uint64_t declared_size;
    uint64_t file_size;
    uint64_t header_size;
    uint64_t blocks_info_offset;
    uint32_t compressed_blocks_info_size;
    uint32_t uncompressed_blocks_info_size;
    uint64_t data_offset;
    uint32_t block_count;
    uint32_t node_count;
    uint64_t total_uncompressed_size;
    uint64_t total_compressed_size;
} ua_bundle_info;

/* One entry of the blocks info table. */
typedef struct ua_block_info {
    uint32_t uncompressed_size;
    uint32_t compressed_size;
    uint16_t flags;
} ua_block_info;

/* One directory node. path is owned by the context; see ua_bundle_info. */
typedef struct ua_node_info {
    const char* path;
    uint64_t offset;
    uint64_t size;
    uint32_t flags;
} ua_node_info;

/* Returns the library version, e.g. "0.2.0-dev". The string is static. */
UA_API const char* ua_version(void);

/* Returns a static English description of a status code. */
UA_API const char* ua_status_message(ua_status status);

/* Creates a context. On success *out_context receives the new handle. */
UA_API ua_status ua_context_create(ua_context** out_context);

/* Destroys a context, closes any open bundle and releases all memory. */
UA_API void ua_context_destroy(ua_context* context);

/*
 * Returns the last error for this context as UTF-8, or an empty string if
 * no error has been recorded. The pointer is invalidated by the next call
 * that uses the same context. Returns NULL when context is NULL.
 */
UA_API const char* ua_context_last_error(const ua_context* context);

/*
 * Opens and parses a UnityFS bundle from a UTF-8 file path. Any previously
 * open bundle in the context is closed first. Only the UnityFS container
 * signature is implemented by this version.
 */
UA_API ua_status ua_bundle_open(ua_context* context, const char* utf8_path);

/* Returns information about the open bundle. */
UA_API ua_status ua_bundle_get_info(const ua_context* context, ua_bundle_info* out_info);

/* Returns one blocks info entry by index. */
UA_API ua_status ua_bundle_get_block(const ua_context* context, uint32_t index,
                                     ua_block_info* out_block);

/* Returns one directory node by index. */
UA_API ua_status ua_bundle_get_node(const ua_context* context, uint32_t index,
                                    ua_node_info* out_node);

/*
 * Decompresses one node and writes its bytes to utf8_output_path, replacing
 * an existing file. Parent directories are not created here; the CLI does
 * that. node_index refers to ua_bundle_get_node order.
 */
UA_API ua_status ua_bundle_extract_node(const ua_context* context, uint32_t node_index,
                                        const char* utf8_output_path);

/*
 * Writes the open bundle back to utf8_output_path. The input file may be the
 * same path as the output; the library writes a temporary file in the output
 * directory and replaces the destination afterwards.
 */
UA_API ua_status ua_bundle_write(const ua_context* context, const char* utf8_output_path,
                                 ua_write_mode mode);

/* Closes the bundle owned by context, if any, and clears the last error. */
UA_API void ua_bundle_close(ua_context* context);

#ifdef __cplusplus
}
#endif

#endif /* UNITYASSET_UNITYASSET_H */
