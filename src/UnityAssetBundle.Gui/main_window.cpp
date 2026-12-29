#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "main_window.h"

#include <CommDlg.h>
#include <Shellapi.h>
#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <sstream>
#include <utility>

namespace uagui {

namespace {

constexpr UINT kMsgOpenInitial = WM_APP + 1;

constexpr int kIdBtnOpen = 1001;
constexpr int kIdBtnReload = 1002;
constexpr int kIdBtnCollapse = 1003;
constexpr int kIdTree = 1101;
constexpr int kIdTabs = 1102;
constexpr int kIdEdit = 1103;
constexpr int kIdHexEdit = 1105;
constexpr int kIdStatus = 1104;
constexpr int kIdSearch = 1106;
constexpr int kIdList = 1107;

constexpr int kMenuFileOpen = 2001;
constexpr int kMenuFileCloseSelected = 2002;
constexpr int kMenuFileCloseAll = 2003;
constexpr int kMenuFileExit = 2004;
constexpr int kMenuViewReload = 2011;
constexpr int kMenuViewCollapse = 2012;
constexpr int kMenuHelpAbout = 2021;

constexpr WPARAM kEditTextLimit = 8u * 1024u * 1024u;
constexpr size_t kHexDumpLimit = 4096;

const wchar_t kHintFields[] = L"Select an Object in the content list or tree to view its decoded fields.";
const wchar_t kHintTypeTree[] = L"Select a Type or Object in the content list or tree to view its TypeTree.";
const wchar_t kHintHex[] = L"Select an Object in the tree to view its raw bytes.";

int MouseX(LPARAM lParam) noexcept {
    return static_cast<int>(static_cast<short>(LOWORD(lParam)));
}

int MouseY(LPARAM lParam) noexcept {
    return static_cast<int>(static_cast<short>(HIWORD(lParam)));
}

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

LPARAM TreeItemParam(HWND tree, HTREEITEM item) {
    if (tree == nullptr || item == nullptr) {
        return 0;
    }
    TVITEMW info = {};
    info.mask = TVIF_PARAM;
    info.hItem = item;
    if (TreeView_GetItem(tree, &info) == FALSE) {
        return 0;
    }
    return info.lParam;
}

}  // namespace

MainWindow::MainWindow(std::vector<std::wstring> initialPaths)
    : initialPaths_(std::move(initialPaths)) {}

MainWindow::~MainWindow() {
    if (accelerator_ != nullptr) {
        DestroyAcceleratorTable(accelerator_);
        accelerator_ = nullptr;
    }
    if (menu_ != nullptr) {
        DestroyMenu(menu_);
        menu_ = nullptr;
    }
    if (monoFont_ != nullptr) {
        DeleteObject(monoFont_);
        monoFont_ = nullptr;
    }
    if (uiFont_ != nullptr) {
        DeleteObject(uiFont_);
        uiFont_ = nullptr;
    }
}

int MainWindow::Scale(int value) const noexcept {
    return MulDiv(value, dpi_, 96);
}

void MainWindow::CreateFonts() {
    HDC screen = GetDC(nullptr);
    dpi_ = screen != nullptr ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen != nullptr) {
        ReleaseDC(nullptr, screen);
    }
    if (dpi_ < 96) {
        dpi_ = 96;
    }

    uiFont_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (uiFont_ == nullptr) {
        uiFont_ = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }
    monoFont_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    if (monoFont_ == nullptr) {
        monoFont_ = uiFont_;
    }
}

void MainWindow::CreateMenuAndAccelerators() {
    menu_ = CreateMenu();
    HMENU fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_STRING, kMenuFileOpen, L"&Open Bundles...\tCtrl+O");
    AppendMenuW(fileMenu, MF_STRING, kMenuFileCloseSelected, L"&Close Selected Bundle");
    AppendMenuW(fileMenu, MF_STRING, kMenuFileCloseAll, L"Close &All Bundles");
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(fileMenu, MF_STRING, kMenuFileExit, L"E&xit");

    HMENU viewMenu = CreatePopupMenu();
    AppendMenuW(viewMenu, MF_STRING, kMenuViewReload, L"&Reload All Bundles\tF5");
    AppendMenuW(viewMenu, MF_STRING, kMenuViewCollapse, L"C&ollapse All");

    HMENU helpMenu = CreatePopupMenu();
    AppendMenuW(helpMenu, MF_STRING, kMenuHelpAbout, L"&About UnityAssetBundle Viewer");

    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu), L"&File");
    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(viewMenu), L"&View");
    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(helpMenu), L"&Help");
    SetMenu(hwnd_, menu_);

    ACCEL entries[2] = {};
    entries[0].fVirt = FVIRTKEY | FCONTROL;
    entries[0].key = 'O';
    entries[0].cmd = kMenuFileOpen;
    entries[1].fVirt = FVIRTKEY;
    entries[1].key = VK_F5;
    entries[1].cmd = kMenuViewReload;
    accelerator_ = CreateAcceleratorTableW(entries, 2);
}

