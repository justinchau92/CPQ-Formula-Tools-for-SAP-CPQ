// CpqPlugin.cpp - "CPQ Formula Tools" Notepad++ plugin
// Format / compact / validate SAP CPQ formulas and browse them as a tree.
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include "PluginInterface.h"
#include "CpqCore.h"

static const wchar_t PLUGIN_NAME[] = L"CPQ Formula Tools";
static HINSTANCE g_hInst = nullptr;
static NppData   g_npp;
static const int NB_FUNC = 6;
static FuncItem  g_funcs[NB_FUNC];

// ------------------------------------------------------------------ helpers
static std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static HWND curSci() {
    int which = -1;
    SendMessage(g_npp._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);
    return which == 1 ? g_npp._scintillaSecondHandle : g_npp._scintillaMainHandle;
}
static LRESULT sci(HWND h, UINT m, WPARAM w = 0, LPARAM l = 0) { return SendMessage(h, m, w, l); }

// The text to work on: the selection if there is one, else the whole document.
struct Target { HWND h; size_t start, end; std::string text; };
static Target getTarget() {
    Target t; t.h = curSci();
    size_t s = (size_t)sci(t.h, SCI_GETSELECTIONSTART), e = (size_t)sci(t.h, SCI_GETSELECTIONEND);
    if (s == e) { s = 0; e = (size_t)sci(t.h, SCI_GETLENGTH); }
    const char* p = (const char*)sci(t.h, SCI_GETCHARACTERPOINTER);
    t.start = s; t.end = e; t.text.assign(p ? p + s : "", p ? e - s : 0);
    return t;
}

static std::string toDocEol(HWND h, const std::string& s) {
    int mode = (int)sci(h, SCI_GETEOLMODE);       // 0 CRLF, 1 CR, 2 LF
    if (mode == SC_EOL_LF) return s;
    std::string r; r.reserve(s.size() + s.size() / 20);
    for (char c : s) {
        if (c == '\n') r += (mode == SC_EOL_CRLF) ? "\r\n" : "\r";
        else r += c;
    }
    return r;
}

static void replaceTarget(const Target& t, const std::string& text) {
    sci(t.h, SCI_BEGINUNDOACTION);
    sci(t.h, SCI_SETTARGETRANGE, t.start, t.end);
    sci(t.h, SCI_REPLACETARGET, text.size(), (LPARAM)text.c_str());
    sci(t.h, SCI_SETSEL, t.start, t.start + text.size());
    sci(t.h, SCI_ENDUNDOACTION);
}

static void showParseError(const Target& t, const cpq::ParseError& e) {
    size_t pos = t.start + e.pos;
    sci(t.h, SCI_GOTOPOS, pos);
    sci(t.h, SCI_SETSEL, pos, pos + 1);
    int line = (int)sci(t.h, SCI_LINEFROMPOSITION, pos) + 1;
    int col  = (int)(pos - (size_t)sci(t.h, SCI_POSITIONFROMLINE, line - 1)) + 1;
    std::wstring msg = L"Formula problem at line " + std::to_wstring(line) + L", column " +
                       std::to_wstring(col) + L":\n\n" + widen(e.what()) +
                       L"\n\nThe cursor has been moved to that spot.";
    MessageBoxW(g_npp._nppHandle, msg.c_str(), PLUGIN_NAME, MB_OK | MB_ICONWARNING);
}

static std::string indentUnit(HWND h) {
    if (sci(h, SCI_GETUSETABS)) return "\t";
    int n = (int)sci(h, SCI_GETINDENT);
    if (n <= 0) n = (int)sci(h, SCI_GETTABWIDTH);
    if (n <= 0 || n > 16) n = 4;
    return std::string(n, ' ');
}

// ------------------------------------------------------------------ commands
static void cmdFormat() {
    Target t = getTarget();
    if (t.text.empty()) return;
    try {
        std::string out = cpq::format(t.text, 100, indentUnit(t.h));
        replaceTarget(t, toDocEol(t.h, out));
    } catch (cpq::ParseError& e) { showParseError(t, e); }
}

