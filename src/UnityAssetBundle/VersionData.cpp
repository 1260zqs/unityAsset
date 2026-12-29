#include "VersionData.h"

#include <cstddef>
#include <cstdint>

namespace unityasset {

namespace {

// Generated from the 2022.3.74f1 IDA database; see tools/extract_common_strings.py.
#include "VersionData_CommonStrings.inc"

}  // namespace

const uint8_t* GetCommonStringBuffer(size_t& outSize) {
    outSize = kCommonStringBufferSize;
    return kCommonStringBuffer;
}

}  // namespace unityasset