bool MainWindow::CreateControls() {
    HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd_, GWLP_HINSTANCE));

    hBtnOpen_ = CreateWindowExW(0, L"BUTTON", L"Open Bundles...",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                                hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnOpen)),
                                instance, nullptr);
    hBtnReload_ = CreateWindowExW(0, L"BUTTON", L"Reload All",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                                  hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnReload)),
                                  instance, nullptr);
    hBtnCollapse_ = CreateWindowExW(0, L"BUTTON", L"Collapse All",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                                    hwnd_,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnCollapse)),
                                    instance, nullptr);

    hTree_ = CreateWindowExW(
        0, WC_TREEVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS |
            TVS_SHOWSELALWAYS | TVS_DISABLEDRAGDROP,
        0, 0, 0, 0, hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTree)), instance, nullptr);
    if (hTree_ != nullptr) {
        TreeView_SetExtendedStyle(hTree_, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    }

    hTabs_ = CreateWindowExW(0, WC_TABCONTROLW, L"",
                             WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_TABS, 0, 0, 0, 0, hwnd_,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTabs)), instance,
                             nullptr);
    if (hTabs_ != nullptr) {
        const wchar_t* labels[4] = {L"Details", L"Fields", L"TypeTree", L"Hex"};
        for (int i = 0; i < 4; ++i) {
            TCITEMW item = {};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<wchar_t*>(labels[i]);
            TabCtrl_InsertItem(hTabs_, i, &item);
        }
        TabCtrl_SetCurSel(hTabs_, 0);
    }

    hEdit_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
            ES_NOHIDESEL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEdit)), instance,
        nullptr);
    if (hEdit_ != nullptr) {
        SendMessageW(hEdit_, EM_SETLIMITTEXT, kEditTextLimit, 0);
        SendMessageW(hEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
    }

    // Hex keeps long lines on one row with horizontal scrolling; the other
    // tabs word-wrap so long paths and fields stay inside the pane.
    hHexEdit_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
            ES_AUTOHSCROLL | ES_NOHIDESEL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdHexEdit)), instance,
        nullptr);
    if (hHexEdit_ != nullptr) {
        SendMessageW(hHexEdit_, EM_SETLIMITTEXT, kEditTextLimit, 0);
        SendMessageW(hHexEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
    }

    hSearch_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSearch)),
        instance, nullptr);

    hList_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA |
            LVS_SHOWSELALWAYS | LVS_SINGLESEL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdList)),
        instance, nullptr);
    if (hList_ != nullptr) {
        ListView_SetExtendedListViewStyle(hList_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                                   LVS_EX_GRIDLINES | LVS_EX_LABELTIP);
        const wchar_t* headers[] = {L"Name", L"Type", L"Identity", L"State"};
        const int widths[] = {260, 140, 150, 180};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNW column = {};
            column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            column.pszText = const_cast<wchar_t*>(headers[i]);
            column.cx = Scale(widths[i]);
            column.iSubItem = i;
            ListView_InsertColumn(hList_, i, &column);
        }
    }

    hStatus_ = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0,
                               0, 0, 0, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStatus)), instance,
                               nullptr);

    if (hBtnOpen_ == nullptr || hBtnReload_ == nullptr || hBtnCollapse_ == nullptr ||
        hTree_ == nullptr || hTabs_ == nullptr || hEdit_ == nullptr || hHexEdit_ == nullptr ||
        hSearch_ == nullptr || hList_ == nullptr || hStatus_ == nullptr) {
        return false;
    }

    HWND uiControls[] = {hBtnOpen_, hBtnReload_, hBtnCollapse_, hTree_, hTabs_, hSearch_, hList_, hStatus_};
    for (HWND control : uiControls) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    }
    SendMessageW(hSearch_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Filter current view..."));
    const WPARAM monoFont = reinterpret_cast<WPARAM>(monoFont_ != nullptr ? monoFont_ : uiFont_);
    SendMessageW(hSearch_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    SendMessageW(hEdit_, WM_SETFONT, monoFont, TRUE);
    SendMessageW(hHexEdit_, WM_SETFONT, monoFont, TRUE);
    DragAcceptFiles(hwnd_, TRUE);
    return true;
}

bool MainWindow::Initialize() {
    CreateFonts();
    CreateMenuAndAccelerators();
    if (!CreateControls()) {
        return false;
    }
    splitterWidth_ = Scale(245);
    LayoutControls();

    detailsText_ =
        L"UnityAssetBundle Viewer\n\n"
        L"Open one or more .unity3d AssetBundles (Ctrl+O, drag-and-drop, or command line).\n"
        L"Each bundle is expanded into SerializedFiles -> Externals / Types / Objects.\n"
        L"Externals that reference a loaded CAB are resolved; unresolved externals can be\n"
        L"located with a double-click. Select an Object to inspect Fields / TypeTree / Hex.\n";
    fieldsText_ = kHintFields;
    typeTreeText_ = kHintTypeTree;
    hexText_ = kHintHex;
    ShowActiveTabContent();
    UpdateTitleAndStatus();

    if (!initialPaths_.empty() && !initialOpenPosted_) {
        initialOpenPosted_ = true;
        PostMessageW(hwnd_, kMsgOpenInitial, 0, 0);
    }
    return true;
}

void MainWindow::LayoutControls() {
    if (hwnd_ == nullptr) {
        return;
    }
    RECT client = {};
    GetClientRect(hwnd_, &client);
    if (hStatus_ != nullptr) {
        SendMessageW(hStatus_, WM_SIZE, 0, 0);
    }
    RECT statusRect = {};
    int statusHeight = 0;
    if (hStatus_ != nullptr && GetWindowRect(hStatus_, &statusRect)) {
        statusHeight = statusRect.bottom - statusRect.top;
    }

    const int margin = Scale(6);
    const int toolbarHeight = Scale(34);
    const int top = toolbarHeight + Scale(2);
    const int bottom = std::max(top, static_cast<int>(client.bottom) - statusHeight - margin);
    const int splitter = Scale(6);
    const int minTree = Scale(190);
    const int minCenter = Scale(280);
    const int minInspector = Scale(300);

    int bx = margin;
    const int by = Scale(4);
    const int bh = Scale(26);
    MoveWindow(hBtnOpen_, bx, by, Scale(126), bh, TRUE);
    bx += Scale(132);
    MoveWindow(hBtnReload_, bx, by, Scale(104), bh, TRUE);
    bx += Scale(110);
    MoveWindow(hBtnCollapse_, bx, by, Scale(114), bh, TRUE);

    const int available = std::max(0, static_cast<int>(client.right) - margin * 2 - splitter * 2);
    const int maxTree = std::max(minTree, available - minCenter - minInspector);
    splitterWidth_ = std::max(minTree, std::min(splitterWidth_ == 0 ? Scale(245) : splitterWidth_, maxTree));
    const int maxInspector = std::max(minInspector, available - splitterWidth_ - minCenter);
    inspectorWidth_ = std::max(minInspector, std::min(inspectorWidth_, maxInspector));

    treeRect_ = {margin, top, margin + splitterWidth_, bottom};
    leftSplitterRect_ = {treeRect_.right, top, treeRect_.right + splitter, bottom};
    listRect_ = {leftSplitterRect_.right, top,
                 std::max(static_cast<int>(leftSplitterRect_.right), static_cast<int>(client.right) - margin - inspectorWidth_ - splitter),
                 bottom};
    rightSplitterRect_ = {listRect_.right, top, listRect_.right + splitter, bottom};
    splitterRect_ = leftSplitterRect_;
    tabsRect_ = {rightSplitterRect_.right, top,
                 std::max(static_cast<int>(rightSplitterRect_.right), static_cast<int>(client.right) - margin), bottom};

    MoveWindow(hTree_, treeRect_.left, treeRect_.top,
               treeRect_.right - treeRect_.left, std::max(0L, treeRect_.bottom - treeRect_.top), TRUE);
    MoveWindow(hSearch_, listRect_.left, listRect_.top,
               listRect_.right - listRect_.left, Scale(28), TRUE);
    MoveWindow(hList_, listRect_.left, listRect_.top + Scale(32),
               listRect_.right - listRect_.left,
               std::max(0L, listRect_.bottom - listRect_.top - Scale(32)), TRUE);
    MoveWindow(hTabs_, tabsRect_.left, tabsRect_.top,
               tabsRect_.right - tabsRect_.left, tabsRect_.bottom - tabsRect_.top, TRUE);

    if (hTabs_ != nullptr && hEdit_ != nullptr && hHexEdit_ != nullptr) {
        RECT editRect = {0, 0, tabsRect_.right - tabsRect_.left, tabsRect_.bottom - tabsRect_.top};
        TabCtrl_AdjustRect(hTabs_, FALSE, &editRect);
        const int editX = tabsRect_.left + editRect.left;
        const int editY = tabsRect_.top + editRect.top;
        const int editW = std::max(0L, editRect.right - editRect.left);
        const int editH = std::max(0L, editRect.bottom - editRect.top);
        MoveWindow(hEdit_, editX, editY, editW, editH, TRUE);
        MoveWindow(hHexEdit_, editX, editY, editW, editH, TRUE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::AddPlaceholder(HTREEITEM parent) {
    TVINSERTSTRUCTW tvi = {};
    wchar_t emptyText[] = L"";
    tvi.hParent = parent;
    tvi.hInsertAfter = TVI_LAST;
    tvi.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
    tvi.item.pszText = emptyText;
    tvi.item.lParam = 0;
    tvi.item.cChildren = 0;
    TreeView_InsertItem(hTree_, &tvi);
}

uint32_t MainWindow::AddTreeItem(HTREEITEM parent, HTREEITEM insertAfter, const std::wstring& text,
                                 const TreeItemData& data, bool hasChildren) {
    TreeItemData stored = data;
    stored.handle = nullptr;
    stored.childrenLoaded = false;
    treeItems_.push_back(stored);
    const uint32_t index = static_cast<uint32_t>(treeItems_.size() - 1);

    std::wstring label = text;
    TVINSERTSTRUCTW tvi = {};
    tvi.hParent = parent;
    tvi.hInsertAfter = insertAfter;
    tvi.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
    tvi.item.pszText = label.data();
    tvi.item.cchTextMax = static_cast<int>(label.size());
    tvi.item.lParam = static_cast<LPARAM>(index + 1);
    tvi.item.cChildren = hasChildren ? 1 : 0;

    const HTREEITEM handle = TreeView_InsertItem(hTree_, &tvi);
    if (handle == nullptr) {
        treeItems_.pop_back();
        return UINT32_MAX;
    }
    treeItems_[index].handle = handle;
    if (hasChildren) {
        AddPlaceholder(handle);
    }
    return index;
}

uint32_t MainWindow::UnresolvedCountForBundle(uint32_t bundleId) const {
    uint32_t count = 0;
    for (const ExternalRef& ref : workspace_.GetExternals()) {
        if (ref.bundleId == bundleId && !ref.resolved) {
            ++count;
        }
    }
    return count;
}

std::wstring MainWindow::UnresolvedTextForFile(uint32_t bundleId, uint32_t fileIndex) const {
    uint32_t count = 0;
    for (const ExternalRef& ref : workspace_.GetExternals()) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex && !ref.resolved) {
            ++count;
        }
    }
    return std::to_wstring(count);
}

void MainWindow::PopulateChildren(const TreeItemData& data, HTREEITEM parent) {
    const std::vector<LoadedBundle*>& bundles = workspace_.GetBundles();

    switch (data.kind) {
        case ItemKind::Workspace: {
            for (const LoadedBundle* bundle : bundles) {
                TreeItemData item;
                item.kind = ItemKind::Bundle;
                item.bundleId = bundle->id;
                std::wostringstream label;
                label << BaseName(bundle->path) << L"  (SF=" << bundle->serializedFileCount
                      << L", objects=" << bundle->objectCount << L", ext=" << bundle->externalCount
                      << L", unresolved=" << UnresolvedCountForBundle(bundle->id) << L")";
                AddTreeItem(parent, TVI_LAST, label.str(), item, true);
            }
            const uint32_t unresolved = workspace_.UnresolvedExternalCount();
            if (unresolved > 0) {
                TreeItemData item;
                item.kind = ItemKind::UnresolvedFolder;
                std::wostringstream label;
                label << L"Unresolved Externals (" << unresolved << L")";
                AddTreeItem(parent, TVI_LAST, label.str(), item, true);
            }
            break;
        }
        case ItemKind::Bundle: {
            const LoadedBundle* bundle = workspace_.FindBundle(data.bundleId);
            if (bundle == nullptr) {
                break;
            }
            TreeItemData item;
            item.kind = ItemKind::SerializedFilesFolder;
            item.bundleId = bundle->id;
            std::wostringstream label;
            label << L"SerializedFiles (" << bundle->serializedFileCount << L")";
            AddTreeItem(parent, TVI_LAST, label.str(), item, bundle->serializedFileCount > 0);
            break;
        }
        case ItemKind::SerializedFilesFolder: {
            const LoadedBundle* bundle = workspace_.FindBundle(data.bundleId);
            if (bundle == nullptr) {
                break;
            }
            for (uint32_t fileIndex = 0; fileIndex < bundle->serializedFileCount; ++fileIndex) {
                ua_serialized_file_info info = {};
                if (ua_bundle_get_serialized_file(bundle->context, fileIndex, &info) != UA_STATUS_OK) {
                    continue;
                }
                TreeItemData item;
                item.kind = ItemKind::SerializedFile;
                item.bundleId = bundle->id;
                item.fileIndex = fileIndex;
                std::wostringstream label;
                label << L"[" << fileIndex << L"] " << Utf8ToWide(info.node_path)
                      << L"  (types=" << info.type_count << L", objects=" << info.object_count
                      << L", externals=" << info.external_count
                      << L", unresolved=" << UnresolvedTextForFile(bundle->id, fileIndex) << L")";
                AddTreeItem(parent, TVI_LAST, label.str(), item, true);
            }
            break;
        }
        case ItemKind::SerializedFile: {
            ua_context* context = workspace_.FindBundle(data.bundleId) != nullptr
                                      ? workspace_.FindBundle(data.bundleId)->context
                                      : nullptr;
            if (context == nullptr) {
                break;
            }
            ua_serialized_file_info info = {};
            if (ua_bundle_get_serialized_file(context, data.fileIndex, &info) != UA_STATUS_OK) {
                break;
            }
            TreeItemData item;
            item.bundleId = data.bundleId;
            item.fileIndex = data.fileIndex;

            item.kind = ItemKind::ExternalsFolder;
            item.index = 0;
            AddTreeItem(parent, TVI_LAST, L"Externals (" + std::to_wstring(info.external_count) + L")",
                        item, info.external_count > 0);

            item.kind = ItemKind::TypesFolder;
            item.index = 0;
            AddTreeItem(parent, TVI_LAST, L"Types (" + std::to_wstring(info.type_count) + L")", item,
                        info.type_count > 0);

            item.kind = ItemKind::ObjectsFolder;
            item.index = 0;
            uint32_t unresolved = 0;
            for (const ExternalRef& ref : workspace_.GetExternals()) {
                if (ref.bundleId == data.bundleId && ref.fileIndex == data.fileIndex && !ref.resolved) {
                    ++unresolved;
                }
            }
            std::wstring objectsLabel = L"Objects (" + std::to_wstring(info.object_count) + L")";
            if (unresolved != 0) {
                objectsLabel += L"  [! " + std::to_wstring(unresolved) +
                                L" dependencies not loaded]";
            }
            AddTreeItem(parent, TVI_LAST, objectsLabel, item, info.object_count > 0);
            break;
        }
        case ItemKind::ExternalsFolder: {
            const LoadedBundle* bundle = workspace_.FindBundle(data.bundleId);
            if (bundle == nullptr) {
                break;
            }
            ua_serialized_file_info info = {};
            if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) != UA_STATUS_OK) {
                break;
            }
            for (uint32_t i = 0; i < info.external_count; ++i) {
                TreeItemData item;
                item.kind = ItemKind::External;
                item.bundleId = data.bundleId;
                item.fileIndex = data.fileIndex;
                item.index = i;
                AddTreeItem(parent, TVI_LAST,
                            workspace_.FormatExternalTreeLabel(data.bundleId, data.fileIndex, i), item,
                            false);
            }
            break;
        }
        case ItemKind::TypesFolder: {
            const LoadedBundle* bundle = workspace_.FindBundle(data.bundleId);
            if (bundle == nullptr) {
                break;
            }
            ua_serialized_file_info info = {};
            if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) != UA_STATUS_OK) {
                break;
            }
            for (uint32_t i = 0; i < info.type_count; ++i) {
                ua_type_info type = {};
                if (ua_serialized_file_get_type(bundle->context, data.fileIndex, i, &type) !=
                    UA_STATUS_OK) {
                    continue;
                }
                TreeItemData item;
                item.kind = ItemKind::Type;
                item.bundleId = data.bundleId;
                item.fileIndex = data.fileIndex;
                item.index = i;
                std::wostringstream label;
                label << L"[" << i << L"] " << Utf8ToWide(type.class_name)
                      << L"  (classID=" << type.class_id << L", nodes=" << type.node_count
                      << L", stripped=" << type.is_stripped << L")";
                AddTreeItem(parent, TVI_LAST, label.str(), item, false);
            }
            break;
        }
        case ItemKind::ObjectsFolder: {
            const LoadedBundle* bundle = workspace_.FindBundle(data.bundleId);
            if (bundle == nullptr) {
                break;
            }
            ua_serialized_file_info info = {};
            if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) != UA_STATUS_OK) {
                break;
            }
            for (uint32_t i = 0; i < info.object_count; ++i) {
                ua_object_info object = {};
                if (ua_serialized_file_get_object(bundle->context, data.fileIndex, i, &object) !=
                    UA_STATUS_OK) {
                    continue;
                }
                TreeItemData item;
                item.kind = ItemKind::Object;
                item.bundleId = data.bundleId;
                item.fileIndex = data.fileIndex;
                item.index = i;
                std::wostringstream label;
                label << L"[" << i << L"] pathID=" << object.path_id << L" "
                      << Utf8ToWide(object.class_name) << L"  (" << object.byte_size
                      << L" bytes, decoded=" << (object.decoded != 0 ? L"yes" : L"no") << L")";
                AddTreeItem(parent, TVI_LAST, label.str(), item, false);
            }
            break;
        }
        case ItemKind::UnresolvedFolder: {
            for (const ExternalRef& ref : workspace_.GetExternals()) {
                if (ref.resolved) {
                    continue;
                }
                const LoadedBundle* owner = workspace_.FindBundle(ref.bundleId);
                TreeItemData item;
                item.kind = ItemKind::External;
                item.bundleId = ref.bundleId;
                item.fileIndex = ref.fileIndex;
                item.index = ref.externalIndex;
                std::wostringstream label;
                label << (owner != nullptr ? BaseName(owner->path) : L"<bundle>") << L" / SF["
                      << ref.fileIndex << L"] / [FileID " << (ref.externalIndex + 1) << L"] "
                      << Utf8ToWide(ref.path.c_str()) << L"  -> NOT LOADED";
                AddTreeItem(parent, TVI_LAST, label.str(), item, false);
            }
            break;
        }
        case ItemKind::External:
        case ItemKind::Type:
        case ItemKind::Object:
            break;
    }
}

