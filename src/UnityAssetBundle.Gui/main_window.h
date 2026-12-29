#pragma once

#include "workspace.h"

#include <Windows.h>
#include <CommCtrl.h>

#include <cstdint>
#include <string>
#include <vector>

namespace uagui {

class MainWindow {
public:
    explicit MainWindow(std::vector<std::wstring> initialPaths);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    void Attach(HWND hwnd) noexcept { hwnd_ = hwnd; }
    bool Initialize();
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    [[nodiscard]] HACCEL GetAccelerator() const noexcept { return accelerator_; }
    [[nodiscard]] HWND GetHwnd() const noexcept { return hwnd_; }

private:
    enum class ItemKind {
        Workspace,
        Bundle,
        SerializedFilesFolder,
        SerializedFile,
        ExternalsFolder,
        External,
        TypesFolder,
        Type,
        ObjectsFolder,
        Object,
        UnresolvedFolder,
    };

    struct TreeItemData {
        ItemKind kind = ItemKind::Workspace;
        uint32_t bundleId = 0;
        uint32_t fileIndex = 0;
        uint32_t index = 0;
        HTREEITEM handle = nullptr;
        bool childrenLoaded = false;
    };

    bool CreateControls();
    void CreateFonts();
    void CreateMenuAndAccelerators();
    void LayoutControls();
    void RebuildTree(uint32_t targetBundleId, uint32_t targetFileIndex, bool selectTargetFile);

    uint32_t AddTreeItem(HTREEITEM parent, HTREEITEM insertAfter, const std::wstring& text,
                         const TreeItemData& data, bool hasChildren);
    void AddPlaceholder(HTREEITEM parent);
    void EnsureChildren(uint32_t itemIndex, HTREEITEM item);
    void PopulateChildren(const TreeItemData& data, HTREEITEM parent);
    void OnTreeExpanding(NMTREEVIEWW* notify);
    void OnTreeSelectionChanged(NMTREEVIEWW* notify);
    void ActivateSelectedItem();
    void UpdateInspector(const TreeItemData& data);
    void ShowActiveTabContent();
    void UpdateTitleAndStatus();

    void OpenBundlesDialog();
    void OpenBundlePaths(const std::vector<std::wstring>& paths);
    void CloseSelectedBundle();
    void CloseAllBundles();
    void ReloadAllBundles();
    void CollapseAll();
    bool JumpToSerializedFile(uint32_t bundleId, uint32_t fileIndex);
    void LocateTargetForExternal(uint32_t bundleId, uint32_t fileIndex, uint32_t externalIndex);
    void ShowAbout();

    [[nodiscard]] const TreeItemData* SelectedItemData() const;
    [[nodiscard]] std::wstring BuildUnresolvedDetails() const;
    [[nodiscard]] std::wstring UnresolvedTextForFile(uint32_t bundleId, uint32_t fileIndex) const;
    [[nodiscard]] uint32_t UnresolvedCountForBundle(uint32_t bundleId) const;
    [[nodiscard]] int Scale(int value) const noexcept;
    [[nodiscard]] HTREEITEM FindTreeItem(ItemKind kind, uint32_t bundleId, uint32_t fileIndex,
                                         uint32_t index) const;

    Workspace workspace_;

    HWND hwnd_ = nullptr;
    HWND hTree_ = nullptr;
    HWND hTabs_ = nullptr;
    HWND hEdit_ = nullptr;
    HWND hHexEdit_ = nullptr;
    HWND hStatus_ = nullptr;
    HWND hBtnOpen_ = nullptr;
    HWND hBtnReload_ = nullptr;
    HWND hBtnCollapse_ = nullptr;

    HFONT uiFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HMENU menu_ = nullptr;
    HACCEL accelerator_ = nullptr;

    std::vector<std::wstring> initialPaths_;
    bool initialOpenPosted_ = false;

    std::vector<TreeItemData> treeItems_;
    HTREEITEM rootItem_ = nullptr;

    RECT treeRect_{};
    RECT splitterRect_{};
    RECT tabsRect_{};
    bool draggingSplitter_ = false;
    int splitterWidth_ = 0;
    int dpi_ = 96;

    std::wstring detailsText_;
    std::wstring fieldsText_;
    std::wstring typeTreeText_;
    std::wstring hexText_;
};

}  // namespace uagui