static void cmdCompact() {
    Target t = getTarget();
    if (t.text.empty()) return;
    replaceTarget(t, cpq::compact(t.text));
}

static void countNodes(const cpq::Node& n, int& ifs, int& funcs, int& tags) {
    if (n.kind == cpq::Kind::If) ifs++;
    if (n.kind == cpq::Kind::Func) funcs++;
    if (n.kind == cpq::Kind::Tag) tags++;
    for (auto& k : n.kids) countNodes(k, ifs, funcs, tags);
}

static void cmdValidate() {
    Target t = getTarget();
    try {
        cpq::Parser p(t.text); cpq::Node root = p.parse();
        int ifs = 0, funcs = 0, tags = 0; countNodes(root, ifs, funcs, tags);
        std::wstring msg = L"The formula's structure is valid.\n\n" + std::to_wstring(ifs) + L" [IF] blocks\n" +
                           std::to_wstring(funcs) + L" functions\n" + std::to_wstring(tags) + L" <* *> tags";
        MessageBoxW(g_npp._nppHandle, msg.c_str(), PLUGIN_NAME, MB_OK | MB_ICONINFORMATION);
    } catch (cpq::ParseError& e) { showParseError(t, e); }
}

// ------------------------------------------------------------------ tree view window
enum { ID_REFRESH = 101, ID_EXPAND, ID_COLLAPSE, ID_STATUS, ID_TREE = 200 };
static HWND g_treeWnd = nullptr, g_tree = nullptr, g_status = nullptr;
static HWND g_btn[3];
static HFONT g_font = nullptr;
struct Range { size_t s, e; };
static std::vector<Range> g_ranges;
static HWND g_treeSci = nullptr;
static size_t g_treeBase = 0;

static std::string squash(const std::string& s, size_t maxLen) {
    std::string r; bool ws = false;
    for (char c : s) {
        if (isspace((unsigned char)c)) { ws = true; continue; }
        if (ws && !r.empty()) r += ' ';
        ws = false; r += c;
    }
    if (r.size() > maxLen) r = r.substr(0, maxLen) + " ...";
    return r;
}

static HTREEITEM addItem(HTREEITEM parent, const std::string& label, size_t s, size_t e) {
    g_ranges.push_back({s, e});
    std::wstring w = widen(label);
    TVINSERTSTRUCTW is = {};
    is.hParent = parent; is.hInsertAfter = TVI_LAST;
    is.item.mask = TVIF_TEXT | TVIF_PARAM;
    is.item.pszText = &w[0];
    is.item.lParam = (LPARAM)(g_ranges.size() - 1);
    return (HTREEITEM)SendMessageW(g_tree, TVM_INSERTITEMW, 0, (LPARAM)&is);
}

static void addNode(HTREEITEM parent, const cpq::Node& n, const std::string& prefix);

static void addSeq(HTREEITEM parent, const cpq::Node& s, const std::string& prefix) {
    if (s.kids.empty()) { addItem(parent, prefix + "(empty)", s.start, s.end); return; }
    if (s.kids.size() == 1) { addNode(parent, s.kids[0], prefix); return; }
    HTREEITEM h = addItem(parent, prefix + squash(cpq::inlSeq(s), 120), s.start, s.end);
    for (auto& k : s.kids) addNode(h, k, "");
}