void MainWindow::EnsureChildren(uint32_t itemIndex, HTREEITEM item) {
    if (itemIndex >= treeItems_.size() || treeItems_[itemIndex].childrenLoaded) {
        return;
    }
    const TreeItemData data = treeItems_[itemIndex];
    const HTREEITEM firstChild = TreeView_GetChild(hTree_, item);
    if (firstChild != nullptr && TreeItemParam(hTree_, firstChild) == 0) {
        TreeView_DeleteItem(hTree_, firstChild);
    }
    treeItems_[itemIndex].childrenLoaded = true;
    PopulateChildren(data, item);
}

void MainWindow::OnTreeExpanding(NMTREEVIEWW* notify) {
    if (notify == nullptr || notify->action != TVE_EXPAND || notify->itemNew.hItem == nullptr) {
        return;
    }
    const LPARAM lParam = TreeItemParam(hTree_, notify->itemNew.hItem);
    if (lParam > 0) {
        EnsureChildren(static_cast<uint32_t>(lParam - 1), notify->itemNew.hItem);
    }
}

void MainWindow::OnTreeSelectionChanged(NMTREEVIEWW* notify) {
    if (notify == nullptr || notify->itemNew.hItem == nullptr) {
        return;
    }
    const LPARAM lParam = TreeItemParam(hTree_, notify->itemNew.hItem);
    if (lParam <= 0) {
        return;
    }
    const uint32_t index = static_cast<uint32_t>(lParam - 1);
    if (index < treeItems_.size()) {
        SaveActiveViewState();
        UpdateInspector(treeItems_[index]);
        RefreshContentView(treeItems_[index]);
    }
}

