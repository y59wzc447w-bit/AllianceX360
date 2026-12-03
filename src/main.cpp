#include <windows.h>
#include <commdlg.h>
#include <string>
#include <vector>

#pragma comment(lib, "comdlg32.lib")

static HWND gXeniaEdit, gGameEdit, gStatus;
static HFONT gFont;
static const COLORREF BG = RGB(18, 20, 26);
static const COLORREF PANEL = RGB(29, 32, 41);
static const COLORREF TEXT = RGB(235, 238, 245);
static const COLORREF ACCENT = RGB(95, 155, 255);

enum { ID_XENIA = 1001, ID_GAME = 1002, ID_BROWSE_XENIA = 1003, ID_BROWSE_GAME = 1004, ID_RUN = 1005 };

static std::wstring BrowseFile(HWND owner, const wchar_t* filter, const wchar_t* title) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = filter;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) return path;
    return {};
}
static std::wstring GetText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(n, L'\0');
    GetWindowTextW(h, s.data(), n + 1);
    return s;
}
static void SetStatus(const wchar_t* s) { SetWindowTextW(gStatus, s); }
static void Launch(HWND hwnd) {
    auto xenia = GetText(gXeniaEdit), game = GetText(gGameEdit);
    if (xenia.empty() || game.empty()) { SetStatus(L"Укажите Xenia.exe и файл игры."); return; }
    std::wstring command = L"\"" + xenia + L"\" \"" + game + L"\"";
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(command.begin(), command.end()); mutableCmd.push_back(0);
    if (CreateProcessW(xenia.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        SetStatus(L"Xenia запущена. Приятной игры!");
    } else {
        SetStatus(L"Не удалось запустить Xenia. Проверьте путь и права доступа.");
    }
}
static HWND Make(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
    HWND hWnd = CreateWindowW(cls, text, style, x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
    if (gFont) SendMessageW(hWnd, WM_SETFONT, (WPARAM)gFont, TRUE);
    return hWnd;
}
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch(msg) {
    case WM_CREATE: {
        gFont = CreateFontW(18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        Make(hwnd,L"STATIC",L"AllianceX360",WS_CHILD|WS_VISIBLE,0,28,22,360,38);
        Make(hwnd,L"STATIC",L"Лаунчер • запуск установленной сборки Xenia",WS_CHILD|WS_VISIBLE,0,28,62,500,26);
        Make(hwnd,L"STATIC",L"Путь к Xenia (xenia.exe)",WS_CHILD|WS_VISIBLE,0,28,112,300,22);
        gXeniaEdit=Make(hwnd,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,ID_XENIA,28,138,490,34);
        Make(hwnd,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BROWSE_XENIA,530,138,110,34);
        Make(hwnd,L"STATIC",L"Файл игры (ISO / XEX / XCP — зависит от сборки)",WS_CHILD|WS_VISIBLE,0,28,190,500,22);
        gGameEdit=Make(hwnd,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,ID_GAME,28,216,490,34);
        Make(hwnd,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BROWSE_GAME,530,216,110,34);
        Make(hwnd,L"BUTTON",L"ЗАПУСТИТЬ ИГРУ",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,28,278,612,48);
        gStatus=Make(hwnd,L"STATIC",L"Выберите Xenia и свой легально полученный файл игры.",WS_CHILD|WS_VISIBLE,0,28,344,612,30);
        return 0;
    }
    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case ID_BROWSE_XENIA: { auto p=BrowseFile(hwnd,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Выберите Xenia"); if(!p.empty()) SetWindowTextW(gXeniaEdit,p.c_str()); return 0; }
        case ID_BROWSE_GAME: { auto p=BrowseFile(hwnd,L"Xbox game files\0*.iso;*.xex;*.xcp\0All files\0*.*\0\0",L"Выберите файл игры"); if(!p.empty()) SetWindowTextW(gGameEdit,p.c_str()); return 0; }
        case ID_RUN: Launch(hwnd); return 0;
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC dc=(HDC)wp; SetTextColor(dc,TEXT); SetBkColor(dc,BG); return (LRESULT)GetStockObject(NULL_BRUSH);
    }
    case WM_CTLCOLOREDIT: {
        HDC dc=(HDC)wp; SetTextColor(dc,TEXT); SetBkColor(dc,PANEL); return (LRESULT)GetStockObject(WHITE_BRUSH);
    }
    case WM_DESTROY: if(gFont) DeleteObject(gFont); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    WNDCLASSW wc{}; wc.lpfnWndProc=WndProc; wc.hInstance=instance; wc.lpszClassName=L"AllianceX360Window";
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW); wc.hbrBackground=CreateSolidBrush(BG);
    RegisterClassW(&wc);
    HWND hwnd=CreateWindowW(wc.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX, CW_USEDEFAULT,CW_USEDEFAULT,700,440,nullptr,nullptr,instance,nullptr);
    if(!hwnd) return 1;
    ShowWindow(hwnd,show); UpdateWindow(hwnd);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);} return (int)msg.wParam;
}