static void addNode(HTREEITEM parent, const cpq::Node& n, const std::string& prefix) {
    using cpq::Kind;
    switch (n.kind) {
    case Kind::Seq:  addSeq(parent, n, prefix); break;
    case Kind::Text: addItem(parent, prefix + "\"" + n.text + "\"", n.start, n.end); break;
    case Kind::Tag:  addItem(parent, prefix + squash(n.text, 200), n.start, n.end); break;
    case Kind::Func: {
        std::string in = cpq::inl(n);
        std::string label = prefix + (in.size() <= 120 ? squash(in, 120)
                                      : "[" + n.name + "]  (" + std::to_string(n.kids.size()) + " arguments)");
        HTREEITEM h = addItem(parent, label, n.start, n.end);
        for (auto& a : n.kids) addSeq(h, a, "");
        break;
    }
    case Kind::If: {
        HTREEITEM h = addItem(parent, prefix + "[IF]  " + squash(cpq::inlSeq(n.kids[0]), 100), n.start, n.end);
        addSeq(h, n.kids[0], "Condition:  ");
        addSeq(h, n.kids[1], "Then:  ");
        if (n.kids.size() > 2) addSeq(h, n.kids[2], "Else:  ");
        else addItem(h, "Else:  (none)", n.end, n.end);
        break;
    }
    }
}

static void expandAll(HTREEITEM item, UINT how) {
    while (item) {
        SendMessageW(g_tree, TVM_EXPAND, how, (LPARAM)item);
        expandAll((HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_CHILD, (LPARAM)item), how);
        item = (HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)item);
    }
}

static void rebuildTree() {
    if (!g_tree) return;
    Target t = getTarget();
    g_treeSci = t.h; g_treeBase = t.start;
    SendMessageW(g_tree, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_tree, TVM_DELETEITEM, 0, (LPARAM)TVI_ROOT);
    g_ranges.clear();
    std::wstring status;
    try {
        cpq::Parser p(t.text); cpq::Node root = p.parse();
        addSeq(TVI_ROOT, root, "");
        expandAll((HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0), TVE_EXPAND);
        HTREEITEM first = (HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
        if (first) SendMessageW(g_tree, TVM_ENSUREVISIBLE, 0, (LPARAM)first);
        status = L"Click a node to select it in the editor.";
    } catch (cpq::ParseError& e) {
        status = L"Error at position " + std::to_wstring(t.start + e.pos + 1) + L": " + widen(e.what());
        sci(t.h, SCI_GOTOPOS, t.start + e.pos);
    }
    SendMessageW(g_tree, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_tree, nullptr, TRUE);
    SetWindowTextW(g_status, status.c_str());
}

static void layout(HWND hwnd) {
    RECT rc; GetClientRect(hwnd, &rc);
    int pad = 6, bh = 26, bw = 96, x = pad;
    for (int i = 0; i < 3; i++) { MoveWindow(g_btn[i], x, pad, bw, bh, TRUE); x += bw + pad; }
    int top = pad * 2 + bh;
    MoveWindow(g_tree, pad, top, rc.right - 2 * pad, rc.bottom - top - 28, TRUE);
    MoveWindow(g_status, pad, rc.bottom - 22, rc.right - 2 * pad, 18, TRUE);
}

static LRESULT CALLBACK TreeWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        const wchar_t* names[3] = { L"Refresh", L"Expand all", L"Collapse all" };
        for (int i = 0; i < 3; i++) {
            g_btn[i] = CreateWindowW(L"BUTTON", names[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)(ID_REFRESH + i), g_hInst, nullptr);
            SendMessageW(g_btn[i], WM_SETFONT, (WPARAM)g_font, TRUE);
        }
        g_tree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASLINES | TVS_LINESATROOT |
                                 TVS_HASBUTTONS | TVS_SHOWSELALWAYS,
                                 0, 0, 0, 0, hwnd, (HMENU)ID_TREE, g_hInst, nullptr);
        SendMessageW(g_tree, WM_SETFONT, (WPARAM)g_font, TRUE);
        g_status = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS,
                                 0, 0, 0, 0, hwnd, (HMENU)ID_STATUS, g_hInst, nullptr);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, TRUE);
        return 0;
    }
    case WM_SIZE: layout(hwnd); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize = { 360, 240 }; return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_REFRESH:  rebuildTree(); break;
        case ID_EXPAND:   expandAll((HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0), TVE_EXPAND); break;
        case ID_COLLAPSE: expandAll((HTREEITEM)SendMessageW(g_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0), TVE_COLLAPSE); break;
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR* h = (NMHDR*)lp;
        if (h->idFrom == ID_TREE && h->code == TVN_SELCHANGEDW) {
            NMTREEVIEWW* tv = (NMTREEVIEWW*)lp;
            size_t i = (size_t)tv->itemNew.lParam;
            if (i < g_ranges.size() && g_treeSci && IsWindow(g_treeSci)) {
                size_t len = (size_t)sci(g_treeSci, SCI_GETLENGTH);
                size_t s = g_treeBase + g_ranges[i].s, e = g_treeBase + g_ranges[i].e;
                if (e <= len) {
                    sci(g_treeSci, SCI_SETSEL, e, s);   // caret at start, so the start is scrolled into view
                    sci(g_treeSci, SCI_SCROLLCARET);
                }
            }
        }
        return 0;
    }
    case WM_CLOSE: ShowWindow(hwnd, SW_HIDE); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void cmdTree() {
    if (!g_treeWnd) {
        INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TREEVIEW_CLASSES };
        InitCommonControlsEx(&icc);
        NONCLIENTMETRICSW ncm = {}; ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        g_font = CreateFontIndirectW(&ncm.lfMessageFont);

        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = TreeWndProc; wc.hInstance = g_hInst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"CpqFormulaTreeWnd";
        RegisterClassExW(&wc);

        RECT r; GetWindowRect(g_npp._nppHandle, &r);
        int w = 620, h = 720;
        g_treeWnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"CPQ Formula Tree",
                                    WS_OVERLAPPEDWINDOW, r.right - w - 30, r.top + 80, w, h,
                                    g_npp._nppHandle, nullptr, g_hInst, nullptr);
    }
    rebuildTree();
    ShowWindow(g_treeWnd, SW_SHOW);
    SetForegroundWindow(g_treeWnd);
}