HTREEITEM MainWindow::FindTreeItem(ItemKind kind, uint32_t bundleId, uint32_t fileIndex,
                                   uint32_t index) const {
    for (const TreeItemData& item : treeItems_) {
        if (item.handle != nullptr && item.kind == kind && item.bundleId == bundleId &&
            item.fileIndex == fileIndex && item.index == index) {
            return item.handle;
        }
    }
    return nullptr;
}

void MainWindow::RebuildTree(uint32_t targetBundleId, uint32_t targetFileIndex,
                             bool selectTargetFile) {
    SendMessageW(hTree_, WM_SETREDRAW, FALSE, 0);
    TreeView_DeleteAllItems(hTree_);
    treeItems_.clear();
    treeItems_.reserve(256);
    rootItem_ = nullptr;

    TreeItemData rootData;
    rootData.kind = ItemKind::Workspace;
    const uint32_t rootIndex =
        AddTreeItem(TVI_ROOT, TVI_LAST, L"Workspace", rootData, true);
    if (rootIndex != UINT32_MAX) {
        rootItem_ = treeItems_[rootIndex].handle;
        EnsureChildren(rootIndex, rootItem_);
        TreeView_Expand(hTree_, rootItem_, TVE_EXPAND);
    }

    SendMessageW(hTree_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hTree_, nullptr, TRUE);

    HTREEITEM target = nullptr;
    if (targetBundleId != 0) {
        const HTREEITEM hBundle = FindTreeItem(ItemKind::Bundle, targetBundleId, 0, 0);
        if (hBundle != nullptr) {
            target = hBundle;
            if (selectTargetFile) {
                TreeView_Expand(hTree_, hBundle, TVE_EXPAND);
                const HTREEITEM hFolder =
                    FindTreeItem(ItemKind::SerializedFilesFolder, targetBundleId, 0, 0);
                if (hFolder != nullptr) {
                    TreeView_Expand(hTree_, hFolder, TVE_EXPAND);
                    const HTREEITEM hSf =
                        FindTreeItem(ItemKind::SerializedFile, targetBundleId, targetFileIndex, 0);
                    if (hSf != nullptr) {
                        target = hSf;
                    } else {
                        target = hFolder;
                    }
                }
            }
        }
    }
    if (target == nullptr) {
        target = rootItem_;
    }
    if (target != nullptr) {
        TreeView_SelectItem(hTree_, target);
        TreeView_EnsureVisible(hTree_, target);
    }
    UpdateTitleAndStatus();
}

void MainWindow::ShowActiveTabContent() {
    int selection = 0;
    if (hTabs_ != nullptr) {
        selection = TabCtrl_GetCurSel(hTabs_);
    }
    const bool showHex = selection == 3;
    const std::wstring* text = &detailsText_;
    if (selection == 1) {
        text = &fieldsText_;
    } else if (selection == 2) {
        text = &typeTreeText_;
    } else if (showHex) {
        text = &hexText_;
    }

    if (hEdit_ != nullptr) {
        ShowWindow(hEdit_, showHex ? SW_HIDE : SW_SHOW);
    }
    if (hHexEdit_ != nullptr) {
        ShowWindow(hHexEdit_, showHex ? SW_SHOW : SW_HIDE);
    }
    HWND target = (showHex && hHexEdit_ != nullptr) ? hHexEdit_ : hEdit_;
    if (target != nullptr) {
        SetWindowTextW(target, text != nullptr ? text->c_str() : L"");
        SendMessageW(target, EM_SETSEL, 0, 0);
        SendMessageW(target, EM_SCROLLCARET, 0, 0);
    }
}

uint64_t MainWindow::MakeViewKey(const TreeItemData& data) const noexcept {
    uint64_t value = static_cast<uint64_t>(data.kind) + 1;
    value = (value * 0x9E3779B185EBCA87ull) ^ data.bundleId;
    value = (value * 0xC2B2AE3D27D4EB4Full) ^ data.fileIndex;
    return value;
}

uint64_t MainWindow::MakeRowIdentity(const ListRow& row) const noexcept {
    uint64_t value = static_cast<uint64_t>(row.kind) + 0x9E3779B97F4A7C15ull;
    value ^= static_cast<uint64_t>(row.bundleId) + (value << 6) + (value >> 2);
    value ^= static_cast<uint64_t>(row.fileIndex) + (value << 6) + (value >> 2);
    value ^= static_cast<uint64_t>(row.index) + (value << 6) + (value >> 2);
    return value;
}

void MainWindow::SaveActiveViewState() {
    if (activeViewKey_ == 0 || hList_ == nullptr) {
        return;
    }
    ViewState& state = viewStates_[activeViewKey_];
    state.topIndex = std::max(0, ListView_GetTopIndex(hList_));
    const int selected = ListView_GetNextItem(hList_, -1, LVNI_SELECTED);
    if (selected >= 0 && static_cast<size_t>(selected) < visibleRows_.size()) {
        state.selectedIdentity = MakeRowIdentity(contentRows_[visibleRows_[selected]]);
    }
    if (hSearch_ != nullptr) {
        const int length = GetWindowTextLengthW(hSearch_);
        std::wstring filter(static_cast<size_t>(std::max(0, length)) + 1, L' ');
        if (length > 0) {
            GetWindowTextW(hSearch_, filter.data(), length + 1);
        }
        filter.resize(static_cast<size_t>(std::max(0, length)));
        state.filter = std::move(filter);
    }
}

