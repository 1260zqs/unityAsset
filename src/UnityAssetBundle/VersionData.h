#pragma once

#include <cstddef>
#include <cstdint>

namespace unityasset {

// Returns the shared TypeTree string buffer extracted from Unity 2022.3.74f1
// (CommonStringTable::StaticInitialize @ 0x140c223a0). The buffer contains
// 112 NUL-terminated strings. The pointer is static and must not be freed.
const uint8_t* GetCommonStringBuffer(size_t& outSize);

}  // namespace unityasset
