#ifndef UNITYASSET_UNITYASSET_H
#define UNITYASSET_UNITYASSET_H

#include <stddef.h>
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

#define UA_VERSION_STRING "0.4.0-dev"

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
    /* Re-emit the parsed container header and copy stored data. Fails if any
     * object has pending edits. */
    UA_WRITE_PRESERVE = 0,
    /* Rebuild the container with uncompressed blocks and blocks info. If
     * objects were edited with ua_object_set_field, affected SerializedFile
     * nodes are rebuilt and written into the output bundle. */
    UA_WRITE_REPACK = 1
} ua_write_mode;

/*
 * Opaque session handle. A context owns the last error message and the
 * currently open AssetBundle. It is not thread-safe; use one context per
 * thread or serialize access externally.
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

/* One SerializedFile node parsed from the bundle. */
typedef struct ua_serialized_file_info {
    const char* node_path;
    const char* unity_version;
    uint32_t version;
    uint32_t type_count;
    uint32_t object_count;
    uint64_t data_offset;
    uint64_t file_size;
    uint64_t metadata_size;
    uint32_t target_platform;
    uint32_t enable_type_tree;
    uint32_t metadata_big_endian;
    uint32_t script_count;
    uint32_t external_count;
    uint32_t ref_type_count;
} ua_serialized_file_info;

/* One FileIdentifier from SerializedFile::externals_. */
typedef struct ua_external_info {
    const char* path;
    const char* temp_empty;
    uint8_t guid[16];
    int32_t type;
    uint32_t file_id; /* PPtr.m_FileID value: external index + 1 */
} ua_external_info;

/* One entry of a SerializedFile type table. */
typedef struct ua_type_info {
    int32_t class_id;
    const char* class_name;
    int32_t script_type_index;
    uint32_t is_stripped;
    uint32_t node_count;
    uint8_t old_type_hash[16];
} ua_type_info;

/* One flattened TypeTree node in pre-order. Strings are context-owned. */
typedef struct ua_type_node_info {
    uint32_t level;
    const char* type_name;
    const char* name;
    uint32_t byte_size;
    uint32_t type_flags;
    uint32_t meta_flag;
    uint32_t version;
    uint32_t index;
} ua_type_node_info;

/* Object metadata (SerializedFile::ObjectInfo plus class/status fields). */
typedef struct ua_object_info {
    int64_t path_id;
    uint32_t class_id;
    const char* class_name;
    uint32_t type_index;
    uint64_t byte_start;
    uint64_t byte_size;
    uint32_t modified; /* 0 or 1: field edits pending on this object */
    uint32_t decoded;  /* 0 or 1: generic TypeTree decode succeeded */
} ua_object_info;

/* Returns the library version, e.g. "0.3.0-dev". The string is static. */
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
 * Opens a UnityFS bundle, parses its SerializedFile nodes and decodes objects
 * whose TypeTrees are supported. Any previously open bundle is closed first.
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
 * that.
 */
UA_API ua_status ua_bundle_extract_node(const ua_context* context, uint32_t node_index,
                                        const char* utf8_output_path);

/*
 * Writes the open bundle back to utf8_output_path. The input file may be the
 * same path as the output.
 */
UA_API ua_status ua_bundle_write(const ua_context* context, const char* utf8_output_path,
                                 ua_write_mode mode);

/* Closes the bundle owned by context, if any, and clears the last error. */
UA_API void ua_bundle_close(ua_context* context);

/* ---- SerializedFile and object access (Unity 2022.3.74f1) ---- */

/* Number of SerializedFile nodes parsed from the open bundle. */
UA_API ua_status ua_bundle_get_serialized_file_count(const ua_context* context,
                                                     uint32_t* out_count);

/* Information about one SerializedFile. Pointers are owned by the context. */
UA_API ua_status ua_bundle_get_serialized_file(const ua_context* context, uint32_t index,
                                               ua_serialized_file_info* out_info);

/* Number of objects (SerializedFile::ObjectInfo entries) in a SerializedFile. */
UA_API ua_status ua_serialized_file_get_object_count(const ua_context* context,
                                                     uint32_t file_index, uint32_t* out_count);

/* Object metadata by object-table index. class_name is owned by the context. */
UA_API ua_status ua_serialized_file_get_object(const ua_context* context, uint32_t file_index,
                                               uint32_t object_index,
                                               ua_object_info* out_info);

/* Returns one external FileIdentifier entry by index (file_id = index + 1). */
UA_API ua_status ua_serialized_file_get_external(const ua_context* context, uint32_t file_index,
                                                 uint32_t external_index,
                                                 ua_external_info* out_info);

/* Returns type metadata for a SerializedFile type-table entry. */
UA_API ua_status ua_serialized_file_get_type(const ua_context* context, uint32_t file_index,
                                             uint32_t type_index, ua_type_info* out_info);

/*
 * Returns one TypeTree node of a type, flattened in pre-order (root first,
 * children immediately after their parent). Strings are context-owned.
 */
UA_API ua_status ua_serialized_file_get_type_node(const ua_context* context, uint32_t file_index,
                                                  uint32_t type_index, uint32_t node_index,
                                                  ua_type_node_info* out_info);

/*
 * Reads a field by path, e.g. "m_Name" or "m_Container[0].first". Strings are
 * returned as plain text; non-scalar values are returned as a compact
 * JSON-like value. On success *out_utf8 is allocated with malloc and must be
 * released with ua_free(). On failure *out_utf8 is set to NULL.
 */
UA_API ua_status ua_object_get_field(const ua_context* context, uint32_t file_index,
                                     int64_t path_id, const char* utf8_field_path,
                                     char** out_utf8);

/*
 * Formats the decoded object. Arrays are truncated after max_array_items.
 * *out_utf8 must be released with ua_free().
 */
UA_API ua_status ua_object_dump(const ua_context* context, uint32_t file_index, int64_t path_id,
                                uint32_t max_array_items, char** out_utf8);

/*
 * Edits a primitive or string field in place in the in-memory object value
 * tree and marks the object modified. Call ua_bundle_write(..., UA_WRITE_REPACK)
 * to write the edited bundle. Value parsing follows the field's TypeTree type.
 */
UA_API ua_status ua_object_set_field(const ua_context* context, uint32_t file_index,
                                     int64_t path_id, const char* utf8_field_path,
                                     const char* utf8_value);

/*
 * Copies an object's raw serialized bytes into a malloc-allocated buffer.
 * Release *out_data with ua_free(). For a zero-byte object *out_data may be
 * NULL and *out_size is 0.
 */
UA_API ua_status ua_object_read_raw(const ua_context* context, uint32_t file_index,
                                    int64_t path_id, void** out_data, size_t* out_size);

/* Releases memory returned by this API (out_utf8, ua_object_read_raw). */
UA_API void ua_free(void* memory);

#ifdef __cplusplus
}
#endif

#endif /* UNITYASSET_UNITYASSET_H */