void MainWindow::BuildContentRows(const TreeItemData& data) {
    contentRows_.clear();
    activeViewKey_ = MakeViewKey(data);
    const LoadedBundle* bundle = data.bundleId != 0 ? workspace_.FindBundle(data.bundleId) : nullptr;
    auto add = [this](ItemKind kind, uint32_t bundleId, uint32_t fileIndex, uint32_t index,
                      std::wstring name, std::wstring type, std::wstring identity,
                      std::wstring state, int64_t sortValue = 0) {
        ListRow row;
        row.kind = kind;
        row.bundleId = bundleId;
        row.fileIndex = fileIndex;
        row.index = index;
        row.name = std::move(name);
        row.type = std::move(type);
        row.identity = std::move(identity);
        row.state = std::move(state);
        row.sortValue = sortValue;
        contentRows_.push_back(std::move(row));
    };

    switch (data.kind) {
        case ItemKind::Workspace:
            for (const LoadedBundle* item : workspace_.GetBundles()) {
                add(ItemKind::Bundle, item->id, 0, 0, BaseName(item->path), L"AssetBundle",
                    std::to_wstring(item->id), std::to_wstring(item->serializedFileCount) + L" SerializedFiles",
                    item->objectCount);
            }
            break;
        case ItemKind::Bundle:
        case ItemKind::SerializedFilesFolder:
            if (bundle != nullptr) {
                for (uint32_t i = 0; i < bundle->serializedFileCount; ++i) {
                    ua_serialized_file_info info = {};
                    if (ua_bundle_get_serialized_file(bundle->context, i, &info) != UA_STATUS_OK) continue;
                    add(ItemKind::SerializedFile, data.bundleId, i, 0,
                        Utf8ToWide(info.node_path), L"SerializedFile", L"SF[" + std::to_wstring(i) + L"]",
                        std::to_wstring(info.object_count) + L" objects", info.object_count);
                }
            }
            break;
        case ItemKind::SerializedFile:
            if (bundle != nullptr) {
                ua_serialized_file_info info = {};
                if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) == UA_STATUS_OK) {
                    add(ItemKind::ExternalsFolder, data.bundleId, data.fileIndex, 0, L"Externals",
                        L"Folder", std::to_wstring(info.external_count), L"Dependencies", info.external_count);
                    add(ItemKind::TypesFolder, data.bundleId, data.fileIndex, 0, L"Types",
                        L"Folder", std::to_wstring(info.type_count), L"Type definitions", info.type_count);
                    add(ItemKind::ObjectsFolder, data.bundleId, data.fileIndex, 0, L"Objects",
                        L"Folder", std::to_wstring(info.object_count), L"Serialized objects", info.object_count);
                }
            }
            break;
        case ItemKind::ExternalsFolder:
            if (bundle != nullptr) {
                ua_serialized_file_info info = {};
                if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) == UA_STATUS_OK) {
                    for (uint32_t i = 0; i < info.external_count; ++i) {
                        ua_external_info external = {};
                        if (ua_serialized_file_get_external(bundle->context, data.fileIndex, i, &external) != UA_STATUS_OK) continue;
                        const ExternalRef* ref = workspace_.FindExternal(data.bundleId, data.fileIndex, i);
                        const bool resolved = ref != nullptr && ref->resolved;
                        add(ItemKind::External, data.bundleId, data.fileIndex, i,
                            Utf8ToWide(external.path), L"External", L"FileID " + std::to_wstring(external.file_id),
                            resolved ? L"RESOLVED" : L"NOT LOADED", i);
                    }
                }
            }
            break;
        case ItemKind::TypesFolder:
            if (bundle != nullptr) {
                ua_serialized_file_info info = {};
                if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) == UA_STATUS_OK) {
                    for (uint32_t i = 0; i < info.type_count; ++i) {
                        ua_type_info type = {};
                        if (ua_serialized_file_get_type(bundle->context, data.fileIndex, i, &type) != UA_STATUS_OK) continue;
                        add(ItemKind::Type, data.bundleId, data.fileIndex, i,
                            Utf8ToWide(type.class_name), L"Type", L"Type[" + std::to_wstring(i) + L"]",
                            std::to_wstring(type.node_count) + L" TypeTree nodes", static_cast<int64_t>(type.class_id));
                    }
                }
            }
            break;
        case ItemKind::ObjectsFolder:
            if (bundle != nullptr) {
                ua_serialized_file_info info = {};
                if (ua_bundle_get_serialized_file(bundle->context, data.fileIndex, &info) == UA_STATUS_OK) {
                    uint32_t unresolved = 0;
                    for (const ExternalRef& external : workspace_.GetExternals()) {
                        if (external.bundleId == data.bundleId && external.fileIndex == data.fileIndex &&
                            !external.resolved) ++unresolved;
                    }
                    const std::wstring dependencyState = unresolved != 0
                        ? L"[!] " + std::to_wstring(unresolved) + L" unresolved externals | "
                        : L"";
                    for (uint32_t i = 0; i < info.object_count; ++i) {
                        ua_object_info object = {};
                        if (ua_serialized_file_get_object(bundle->context, data.fileIndex, i, &object) != UA_STATUS_OK) continue;
                        add(ItemKind::Object, data.bundleId, data.fileIndex, i,
                            Utf8ToWide(object.class_name), L"Object",
                            L"pathID " + std::to_wstring(object.path_id),
                            dependencyState + std::to_wstring(object.byte_size) + L" bytes" +
                                (object.decoded ? L" | decoded" : L" | raw"),
                            static_cast<int64_t>(object.path_id));
                    }
                }
            }
            break;
        case ItemKind::UnresolvedFolder:
            for (const ExternalRef& ref : workspace_.GetExternals()) {
                if (ref.resolved) continue;
                const LoadedBundle* owner = workspace_.FindBundle(ref.bundleId);
                add(ItemKind::External, ref.bundleId, ref.fileIndex, ref.externalIndex,
                    Utf8ToWide(ref.path.c_str()), L"External",
                    L"FileID " + std::to_wstring(ref.externalIndex + 1),
                    owner != nullptr ? BaseName(owner->path) + L" | NOT LOADED" : L"NOT LOADED",
                    ref.externalIndex);
            }
            break;
        default:
            break;
    }
}

