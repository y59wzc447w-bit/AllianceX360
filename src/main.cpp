#include <windows.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <wincrypt.h>
#include <shlobj.h>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shell32.lib")

static HWND gXeniaEdit, gGameEdit, gStatus;
static HFONT gFont;
static const COLORREF BG = RGB(18, 20, 26);
static const COLORREF PANEL = RGB(29, 32, 41);
static const COLORREF TEXT = RGB(235, 238, 245);
static const COLORREF ACCENT = RGB(95, 155, 255);

enum { ID_XENIA = 1001, ID_GAME = 1002, ID_BROWSE_XENIA = 1003, ID_BROWSE_GAME = 1004, ID_RUN = 1005, ID_DOWNLOAD = 1006 };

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
static std::wstring InstalledPathFile(){wchar_t a[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,a);std::wstring p=a;p+=L\"\\\\AllianceX360\\\\Emulator\\\\xenia-path.txt\";return p;}
static void DetectInstalled(){std::wifstream f(InstalledPathFile());std::wstring p;if(f&&std::getline(f,p)&&!p.empty()&&GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES){SetWindowTextW(gXeniaEdit,p.c_str());SetStatus(L\"Xenia Canary установлена и путь заполнен автоматически.\");}}
static std::wstring Base64(const std::wstring& s) {
 DWORD needed=0;
 CryptBinaryToStringW(reinterpret_cast<const BYTE*>(s.data()),(DWORD)(s.size()*sizeof(wchar_t)),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&needed);
 std::wstring out(needed,L'\0');
 CryptBinaryToStringW(reinterpret_cast<const BYTE*>(s.data()),(DWORD)(s.size()*sizeof(wchar_t)),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,out.data(),&needed);
 if(needed) out.resize(needed-1); return out;
}
static void DownloadXenia() {
 std::wstring script=LR"PS($ErrorActionPreference='Stop'
$d=Join-Path $env:LOCALAPPDATA 'AllianceX360\Emulator'
New-Item -ItemType Directory -Force -Path $d | Out-Null
$r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} 'https://api.github.com/repos/xenia-canary/xenia-canary/releases/latest'
$a=$r.assets | Where-Object name -eq 'xenia_canary_windows.7z' | Select-Object -First 1
if(!$a){throw 'Windows package was not found in latest release'}
$p=Join-Path $d 'xenia_canary_windows.7z'
Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $p
$seven=Get-Command 7z.exe -ErrorAction SilentlyContinue
if($seven){& $seven.Source x $p ('-o'+$d) -y; Write-Host 'Download and extraction complete.'}
else{Write-Host 'Download complete. Archive saved. Install 7-Zip to extract:' $p; Start-Process explorer.exe $d}
)PS";
 std::wstring args=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+Base64(script);
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};std::vector<wchar_t> cmd(args.begin(),args.end());cmd.push_back(0);
 if(CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);SetStatus(L"Загрузка Xenia Canary выполняется в отдельном окне.");}else SetStatus(L"Не удалось запустить PowerShell.");
}
static std::wstring B64(const std::wstring& s) {
 DWORD n=0; CryptBinaryToStringW((const BYTE*)s.data(),(DWORD)(s.size()*2),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n);
 std::wstring b(n,L'\\0'); CryptBinaryToStringW((const BYTE*)s.data(),(DWORD)(s.size()*2),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,b.data(),&n); if(n)b.resize(n-1); return b;
}
static void DownloadXenia(HWND) {
 std::wstring ps=LR"PS($ErrorActionPreference='Stop'
$d=Join-Path $env:LOCALAPPDATA 'AllianceX360\Emulator'; New-Item -ItemType Directory -Force $d|Out-Null
$r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} 'https://api.github.com/repos/xenia-canary/xenia-canary/releases/latest'
$a=$r.assets|Where-Object name -eq 'xenia_canary_windows.7z'|Select-Object -First 1
if(!$a){throw 'Windows asset missing'}
$p=Join-Path $d 'xenia_canary_windows.7z'; Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} $a.browser_download_url -OutFile $p
$z=Get-Command 7z.exe -ErrorAction SilentlyContinue
if(!$z){$z=Get-Command 7z -ErrorAction SilentlyContinue}
if($z){& $z.Source x $p ('-o'+$d) -y; if($LASTEXITCODE){throw '7zip extraction failed'}}
else{tar.exe -xf $p -C $d; if($LASTEXITCODE){throw 'No extractor found'}}
$e=Get-ChildItem $d -Recurse -Filter '*.exe'|Where-Object Name -Match '^xenia.*\.exe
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
        Make(hwnd,L"BUTTON",L"Скачать / обновить Xenia Canary",WS_CHILD|WS_VISIBLE,ID_DOWNLOAD,28,270,612,38);
        Make(hwnd,L"BUTTON",L"ЗАПУСТИТЬ ИГРУ",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,28,316,612,48);
        gStatus=Make(hwnd,L"STATIC",L"Выберите Xenia и свой легально полученный файл игры.",WS_CHILD|WS_VISIBLE,0,28,344,612,30);
        return 0;
    }
    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case ID_BROWSE_XENIA: { auto p=BrowseFile(hwnd,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Выберите Xenia"); if(!p.empty()) SetWindowTextW(gXeniaEdit,p.c_str()); return 0; }
        case ID_BROWSE_GAME: { auto p=BrowseFile(hwnd,L"Xbox game files\0*.iso;*.xex;*.xcp\0All files\0*.*\0\0",L"Выберите файл игры"); if(!p.empty()) SetWindowTextW(gGameEdit,p.c_str()); return 0; }
        case ID_RUN: Launch(hwnd); return 0;
        case ID_DOWNLOAD: DownloadXenia(hwnd); return 0;
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC dc=(HDC)wp; SetTextColor(dc,TEXT); SetBkColor(dc,BG); return (LRESULT)GetStockObject(NULL_BRUSH);
    }
    case WM_CTLCOLOREDIT: {
        HDC dc=(HDC)wp; SetTextColor(dc,TEXT); SetBkColor(dc,PANEL); return (LRESULT)GetStockObject(WHITE_BRUSH);
    }
    case WM_DESTROY: KillTimer(hwnd,1); if(gFont) DeleteObject(gFont); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    WNDCLASSW wc{}; wc.lpfnWndProc=WndProc; wc.hInstance=instance; wc.lpszClassName=L"AllianceX360Window";
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW); wc.hbrBackground=CreateSolidBrush(BG);
    RegisterClassW(&wc);
    HWND hwnd=CreateWindowW(wc.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX, CW_USEDEFAULT,CW_USEDEFAULT,700,490,nullptr,nullptr,instance,nullptr);
    if(!hwnd) return 1;
    ShowWindow(hwnd,show); UpdateWindow(hwnd);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);} return (int)msg.wParam;
}
|Select-Object -First 1
if(!$e){throw 'xenia executable not found after extraction'}
Set-Content (Join-Path $d 'xenia-path.txt') $e.FullName
Write-Host 'INSTALLED:' $e.FullName
)PS";
 std::wstring cmd=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+B64(ps);
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};std::vector<wchar_t> v(cmd.begin(),cmd.end());v.push_back(0);
 if(CreateProcessW(nullptr,v.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);SetStatus(L"Загрузка и установка Xenia Canary выполняются в PowerShell.");}else SetStatus(L"Не удалось запустить PowerShell.");
}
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
        Make(hwnd,L"BUTTON",L"Скачать / обновить Xenia Canary",WS_CHILD|WS_VISIBLE,ID_DOWNLOAD,28,270,612,38);
        Make(hwnd,L"BUTTON",L"ЗАПУСТИТЬ ИГРУ",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,28,316,612,48);
        gStatus=Make(hwnd,L"STATIC",L"Выберите Xenia и свой легально полученный файл игры.",WS_CHILD|WS_VISIBLE,0,28,344,612,30);
        return 0;
    }
    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case ID_BROWSE_XENIA: { auto p=BrowseFile(hwnd,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Выберите Xenia"); if(!p.empty()) SetWindowTextW(gXeniaEdit,p.c_str()); return 0; }
        case ID_BROWSE_GAME: { auto p=BrowseFile(hwnd,L"Xbox game files\0*.iso;*.xex;*.xcp\0All files\0*.*\0\0",L"Выберите файл игры"); if(!p.empty()) SetWindowTextW(gGameEdit,p.c_str()); return 0; }
        case ID_RUN: Launch(hwnd); return 0;
        case ID_DOWNLOAD: DownloadXenia(); return 0;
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
    HWND hwnd=CreateWindowW(wc.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX, CW_USEDEFAULT,CW_USEDEFAULT,700,490,nullptr,nullptr,instance,nullptr);
    if(!hwnd) return 1;
    ShowWindow(hwnd,show); UpdateWindow(hwnd);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);} return (int)msg.wParam;
}
