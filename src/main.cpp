#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <fstream>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shell32.lib")

static HWND gXenia=nullptr, gGame=nullptr, gStatus=nullptr;
static HFONT gFont=nullptr;
enum { ID_BX=101, ID_BG=102, ID_RUN=103, ID_DL=104, ID_TIMER=105, ID_UPDATE=106 };

static std::wstring Text(HWND h) {
    int n=GetWindowTextLengthW(h);
    std::wstring s(static_cast<size_t>(n)+1,L'\0');
    GetWindowTextW(h,s.data(),n+1);
    s.resize(n);
    return s;
}
static void Status(const wchar_t* s){ if(gStatus) SetWindowTextW(gStatus,s); }
static std::wstring PathFile(){
    wchar_t root[MAX_PATH]{};
    SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);
    std::wstring p=root; p+=L"\\AllianceX360\\Emulator\\xenia-path.txt"; return p;
}
static void Detect(){
    std::wifstream f(PathFile()); std::wstring p;
    if(f && std::getline(f,p) && !p.empty() && GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES){
        SetWindowTextW(gXenia,p.c_str()); Status(L"Xenia найдена автоматически.");
    }
}
static std::wstring Browse(HWND owner,const wchar_t* filter,const wchar_t* title){
    wchar_t p[MAX_PATH]{};
    OPENFILENAMEW o{}; o.lStructSize=sizeof(o); o.hwndOwner=owner;
    o.lpstrFile=p; o.nMaxFile=MAX_PATH; o.lpstrFilter=filter; o.lpstrTitle=title;
    o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;
    return GetOpenFileNameW(&o)?p:L"";
}
static HWND Make(HWND parent,const wchar_t* cls,const wchar_t* text,DWORD style,int id,int x,int y,int w,int h){
    HWND q=CreateWindowW(cls,text,style,x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
    if(gFont) SendMessageW(q,WM_SETFONT,(WPARAM)gFont,TRUE); return q;
}
static void Run(){
    std::wstring exe=Text(gXenia), game=Text(gGame);
    if(exe.empty()||game.empty()){Status(L"Укажите Xenia.exe и файл игры.");return;}
    std::wstring cmd=L"\""+exe+L"\" \""+game+L"\"";
    std::vector<wchar_t> b(cmd.begin(),cmd.end()); b.push_back(0);
    STARTUPINFOW si{}; si.cb=sizeof(si); PROCESS_INFORMATION pi{};
    if(CreateProcessW(exe.c_str(),b.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess); Status(L"Xenia запущена.");
    } else Status(L"Не удалось запустить Xenia. Проверьте путь.");
}
static std::wstring Base64(const std::wstring& s){
    DWORD n=0; const BYTE* p=reinterpret_cast<const BYTE*>(s.data()); DWORD bytes=(DWORD)(s.size()*sizeof(wchar_t));
    CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n);
    std::wstring out(n,L'\0'); CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,out.data(),&n);
    if(n) out.resize(n-1); return out;
}
static void Download(){
    // Fetches the official Canary release archive; extraction requires 7-Zip.
    std::wstring ps=LR"PS($ErrorActionPreference='Stop'
$d=Join-Path $env:LOCALAPPDATA 'AllianceX360\Emulator'
New-Item -ItemType Directory -Force -Path $d | Out-Null
$r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://api.github.com/repos/xenia-canary/xenia-canary/releases/latest'
$a=$r.assets | Where-Object { $_.name -match 'windows.*\.7z$|xenia.*windows.*\.7z$' } | Select-Object -First 1
if(!$a){$a=$r.assets | Where-Object { $_.name -like '*.7z' } | Select-Object -First 1}
if(!$a){throw 'No 7z asset found in latest release'}
$p=Join-Path $d $a.name
Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $p
$z=Get-Command 7z.exe -ErrorAction SilentlyContinue
if(!$z){$z=Get-Command 7z -ErrorAction SilentlyContinue}
if(!$z){Write-Host 'Archive downloaded. Install 7-Zip and extract it:' $p; Start-Process explorer.exe $d; exit}
& $z.Source x $p ('-o'+$d) -y
if($LASTEXITCODE -ne 0){throw '7-Zip extraction failed'}
$e=Get-ChildItem $d -Recurse -Filter '*.exe' | Where-Object { $_.Name -match '^xenia.*\.exe$' } | Select-Object -First 1
if(!$e){throw 'Could not locate xenia.exe after extraction'}
Set-Content -LiteralPath (Join-Path $d 'xenia-path.txt') -Value $e.FullName
Write-Host 'Installed:' $e.FullName
)PS";
    std::wstring cmd=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+Base64(ps);
    std::vector<wchar_t> b(cmd.begin(),cmd.end()); b.push_back(0);
    STARTUPINFOW si{}; si.cb=sizeof(si); PROCESS_INFORMATION pi{};
    if(CreateProcessW(nullptr,b.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess); Status(L"Скачивание запущено; после установки путь определится автоматически.");
    } else Status(L"Не удалось запустить PowerShell.");
}
static void SelfUpdate(){
    wchar_t current[MAX_PATH]{};
    GetModuleFileNameW(nullptr,current,MAX_PATH);
    std::wstring path=current;
    std::wstring escaped;
    for(wchar_t ch:path){ if(ch==L'\'') escaped+=L"''"; else escaped+=ch; }
    std::wstring ps=L"$ErrorActionPreference='Stop'\n";
    ps+=L"$app='"+escaped+L"'\n";
    ps+=L"$pidToWait="+std::to_wstring(GetCurrentProcessId())+L"\n";
    ps+=LR"PS($r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://api.github.com/repos/y59wzc447w-bit/AllianceX360/releases/latest'
$a=$r.assets | Where-Object name -eq 'AllianceX360.exe' | Select-Object -First 1
if(!$a){throw 'Latest release has no AllianceX360.exe asset'}
$tmp=Join-Path $env:TEMP ('AllianceX360-update-'+[guid]::NewGuid().ToString()+'.exe')
Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $tmp
Write-Host ('Latest release: '+$r.tag_name)
Write-Host 'Update downloaded. The launcher will close and be replaced, then restart.'
$answer=Read-Host 'Install update now? [Y/N]'
if($answer -notmatch '^(Y|y|YES|yes)(HWND h,UINT m,WPARAM w,LPARAM l){
    switch(m){
    case WM_CREATE:
        gFont=CreateFontW(18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        Make(h,L"STATIC",L"AllianceX360",WS_CHILD|WS_VISIBLE,0,24,18,400,32);
        Make(h,L"STATIC",L"Путь к Xenia",WS_CHILD|WS_VISIBLE,0,24,66,300,22);
        gXenia=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,24,90,500,32);
        Make(h,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BX,540,90,110,32);
        Make(h,L"STATIC",L"Файл игры (XEX / ISO / XCP)",WS_CHILD|WS_VISIBLE,0,24,142,400,22);
        gGame=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,24,166,500,32);
        Make(h,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BG,540,166,110,32);
        Make(h,L"BUTTON",L"Скачать / установить Xenia Canary",WS_CHILD|WS_VISIBLE,ID_DL,24,220,626,38);
        Make(h,L"BUTTON",L"ЗАПУСТИТЬ ИГРУ",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,24,270,626,42);
        Make(h,L"BUTTON",L"Проверить / установить обновление AllianceX360",WS_CHILD|WS_VISIBLE,ID_UPDATE,24,322,626,38);
        gStatus=Make(h,L"STATIC",L"Выберите Xenia или скачайте Canary.",WS_CHILD|WS_VISIBLE,0,24,370,626,42);
        SetTimer(h,ID_TIMER,1500,nullptr); return 0;
    case WM_TIMER: if(w==ID_TIMER) Detect(); return 0;
    case WM_COMMAND:
        if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Выберите Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
        if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Выберите игру");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
        if(LOWORD(w)==ID_RUN){Run();return 0;} if(LOWORD(w)==ID_DL){Download();return 0;} if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;} break;
    case WM_DESTROY: KillTimer(h,ID_TIMER); if(gFont)DeleteObject(gFont); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){
    WNDCLASSW c{}; c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360Main";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);
    HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,700,490,nullptr,nullptr,i,nullptr);
    if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;
}
){Remove-Item $tmp -Force; Write-Host 'Update cancelled'; exit}
Stop-Process -Id $pidToWait -Force
Wait-Process -Id $pidToWait -ErrorAction SilentlyContinue
$backup=$app+'.old'
if(Test-Path $backup){Remove-Item $backup -Force}
Copy-Item -LiteralPath $app -Destination $backup -Force
try {
 Copy-Item -LiteralPath $tmp -Destination $app -Force
 Remove-Item $tmp -Force
 Start-Process -FilePath $app
 Write-Host 'Updated and restarted.'
} catch {
 Copy-Item -LiteralPath $backup -Destination $app -Force
 throw
}
)PS";
    std::wstring cmd=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+Base64(ps);
    std::vector<wchar_t> b(cmd.begin(),cmd.end()); b.push_back(0);
    STARTUPINFOW si{}; si.cb=sizeof(si); PROCESS_INFORMATION pi{};
    if(CreateProcessW(nullptr,b.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        Status(L"Проверка обновления запущена в PowerShell. Подтвердите установку там.");
    } else Status(L"Не удалось запустить обновление.");
}