void MainWindow::ApplyContentFilter(bool restoreSelection) {
    if (hList_ == nullptr) return;
    ViewState& state = viewStates_[activeViewKey_];
    if (hSearch_ != nullptr) {
        const int length = GetWindowTextLengthW(hSearch_);
        std::wstring filter(static_cast<size_t>(std::max(0, length)) + 1, L' ');
        if (length > 0) GetWindowTextW(hSearch_, filter.data(), length + 1);
        filter.resize(static_cast<size_t>(std::max(0, length)));
        state.filter = std::move(filter);
    }
    auto contains = [](const std::wstring& value, const std::wstring& needle) {
        if (needle.empty()) return true;
        return std::search(value.begin(), value.end(), needle.begin(), needle.end(),
            [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); }) != value.end();
    };
    visibleRows_.clear();
    visibleRows_.reserve(contentRows_.size());
    for (uint32_t i = 0; i < contentRows_.size(); ++i) {
        const ListRow& row = contentRows_[i];
        if (contains(row.name, state.filter) || contains(row.type, state.filter) ||
            contains(row.identity, state.filter) || contains(row.state, state.filter)) {
            visibleRows_.push_back(i);
        }
    }
    const int column = state.sortColumn;
    std::stable_sort(visibleRows_.begin(), visibleRows_.end(), [&](uint32_t left, uint32_t right) {
        const ListRow& a = contentRows_[left];
        const ListRow& b = contentRows_[right];
        int compare = 0;
        if (column == 0) compare = CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE) - CSTR_EQUAL;
        else if (column == 1) compare = CompareStringOrdinal(a.type.c_str(), -1, b.type.c_str(), -1, TRUE) - CSTR_EQUAL;
        else if (column == 2) compare = CompareStringOrdinal(a.identity.c_str(), -1, b.identity.c_str(), -1, TRUE) - CSTR_EQUAL;
        else compare = CompareStringOrdinal(a.state.c_str(), -1, b.state.c_str(), -1, TRUE) - CSTR_EQUAL;
        if (compare == 0) compare = a.sortValue < b.sortValue ? -1 : (a.sortValue > b.sortValue ? 1 : 0);
        return state.ascending ? compare < 0 : compare > 0;
    });
    synchronizingListSelection_ = true;
    ListView_SetItemState(hList_, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemCountEx(hList_, static_cast<int>(visibleRows_.size()),
                            LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
    if (restoreSelection) {
        for (int i = 0; i < static_cast<int>(visibleRows_.size()); ++i) {
            if (MakeRowIdentity(contentRows_[visibleRows_[i]]) == state.selectedIdentity &&
                state.selectedIdentity != 0) {
                ListView_SetItemState(hList_, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                break;
            }
        }
        if (!visibleRows_.empty()) {
            ListView_EnsureVisible(hList_, std::min(state.topIndex, static_cast<int>(visibleRows_.size()) - 1), FALSE);
        }
    }
    synchronizingListSelection_ = false;
    InvalidateRect(hList_, nullptr, FALSE);
}

void MainWindow::RefreshContentView(const TreeItemData& data) {
    const bool isContainer = data.kind == ItemKind::Workspace || data.kind == ItemKind::Bundle ||
        data.kind == ItemKind::SerializedFilesFolder || data.kind == ItemKind::SerializedFile ||
        data.kind == ItemKind::ExternalsFolder || data.kind == ItemKind::TypesFolder ||
        data.kind == ItemKind::ObjectsFolder || data.kind == ItemKind::UnresolvedFolder;
    if (isContainer) {
        BuildContentRows(data);
        const ViewState& state = viewStates_[activeViewKey_];
        if (hSearch_ != nullptr) SetWindowTextW(hSearch_, state.filter.c_str());
        ApplyContentFilter(true);
        return;
    }

    for (uint32_t rowIndex = 0; rowIndex < contentRows_.size(); ++rowIndex) {
        const ListRow& row = contentRows_[rowIndex];
        if (row.kind != data.kind || row.bundleId != data.bundleId ||
            row.fileIndex != data.fileIndex || row.index != data.index) {
            continue;
        }
        viewStates_[activeViewKey_].selectedIdentity = MakeRowIdentity(row);
        for (int visibleIndex = 0; visibleIndex < static_cast<int>(visibleRows_.size()); ++visibleIndex) {
            if (visibleRows_[visibleIndex] != rowIndex) continue;
            synchronizingListSelection_ = true;
            ListView_SetItemState(hList_, visibleIndex, LVIS_SELECTED | LVIS_FOCUSED,
                                  LVIS_SELECTED | LVIS_FOCUSED);
            synchronizingListSelection_ = false;
            ListView_EnsureVisible(hList_, visibleIndex, FALSE);
            viewStates_[activeViewKey_].topIndex = std::max(0, ListView_GetTopIndex(hList_));
            break;
        }
        break;
    }
}

void MainWindow::UpdateInspectorFromList(int rowIndex) {
    if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= visibleRows_.size()) return;
    const ListRow& row = contentRows_[visibleRows_[rowIndex]];
    TreeItemData data;
    data.kind = row.kind;
    data.bundleId = row.bundleId;
    data.fileIndex = row.fileIndex;
    data.index = row.index;
    UpdateInspector(data);
    ViewState& state = viewStates_[activeViewKey_];
    state.selectedIdentity = MakeRowIdentity(row);
    state.topIndex = std::max(0, ListView_GetTopIndex(hList_));
}

std::wstring MainWindow::BuildUnresolvedDetails() const {
    std::wostringstream out;
    out << L"Unresolved Externals\n\n";
    uint32_t count = 0;
    for (const ExternalRef& ref : workspace_.GetExternals()) {
        if (ref.resolved) {
            continue;
        }
        ++count;
        const LoadedBundle* owner = workspace_.FindBundle(ref.bundleId);
        out << L"  " << (owner != nullptr ? BaseName(owner->path) : L"<bundle>") << L" / SF["
            << ref.fileIndex << L"] / [FileID " << (ref.externalIndex + 1) << L"] "
            << Utf8ToWide(ref.path.c_str()) << L"\n";
    }
    if (count == 0) {
        out << L"  (all externals are resolved)\n";
    } else {
        out << L"\nDouble-click an entry under this folder to locate and open the target bundle.\n";
    }
    return out.str();
}

void MainWindow::UpdateInspector(const TreeItemData& data) {
    fieldsText_ = kHintFields;
    typeTreeText_ = kHintTypeTree;
    hexText_ = kHintHex;
    detailsText_.clear();

    switch (data.kind) {
        case ItemKind::Workspace:
            detailsText_ = workspace_.FormatWorkspaceSummary();
            break;
        case ItemKind::Bundle:
            detailsText_ = workspace_.FormatBundle(data.bundleId);
            break;
        case ItemKind::SerializedFilesFolder:
            detailsText_ = L"SerializedFiles folder\n\n" +
                           workspace_.FormatBundle(data.bundleId);
            break;
        case ItemKind::SerializedFile:
            detailsText_ = workspace_.FormatSerializedFile(data.bundleId, data.fileIndex);
            break;
        case ItemKind::ExternalsFolder:
            detailsText_ = workspace_.FormatExternalsFolder(data.bundleId, data.fileIndex);
            break;
        case ItemKind::External:
            detailsText_ = workspace_.FormatExternal(data.bundleId, data.fileIndex, data.index);
            break;
        case ItemKind::TypesFolder:
            detailsText_ = workspace_.FormatTypesFolder(data.bundleId, data.fileIndex);
            break;
        case ItemKind::Type:
            detailsText_ = workspace_.FormatType(data.bundleId, data.fileIndex, data.index);
            typeTreeText_ = workspace_.FormatTypeTree(data.bundleId, data.fileIndex, data.index);
            break;
        case ItemKind::ObjectsFolder:
            detailsText_ = workspace_.FormatObjectsFolder(data.bundleId, data.fileIndex);
            break;
        case ItemKind::Object:
            detailsText_ = workspace_.FormatObject(data.bundleId, data.fileIndex, data.index);
            fieldsText_ = workspace_.FormatObjectFields(data.bundleId, data.fileIndex, data.index);
            typeTreeText_ =
                workspace_.FormatObjectTypeTree(data.bundleId, data.fileIndex, data.index);
            hexText_ = workspace_.FormatObjectHex(data.bundleId, data.fileIndex, data.index,
                                                  kHexDumpLimit);
            break;
        case ItemKind::UnresolvedFolder:
            detailsText_ = BuildUnresolvedDetails();
            break;
    }
    ShowActiveTabContent();
}

const MainWindow::TreeItemData* MainWindow::SelectedItemData() const {
    if (hTree_ == nullptr) {
        return nullptr;
    }
    const HTREEITEM selected = TreeView_GetSelection(hTree_);
    if (selected == nullptr) {
        return nullptr;
    }
    const LPARAM lParam = TreeItemParam(hTree_, selected);
    if (lParam <= 0) {
        return nullptr;
    }
    const uint32_t index = static_cast<uint32_t>(lParam - 1);
    if (index >= treeItems_.size()) {
        return nullptr;
    }
    return &treeItems_[index];
}

void MainWindow::UpdateTitleAndStatus() {
    uint32_t serializedFiles = 0;
    uint32_t objects = 0;
    for (const LoadedBundle* bundle : workspace_.GetBundles()) {
        serializedFiles += bundle->serializedFileCount;
        objects += bundle->objectCount;
    }
    const uint32_t unresolved = workspace_.UnresolvedExternalCount();
    const uint32_t bundles = static_cast<uint32_t>(workspace_.GetBundles().size());

    std::wostringstream title;
    title << L"UnityAssetBundle Viewer";
    if (bundles != 0) {
        title << L" - " << bundles << L" bundle(s), " << serializedFiles << L" SerializedFile(s), "
              << objects << L" object(s)";
        if (unresolved != 0) {
            title << L", " << unresolved << L" unresolved external(s)";
        }
    }
    if (hwnd_ != nullptr) {
        SetWindowTextW(hwnd_, title.str().c_str());
    }

    std::wostringstream status;
    if (bundles == 0) {
        status << L"Ready - open one or more .unity3d bundles (Ctrl+O)";
    } else {
        status << bundles << L" bundle(s) | " << serializedFiles << L" SerializedFile(s) | "
               << objects << L" object(s) | " << workspace_.GetExternals().size()
               << L" external(s) | " << unresolved << L" unresolved";
    }
    if (hStatus_ != nullptr) {
        const std::wstring text = status.str();
        SendMessageW(hStatus_, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(text.c_str()));
    }
}

void MainWindow::OpenBundlePaths(const std::vector<std::wstring>& paths) {
    if (paths.empty()) {
        return;
    }
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::wstring errors;
    uint32_t lastBundleId = 0;
    for (const std::wstring& path : paths) {
        std::wstring error;
        const uint32_t id = workspace_.LoadBundle(path, error);
        if (id != 0) {
            lastBundleId = id;
        } else {
            if (!errors.empty()) {
                errors += L"\n";
            }
            errors += path + L": " + error;
        }
    }
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    RebuildTree(lastBundleId, 0, lastBundleId != 0);
    if (!errors.empty()) {
        MessageBoxW(hwnd_, errors.c_str(), L"Open Bundle Failed", MB_OK | MB_ICONERROR);
    }
}

void MainWindow::OpenBundlesDialog() {
    std::vector<wchar_t> buffer(65536, L'\0');
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd_;
    dialog.lpstrFilter = L"AssetBundle (*.unity3d)\0*.unity3d\0All Files (*.*)\0*.*\0";
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrTitle = L"Open AssetBundle(s)";
    dialog.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&dialog) == FALSE) {
        return;
    }

    std::vector<std::wstring> paths;
    const wchar_t* cursor = buffer.data();
    const std::wstring first(cursor);
    cursor += first.size() + 1;
    if (*cursor == L'\0') {
        paths.push_back(first);
    } else {
        while (*cursor != L'\0') {
            const std::wstring name(cursor);
            cursor += name.size() + 1;
            std::wstring full = first;
            if (!full.empty() && full.back() != L'\\' && full.back() != L'/') {
                full.push_back(L'\\');
            }
            full += name;
            paths.push_back(std::move(full));
        }
    }
    OpenBundlePaths(paths);
}