static void cmdAbout() {
    MessageBoxW(g_npp._nppHandle,
        L"CPQ Formula Tools\n\n"
        L"Format formula: indents [IF]/{THEN}/{ELSE} blocks and long function calls.\n"
        L"Compact formula: removes the line breaks again (do this before pasting back into CPQ).\n"
        L"Tree view: browse the formula; click a node to select it in the editor.\n"
        L"Validate: checks brackets, braces, <* *> tags and [ENDIF]s.\n\n"
        L"All commands work on the selection, or on the whole file if nothing is selected.",
        PLUGIN_NAME, MB_OK | MB_ICONINFORMATION);
}

// ------------------------------------------------------------------ plugin exports
static void setCommand(int i, const wchar_t* name, PFUNCPLUGINCMD f) {
    wcsncpy(g_funcs[i]._itemName, name, menuItemSize - 1);
    g_funcs[i]._pFunc = f;
    g_funcs[i]._init2Check = false;
    g_funcs[i]._pShKey = nullptr;
}

BOOL APIENTRY DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_hInst = h;
    return TRUE;
}

extern "C" __declspec(dllexport) void setInfo(NppData d) {
    g_npp = d;
    setCommand(0, L"Format formula", cmdFormat);
    setCommand(1, L"Compact formula (one line)", cmdCompact);
    setCommand(2, L"Show formula tree", cmdTree);
    setCommand(3, L"Validate formula", cmdValidate);
    setCommand(4, L"---", nullptr);            // separator
    setCommand(5, L"About", cmdAbout);
}
extern "C" __declspec(dllexport) const wchar_t* getName() { return PLUGIN_NAME; }
extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* n) { *n = NB_FUNC; return g_funcs; }
extern "C" __declspec(dllexport) void beNotified(SCNotification* n) {
    if (n->nmhdr.code == NPPN_SHUTDOWN) {
        if (g_treeWnd) { DestroyWindow(g_treeWnd); g_treeWnd = nullptr; }
        if (g_font) { DeleteObject(g_font); g_font = nullptr; }
    }
}
extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }
extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
