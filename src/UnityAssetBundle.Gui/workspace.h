#pragma once

#include "unityasset/unityasset.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace uagui {

std::wstring Utf8ToWide(const char* utf8);
std::string WideToUtf8(const std::wstring& wide);

struct LoadedBundle {
    uint32_t id = 0;
    std::wstring path;
    std::string utf8Path;
    ua_context* context = nullptr;  // owned raw pointer, destroyed explicitly
    uint32_t serializedFileCount = 0;
    uint32_t objectCount = 0;
    uint32_t externalCount = 0;
};

struct ExternalRef {
    uint32_t bundleId = 0;
    uint32_t fileIndex = 0;
    uint32_t externalIndex = 0;  // PPtr.m_FileID == externalIndex + 1
    std::string path;
    std::string tempEmpty;
    std::array<uint8_t, 16> guid{};
    int32_t type = 0;

    bool resolved = false;
    uint32_t resolvedBundleId = 0;
    uint32_t resolvedFileIndex = 0;
};

// Read-only multi-bundle workspace. Owns every ua_context* as a raw pointer
// and deletes it explicitly in CloseBundle / CloseAll / the destructor.
class Workspace {
public:
    Workspace() = default;
    ~Workspace();

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    // Opens one bundle and inserts it into the workspace, replacing any bundle
    // already loaded from the same normalized path. Returns the new bundle id
    // or 0 on failure (errorOut describes the failure).
    uint32_t LoadBundle(const std::wstring& path, std::wstring& errorOut);

    void CloseBundle(uint32_t bundleId);
    void CloseAll();

    // Closes and reopens every loaded bundle in order. Returns the last
    // successfully reloaded bundle id, or 0 if none remains.
    uint32_t ReloadAll(std::wstring& errorsOut);

    [[nodiscard]] const std::vector<LoadedBundle*>& GetBundles() const noexcept {
        return bundles_;
    }
    [[nodiscard]] const std::vector<ExternalRef>& GetExternals() const noexcept {
        return externals_;
    }
    [[nodiscard]] const LoadedBundle* FindBundle(uint32_t bundleId) const noexcept;
    [[nodiscard]] const ExternalRef* FindExternal(uint32_t bundleId, uint32_t fileIndex,
                                                  uint32_t externalIndex) const noexcept;
    [[nodiscard]] uint32_t UnresolvedExternalCount() const noexcept;

    // Resolution matches FileIdentifier.path (or its archive basename) against
    // SerializedFile node paths of all loaded bundles.
    void ResolveAll();

    // ---- Debug text formatters (UTF-16) ----
    [[nodiscard]] std::wstring FormatWorkspaceSummary() const;
    [[nodiscard]] std::wstring FormatBundle(uint32_t bundleId) const;
    [[nodiscard]] std::wstring FormatSerializedFile(uint32_t bundleId, uint32_t fileIndex) const;
    [[nodiscard]] std::wstring FormatExternalsFolder(uint32_t bundleId,
                                                     uint32_t fileIndex) const;
    [[nodiscard]] std::wstring FormatExternal(uint32_t bundleId, uint32_t fileIndex,
                                              uint32_t externalIndex) const;
    [[nodiscard]] std::wstring FormatExternalTreeLabel(uint32_t bundleId, uint32_t fileIndex,
                                                       uint32_t externalIndex) const;
    [[nodiscard]] std::wstring FormatTypesFolder(uint32_t bundleId, uint32_t fileIndex) const;
    [[nodiscard]] std::wstring FormatType(uint32_t bundleId, uint32_t fileIndex,
                                          uint32_t typeIndex) const;
    [[nodiscard]] std::wstring FormatTypeTree(uint32_t bundleId, uint32_t fileIndex,
                                              uint32_t typeIndex) const;
    [[nodiscard]] std::wstring FormatObjectsFolder(uint32_t bundleId, uint32_t fileIndex) const;
    [[nodiscard]] std::wstring FormatObject(uint32_t bundleId, uint32_t fileIndex,
                                            uint32_t objectIndex) const;
    [[nodiscard]] std::wstring FormatObjectFields(uint32_t bundleId, uint32_t fileIndex,
                                                  uint32_t objectIndex) const;
    [[nodiscard]] std::wstring FormatObjectHex(uint32_t bundleId, uint32_t fileIndex,
                                               uint32_t objectIndex,
                                               size_t maxBytes) const;
    [[nodiscard]] std::wstring FormatObjectTypeTree(uint32_t bundleId, uint32_t fileIndex,
                                                    uint32_t objectIndex) const;

    [[nodiscard]] uint32_t CountExternalRefsForFile(uint32_t bundleId,
                                                    uint32_t fileIndex) const noexcept;

private:
    [[nodiscard]] ua_context* ContextFor(uint32_t bundleId) const noexcept;

    std::vector<LoadedBundle*> bundles_;
    std::vector<ExternalRef> externals_;
    uint32_t nextBundleId_ = 1;
};

}  // namespace uagui