void MainWindow::ReloadAllBundles() {
    if (workspace_.GetBundles().empty()) {
        UpdateTitleAndStatus();
        return;
    }
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::wstring errors;
    const uint32_t lastId = workspace_.ReloadAll(errors);
    viewStates_.clear();
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    RebuildTree(lastId, 0, lastId != 0);
    if (!errors.empty()) {
        MessageBoxW(hwnd_, errors.c_str(), L"Reload Failed", MB_OK | MB_ICONERROR);
    }
}

void MainWindow::CloseAllBundles() {
    workspace_.CloseAll();
    viewStates_.clear();
    RebuildTree(0, 0, false);
}

void MainWindow::CloseSelectedBundle() {
    const TreeItemData* selected = SelectedItemData();
    if (selected == nullptr || selected->bundleId == 0) {
        MessageBoxW(hwnd_, L"Select a bundle or one of its items first.", L"Close Selected Bundle",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    const uint32_t bundleId = selected->bundleId;
    workspace_.CloseBundle(bundleId);
    RebuildTree(0, 0, false);
}

void MainWindow::CollapseAll() {
    if (rootItem_ == nullptr) {
        return;
    }
    TreeView_Expand(hTree_, rootItem_, TVE_COLLAPSE);
    TreeView_Expand(hTree_, rootItem_, TVE_EXPAND);
    TreeView_SelectItem(hTree_, rootItem_);
    TreeView_EnsureVisible(hTree_, rootItem_);
}

bool MainWindow::JumpToSerializedFile(uint32_t bundleId, uint32_t fileIndex) {
    const HTREEITEM hBundle = FindTreeItem(ItemKind::Bundle, bundleId, 0, 0);
    if (hBundle == nullptr) {
        return false;
    }
    TreeView_Expand(hTree_, hBundle, TVE_EXPAND);
    const HTREEITEM hFolder = FindTreeItem(ItemKind::SerializedFilesFolder, bundleId, 0, 0);
    if (hFolder == nullptr) {
        return false;
    }
    TreeView_Expand(hTree_, hFolder, TVE_EXPAND);
    const HTREEITEM hSf = FindTreeItem(ItemKind::SerializedFile, bundleId, fileIndex, 0);
    if (hSf == nullptr) {
        return false;
    }
    TreeView_SelectItem(hTree_, hSf);
    TreeView_EnsureVisible(hTree_, hSf);
    SetFocus(hTree_);
    return true;
}

void MainWindow::LocateTargetForExternal(uint32_t bundleId, uint32_t fileIndex,
                                         uint32_t externalIndex) {
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd_;
    dialog.lpstrFilter = L"AssetBundle (*.unity3d)\0*.unity3d\0All Files (*.*)\0*.*\0";
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrTitle = L"Locate Target Bundle";
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&dialog) == FALSE) {
        return;
    }
    const std::wstring path(buffer.data());
    std::wstring error;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const uint32_t newId = workspace_.LoadBundle(path, error);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (newId == 0) {
        MessageBoxW(hwnd_, (path + L": " + error).c_str(), L"Open Bundle Failed",
                    MB_OK | MB_ICONERROR);
        return;
    }
    RebuildTree(newId, 0, true);
    const ExternalRef* ref = workspace_.FindExternal(bundleId, fileIndex, externalIndex);
    if (ref != nullptr && ref->resolved) {
        JumpToSerializedFile(ref->resolvedBundleId, ref->resolvedFileIndex);
    } else {
        MessageBoxW(hwnd_,
                    L"The selected bundle was opened, but the referenced external SerializedFile "
                    L"was not found in it.",
                    L"Target Not Found", MB_OK | MB_ICONINFORMATION);
    }
}

void MainWindow::ActivateSelectedItem() {
    const TreeItemData* selected = SelectedItemData();
    if (selected == nullptr) {
        return;
    }
    const TreeItemData data = *selected;
    if (data.kind == ItemKind::External) {
        const ExternalRef* ref = workspace_.FindExternal(data.bundleId, data.fileIndex, data.index);
        if (ref != nullptr && ref->resolved) {
            JumpToSerializedFile(ref->resolvedBundleId, ref->resolvedFileIndex);
        } else {
            LocateTargetForExternal(data.bundleId, data.fileIndex, data.index);
        }
        return;
    }
    if (data.handle != nullptr) {
        const UINT state = TreeView_GetItemState(hTree_, data.handle, TVIS_EXPANDED);
        TreeView_Expand(hTree_, data.handle, (state & TVIS_EXPANDED) != 0 ? TVE_COLLAPSE : TVE_EXPAND);
    }
}