static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){
    switch(m){
    case WM_CREATE:
        gFont=CreateFontW(18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        Make(h,L"STATIC",L"AllianceX360",WS_CHILD|WS_VISIBLE,0,24,18,400,32);
        Make(h,L"STATIC",L"Путь к Xenia",WS_CHILD|WS_VISIBLE,0,24,66,300,22);
        gXenia=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,24,90,500,32);
        Make(h,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BX,540,90,110,32);
        Make(h,L"STATIC",L"Файл игры (XEX / ISO / XCP)",WS_CHILD|WS_VISIBLE,0,24,142,400,22);
        gGame=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,24,166,500,32);
        Make(h,L"BUTTON",L"Обзор…",WS_CHILD|WS_VISIBLE,ID_BG,540,166,110,32);
        Make(h,L"BUTTON",L"Скачать / установить Xenia Canary",WS_CHILD|WS_VISIBLE,ID_DL,24,220,626,38);
        Make(h,L"BUTTON",L"ЗАПУСТИТЬ ИГРУ",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,24,270,626,42);
        gStatus=Make(h,L"STATIC",L"Выберите Xenia или скачайте Canary.",WS_CHILD|WS_VISIBLE,0,24,330,626,42);
        SetTimer(h,ID_TIMER,1500,nullptr); return 0;
    case WM_TIMER: if(w==ID_TIMER) Detect(); return 0;
    case WM_COMMAND:
        if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Выберите Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
        if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Выберите игру");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
        if(LOWORD(w)==ID_RUN){Run();return 0;} if(LOWORD(w)==ID_DL){Download();return 0;} break;
    case WM_DESTROY: KillTimer(h,ID_TIMER); if(gFont)DeleteObject(gFont); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){
    WNDCLASSW c{}; c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360Main";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);
    HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,700,440,nullptr,nullptr,i,nullptr);
    if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;
}