void MainWindow::ShowAbout() {
    MessageBoxW(hwnd_,
                L"UnityAssetBundle Viewer\n\n"
                L"Win32 debug viewer for Unity AssetBundles built for Unity 2022.3.74f1.\n"
                L"Uses UnityAssetBundle.dll (C ABI, read-only).\n\n"
                L"Displays UnityFS blocks/nodes, SerializedFile metadata, TypeTrees, objects,\n"
                L"externals, decoded fields and raw object bytes across multiple loaded bundles.",
                L"About UnityAssetBundle Viewer", MB_OK | MB_ICONINFORMATION);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE:
            return Initialize() ? 0 : -1;
        case kMsgOpenInitial:
            if (!initialPaths_.empty()) {
                OpenBundlePaths(initialPaths_);
            }
            return 0;
        case WM_SIZE:
            LayoutControls();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = Scale(900);
            info->ptMinTrackSize.y = Scale(600);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT paint = {};
            HDC dc = BeginPaint(hwnd_, &paint);
            RECT client = {};
            GetClientRect(hwnd_, &client);
            FillRect(dc, &client, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
            RECT leftBar = leftSplitterRect_; leftBar.left += 1; leftBar.right -= 1;
            RECT rightBar = rightSplitterRect_; rightBar.left += 1; rightBar.right -= 1;
            FillRect(dc, &leftBar, reinterpret_cast<HBRUSH>(COLOR_3DSHADOW + 1));
            FillRect(dc, &rightBar, reinterpret_cast<HBRUSH>(COLOR_3DSHADOW + 1));
            EndPaint(hwnd_, &paint);
            return 0;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            switch (id) {
                case kIdBtnOpen:
                case kMenuFileOpen:
                    OpenBundlesDialog();
                    return 0;
                case kMenuFileCloseSelected:
                    CloseSelectedBundle();
                    return 0;
                case kMenuFileCloseAll:
                    CloseAllBundles();
                    return 0;
                case kMenuFileExit:
                    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                    return 0;
                case kIdBtnReload:
                case kMenuViewReload:
                    ReloadAllBundles();
                    return 0;
                case kIdBtnCollapse:
                case kMenuViewCollapse:
                    CollapseAll();
                    return 0;
                case kIdSearch:
                    if (HIWORD(wParam) == EN_CHANGE) ApplyContentFilter(true);
                    return 0;
                case kMenuHelpAbout:
                    ShowAbout();
                    return 0;
                default:
                    break;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* header = reinterpret_cast<NMHDR*>(lParam);
            if (header == nullptr) {
                break;
            }
            if (header->hwndFrom == hTree_) {
                if (header->code == TVN_ITEMEXPANDINGW) {
                    OnTreeExpanding(reinterpret_cast<NMTREEVIEWW*>(lParam));
                    return 0;
                }
                if (header->code == TVN_SELCHANGEDW) {
                    OnTreeSelectionChanged(reinterpret_cast<NMTREEVIEWW*>(lParam));
                    return 0;
                }
                if (header->code == NM_DBLCLK || header->code == NM_RETURN) {
                    ActivateSelectedItem();
                    return 0;
                }
            } else if (header->hwndFrom == hList_) {
                if (header->code == LVN_GETDISPINFOW) {
                    auto* info = reinterpret_cast<NMLVDISPINFOW*>(lParam);
                    if (info->item.iItem >= 0 && static_cast<size_t>(info->item.iItem) < visibleRows_.size()) {
                        const ListRow& row = contentRows_[visibleRows_[info->item.iItem]];
                        const std::wstring* values[] = {&row.name, &row.type, &row.identity, &row.state};
                        if ((info->item.mask & LVIF_TEXT) != 0 && info->item.iSubItem >= 0 && info->item.iSubItem < 4)
                            info->item.pszText = const_cast<wchar_t*>(values[info->item.iSubItem]->c_str());
                    }
                    return 0;
                }
                if (header->code == LVN_ITEMCHANGED) {
                    auto* change = reinterpret_cast<NMLISTVIEW*>(lParam);
                    if (!synchronizingListSelection_ && (change->uChanged & LVIF_STATE) != 0 &&
                        (change->uNewState & LVIS_SELECTED) != 0 &&
                        (change->uOldState & LVIS_SELECTED) == 0)
                        UpdateInspectorFromList(change->iItem);
                    return 0;
                }
                if (header->code == LVN_COLUMNCLICK) {
                    auto* click = reinterpret_cast<NMLISTVIEW*>(lParam);
                    ViewState& state = viewStates_[activeViewKey_];
                    if (state.sortColumn == click->iSubItem) state.ascending = !state.ascending;
                    else { state.sortColumn = click->iSubItem; state.ascending = true; }
                    ApplyContentFilter(true);
                    return 0;
                }
                if (header->code == NM_DBLCLK) {
                    const int selected = ListView_GetNextItem(hList_, -1, LVNI_SELECTED);
                    if (selected >= 0 && static_cast<size_t>(selected) < visibleRows_.size()) {
                        const ListRow& row = contentRows_[visibleRows_[selected]];
                        if (row.kind == ItemKind::External) {
                            const ExternalRef* external = workspace_.FindExternal(row.bundleId, row.fileIndex, row.index);
                            if (external != nullptr && external->resolved)
                                JumpToSerializedFile(external->resolvedBundleId, external->resolvedFileIndex);
                            else LocateTargetForExternal(row.bundleId, row.fileIndex, row.index);
                        } else if (row.kind == ItemKind::SerializedFile) {
                            const HTREEITEM item = FindTreeItem(ItemKind::SerializedFile, row.bundleId, row.fileIndex, 0);
                            if (item != nullptr) { TreeView_SelectItem(hTree_, item); TreeView_EnsureVisible(hTree_, item); }
                        }
                    }
                    return 0;
                }
            } else if (header->hwndFrom == hTabs_ && header->code == TCN_SELCHANGE) {
                ShowActiveTabContent();
                return 0;
            }
            break;
        }
        case WM_DROPFILES: {
            const HDROP drop = reinterpret_cast<HDROP>(wParam);
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
            std::vector<std::wstring> paths;
            paths.reserve(count);
            for (UINT i = 0; i < count; ++i) {
                const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                if (length == 0) {
                    continue;
                }
                std::wstring path(static_cast<size_t>(length), L'\0');
                DragQueryFileW(drop, i, path.data(), length + 1);
                paths.push_back(std::move(path));
            }
            DragFinish(drop);
            OpenBundlePaths(paths);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = {MouseX(lParam), MouseY(lParam)};
            if (PtInRect(&leftSplitterRect_, pt)) {
                draggingSplitter_ = true;
                SetCapture(hwnd_);
                return 0;
            }
            if (PtInRect(&rightSplitterRect_, pt)) {
                draggingRightSplitter_ = true;
                SetCapture(hwnd_);
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (draggingSplitter_) {
                splitterWidth_ = MouseX(lParam) - static_cast<int>(treeRect_.left);
                LayoutControls();
                return 0;
            }
            if (draggingRightSplitter_) {
                RECT client = {}; GetClientRect(hwnd_, &client);
                inspectorWidth_ = static_cast<int>(client.right) - MouseX(lParam) - Scale(6);
                LayoutControls();
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP: {
            if (draggingSplitter_ || draggingRightSplitter_) {
                draggingSplitter_ = false;
                draggingRightSplitter_ = false;
                ReleaseCapture();
                return 0;
            }
            break;
        }
        case WM_CAPTURECHANGED:
            draggingSplitter_ = false;
            draggingRightSplitter_ = false;
            return 0;
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt = {};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                if (PtInRect(&leftSplitterRect_, pt) || PtInRect(&rightSplitterRect_, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace uagui
