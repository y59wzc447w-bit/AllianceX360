#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <fstream>
#include <cwctype>
#include <cmath>
#include <filesystem>
#include <shellapi.h>
#include <shobjidl.h>
#include <ctime>
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
static HWND gXenia=nullptr,gGame=nullptr,gStatus=nullptr,gDashCombo=nullptr,gDashPath=nullptr;
static std::wstring gDashPaths[3];
static int gDashIndex=0;
static int gTile=0;
static float gTileAnim=0.0f;
static const int gTileCount=5;
static bool gSettingsPage=false;
static HFONT gFont=nullptr,gTitle=nullptr;
enum { ID_BX=101,ID_BG=102,ID_RUN=103,ID_DL=104,ID_TIMER=105,ID_UPDATE=106,ID_DASHCOMBO=107,ID_DASHBROWSE=108,ID_DASHRUN=109 };
static std::wstring Text(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(n);return s;}
static void Status(const wchar_t*s){if(gStatus)SetWindowTextW(gStatus,s);}
static std::wstring SettingsFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring dir=root;dir+=L"\\AllianceX360";CreateDirectoryW(dir.c_str(),nullptr);return dir+L"\\dashboard.ini";}
static void SaveSettings(){auto f=SettingsFile();WritePrivateProfileStringW(L"Dashboard",L"Blades",gDashPaths[0].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"NXE",gDashPaths[1].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"Metro",gDashPaths[2].c_str(),f.c_str());if(gXenia)WritePrivateProfileStringW(L"Launcher",L"Xenia",Text(gXenia).c_str(),f.c_str());if(gGame)WritePrivateProfileStringW(L"Launcher",L"LastGame",Text(gGame).c_str(),f.c_str());wchar_t n[8]{};wsprintfW(n,L"%d",gDashIndex);WritePrivateProfileStringW(L"Dashboard",L"Selected",n,f.c_str());}
static void LoadSettings(){auto f=SettingsFile();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Blades",L"",b,32768,f.c_str());gDashPaths[0]=b;GetPrivateProfileStringW(L"Dashboard",L"NXE",L"",b,32768,f.c_str());gDashPaths[1]=b;GetPrivateProfileStringW(L"Dashboard",L"Metro",L"",b,32768,f.c_str());gDashPaths[2]=b;gDashIndex=GetPrivateProfileIntW(L"Dashboard",L"Selected",0,f.c_str());GetPrivateProfileStringW(L"Launcher",L"Xenia",L"",b,32768,f.c_str());if(gXenia&&b[0])SetWindowTextW(gXenia,b);GetPrivateProfileStringW(L"Launcher",L"LastGame",L"",b,32768,f.c_str());if(gGame&&b[0])SetWindowTextW(gGame,b);if(gDashIndex<0||gDashIndex>2)gDashIndex=0;}
static std::wstring PathFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring p=root;p+=L"\\AllianceX360\\Emulator\\xenia-path.txt";return p;}
static void Detect(){std::wifstream f(PathFile());std::wstring p;if(f&&std::getline(f,p)&&!p.empty()&&GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES){if(Text(gXenia)!=p)SetWindowTextW(gXenia,p.c_str());}}
static std::wstring Browse(HWND owner,const wchar_t*filter,const wchar_t*title){wchar_t p[MAX_PATH]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=owner;o.lpstrFile=p;o.nMaxFile=MAX_PATH;o.lpstrFilter=filter;o.lpstrTitle=title;o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;return GetOpenFileNameW(&o)?p:L"";}
static HWND Make(HWND parent,const wchar_t*cls,const wchar_t*txt,DWORD style,int id,int x,int y,int w,int h){HWND q=CreateWindowW(cls,txt,style,x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);if(gFont)SendMessageW(q,WM_SETFONT,(WPARAM)gFont,TRUE);return q;}
static bool ExistingFile(const std::wstring&p){DWORD a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)==0;}
static std::wstring QuoteWindowsArg(const std::wstring&arg){std::wstring out=L"\"";size_t slashes=0;for(wchar_t ch:arg){if(ch==L'\\\\'){++slashes;continue;}if(ch==L'\"'){out.append(slashes*2+1,L'\\\\');out+=L'\"';slashes=0;continue;}out.append(slashes,L'\\\\');slashes=0;out+=ch;}out.append(slashes*2,L'\\\\');out+=L'\"';return out;}
static bool LaunchXenia(const std::wstring&exe,const std::wstring&target,const wchar_t*label){
 if(!ExistingFile(exe)){Status(L"Select a valid Xenia executable first.");return false;}
 if(!ExistingFile(target)){Status(L"Selected target file does not exist.");return false;}
 std::wstring command=QuoteWindowsArg(exe)+L" "+QuoteWindowsArg(target);
 std::vector<wchar_t>mutableCommand(command.begin(),command.end());mutableCommand.push_back(0);
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
 std::wstring cwd=std::filesystem::path(exe).parent_path().wstring();
 if(!CreateProcessW(exe.c_str(),mutableCommand.data(),nullptr,nullptr,FALSE,0,nullptr,cwd.empty()?nullptr:cwd.c_str(),&si,&pi)){
  DWORD error=GetLastError();wchar_t msg[160]{};swprintf_s(msg,L"CreateProcess failed (Win32 %lu). Check Xenia build and permissions.",error);Status(msg);return false;
 }
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);Status(label);return true;
}

static void Run(){LaunchXenia(Text(gXenia),Text(gGame),L"Xenia launched game process.");SaveSettings();}
static void SaveDashPath(){if(gDashPath&&gDashIndex>=0&&gDashIndex<3){gDashPaths[gDashIndex]=Text(gDashPath);SaveSettings();}}
static void SelectDash(int i){if(i<0||i>2)return;gDashIndex=i;SendMessageW(gDashCombo,CB_SETCURSEL,i,0);SetWindowTextW(gDashPath,gDashPaths[i].c_str());}
static void LaunchDashboard(){std::wstring dash=Text(gDashPath);auto dot=dash.find_last_of(L'.');if(dot==std::wstring::npos||_wcsicmp(dash.c_str()+dot,L".xex")!=0){Status(L"Choose a dashboard .xex file.");return;}LaunchXenia(Text(gXenia),dash,L"Xenia started with dashboard XEX; actual boot depends on kernel/XAM/XUI support and system files.");SaveDashPath();SaveSettings();}
static std::wstring Base64(const std::wstring&s){DWORD n=0;const BYTE*p=reinterpret_cast<const BYTE*>(s.data());DWORD bytes=(DWORD)(s.size()*sizeof(wchar_t));CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n);std::wstring o(n,L'\0');CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,o.data(),&n);if(n)o.resize(n-1);return o;}
static void SpawnPS(const std::wstring&script){std::wstring wrapped=L"try {\r\n"+script+L"\r\n} catch { Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red } finally { Write-Host 'Finished.'; Read-Host 'Press Enter to close' }";std::wstring cmd=L"powershell.exe -NoExit -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+Base64(wrapped);std::vector<wchar_t>b(cmd.begin(),cmd.end());b.push_back(0);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(nullptr,b.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}else Status(L"PowerShell could not be started.");}
static void Download(){std::wstring ps=LR"PS($ErrorActionPreference='Stop'
$d=Join-Path $env:LOCALAPPDATA 'AllianceX360\Emulator';New-Item -ItemType Directory -Force -Path $d|Out-Null
$r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://api.github.com/repos/xenia-canary/xenia-canary/releases/latest'
$a=$r.assets|Where-Object {$_.name -match '\.7z$'}|Select-Object -First 1
if(!$a){throw 'No 7z asset in latest Canary release'}
$p=Join-Path $d $a.name;Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $p
$z=Get-Command 7z.exe -ErrorAction SilentlyContinue;if(!$z){$z=Get-Command 7z -ErrorAction SilentlyContinue}
if(!$z){$zexe=Join-Path $d '7zr.exe';Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://www.7-zip.org/a/7zr.exe' -OutFile $zexe;$z=[pscustomobject]@{Source=$zexe}}
& $z.Source x $p ('-o'+$d) -y;if($LASTEXITCODE){throw '7zr extraction failed'}
$e=Get-ChildItem $d -Recurse -Filter '*.exe'|Where-Object {$_.Name -match '^xenia.*\.exe$'}|Select-Object -First 1
if(!$e){throw 'xenia executable not found'};Set-Content (Join-Path $d 'xenia-path.txt') $e.FullName;Write-Host 'Installed:' $e.FullName
)PS";SpawnPS(ps);Status(L"Xenia Canary download started in PowerShell.");}
static void SelfUpdate(){wchar_t p[MAX_PATH]{};GetModuleFileNameW(nullptr,p,MAX_PATH);std::wstring app=p,quote;for(wchar_t c:app){if(c==L'\'')quote+=L"''";else quote+=c;}std::wstring ps=L"$ErrorActionPreference='Stop'\n$app='"+quote+L"'\n$procId="+std::to_wstring(GetCurrentProcessId())+L"\n";ps+=LR"PS($r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://api.github.com/repos/y59wzc447w-bit/AllianceX360/releases/latest'
$a=$r.assets|Where-Object name -eq 'AllianceX360.exe'|Select-Object -First 1
if(!$a){throw 'Latest release has no AllianceX360.exe asset'}
$tmp=Join-Path $env:TEMP ('AllianceX360-'+[guid]::NewGuid().ToString()+'.exe')
Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $tmp
Write-Host ('Release found: '+$r.tag_name);$yes=Read-Host 'Install update now? [Y/N]'
if($yes -notmatch '^(Y|y)$'){Remove-Item $tmp -Force;return}
Stop-Process -Id $procId -Force;Start-Sleep -Seconds 2
$backup=$app+'.old';if(Test-Path $backup){Remove-Item $backup -Force};Copy-Item $app $backup -Force
try{Copy-Item $tmp $app -Force;Remove-Item $tmp -Force;Start-Process $app}catch{Copy-Item $backup $app -Force;throw}
)PS";SpawnPS(ps);Status(L"Update check started in PowerShell.");}

static std::wstring UserDocs(){wchar_t p[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,p);return p;}
static std::wstring SavesRoot(){std::wstring p=UserDocs()+L"\\\\Xenia\\\\content";CreateDirectoryW((UserDocs()+L"\\\\Xenia").c_str(),nullptr);return p;}
static std::wstring LocalRoot(){wchar_t p[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,p);std::wstring d=p+std::wstring(L"\\\\AllianceX360");CreateDirectoryW(d.c_str(),nullptr);return d;}
static void OpenSaves(){auto p=SavesRoot();CreateDirectoryW(p.c_str(),nullptr);ShellExecuteW(nullptr,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL);Status(L"Opened Xenia content/save directory (if Xenia uses a custom user directory, use that path instead).");}
static void BackupSaves(){namespace fs=std::filesystem;auto src=fs::path(SavesRoot());if(!fs::exists(src)){Status(L"Xenia save folder does not exist yet. Launch a game and save once first.");return;}auto dst=fs::path(LocalRoot()+L"\\\\SaveBackups");fs::create_directories(dst);SYSTEMTIME t{};GetLocalTime(&t);wchar_t name[80]{};swprintf_s(name,L"Xenia-saves-%04u%02u%02u-%02u%02u%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);auto backup=dst/name;try{fs::copy(src,backup,fs::copy_options::recursive|fs::copy_options::overwrite_existing);Status(L"Save backup created in %LOCALAPPDATA%\\AllianceX360\\SaveBackups.");ShellExecuteW(nullptr,L"open",dst.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}catch(...){Status(L"Backup failed: check disk space and permissions.");}}
static bool CreateShortcut(const std::wstring&link,const std::wstring&target){HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);IShellLinkW*sl=nullptr;if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))){if(SUCCEEDED(init))CoUninitialize();return false;}sl->SetPath(target.c_str());sl->SetDescription(L"AllianceX360 launcher");IPersistFile*pf=nullptr;bool ok=false;if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ok=SUCCEEDED(pf->Save(link.c_str(),TRUE));pf->Release();}sl->Release();if(SUCCEEDED(init))CoUninitialize();return ok;}
static void InstallLauncher(){wchar_t src[MAX_PATH]{};GetModuleFileNameW(nullptr,src,MAX_PATH);std::wstring dir=LocalRoot()+L"\\\\App";CreateDirectoryW(dir.c_str(),nullptr);std::wstring dst=dir+L"\\\\AllianceX360.exe";if(!CopyFileW(src,dst.c_str(),FALSE)&&GetLastError()!=ERROR_FILE_EXISTS){Status(L"Install copy failed.");return;}wchar_t desktop[MAX_PATH]{},start[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_DESKTOPDIRECTORY,nullptr,SHGFP_TYPE_CURRENT,desktop);SHGetFolderPathW(nullptr,CSIDL_PROGRAMS,nullptr,SHGFP_TYPE_CURRENT,start);std::wstring folder=std::wstring(start)+L"\\\\AllianceX360";CreateDirectoryW(folder.c_str(),nullptr);bool a=CreateShortcut(std::wstring(desktop)+L"\\\\AllianceX360.lnk",dst),b=CreateShortcut(folder+L"\\\\AllianceX360.lnk",dst);Status(a&&b?L"Installed locally; desktop and Start-menu shortcuts created.":L"Copied app; one or more shortcuts could not be created.");}
static void Rounded(HDC dc,int x,int y,int w,int h,int r,COLORREF c){HBRUSH b=CreateSolidBrush(c);HPEN p=CreatePen(PS_SOLID,1,c);auto ob=SelectObject(dc,b);auto op=SelectObject(dc,p);RoundRect(dc,x,y,x+w,y+h,r,r);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(b);DeleteObject(p);}
static void Gradient(HDC dc,RECT r,COLORREF top,COLORREF bottom){for(int y=r.top;y<r.bottom;y++){double t=(double)(y-r.top)/(((r.bottom-r.top)>1?(r.bottom-r.top):1));COLORREF c=RGB((BYTE)(GetRValue(top)*(1-t)+GetRValue(bottom)*t),(BYTE)(GetGValue(top)*(1-t)+GetGValue(bottom)*t),(BYTE)(GetBValue(top)*(1-t)+GetBValue(bottom)*t));HPEN p=CreatePen(PS_SOLID,1,c);auto old=SelectObject(dc,p);MoveToEx(dc,r.left,y,nullptr);LineTo(dc,r.right,y);SelectObject(dc,old);DeleteObject(p);}}
static void Label(HDC dc,int x,int y,const wchar_t*s,COLORREF c,HFONT f){SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);auto old=SelectObject(dc,f);TextOutW(dc,x,y,s,(int)wcslen(s));SelectObject(dc,old);}
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
case WM_KEYDOWN:if(w==VK_ESCAPE||w==VK_F4){gSettingsPage=!gSettingsPage;EnumChildWindows(h,[](HWND q,LPARAM show)->BOOL{ShowWindow(q,(int)show);return TRUE;},gSettingsPage?SW_SHOW:SW_HIDE);SetWindowPos(h,nullptr,0,0,gSettingsPage?720:1280,gSettingsPage?710:760,SWP_NOMOVE|SWP_NOZORDER);InvalidateRect(h,nullptr,TRUE);return 0;}if(w==VK_F5){BackupSaves();return 0;}if(w==VK_F6){OpenSaves();return 0;}if(w==VK_F7){InstallLauncher();return 0;}if(w==VK_F1){gDashIndex=(gDashIndex+1)%3;SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}if(w==VK_F2){auto p=Browse(h,L"Executable (*.exe)\\0*.exe\\0All files\\0*.*\\0\\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}if(w==VK_F3){auto p=Browse(h,L"Game files\\0*.xex;*.iso;*.xcp\\0All files\\0*.*\\0\\0",L"Select game");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}break;
case WM_CREATE:
 gFont=CreateFontW(17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_NATURAL_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 gTitle=CreateFontW(30,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 Make(h,L"STATIC",L"DASHBOARD PROFILE",WS_CHILD|WS_VISIBLE,0,36,100,260,22);
 gDashCombo=Make(h,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST|WS_VSCROLL,ID_DASHCOMBO,36,124,628,180);
 SendMessageW(gDashCombo,CB_ADDSTRING,0,(LPARAM)L"Blades · 2005");SendMessageW(gDashCombo,CB_ADDSTRING,0,(LPARAM)L"NXE · 2008");SendMessageW(gDashCombo,CB_ADDSTRING,0,(LPARAM)L"Metro · 2011");
 Make(h,L"STATIC",L"LOCAL DASHBOARD XEX (user-provided files)",WS_CHILD|WS_VISIBLE,0,36,158,420,22);
 gDashPath=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,36,184,500,34);
 Make(h,L"BUTTON",L"Browse XEX",WS_CHILD|WS_VISIBLE,ID_DASHBROWSE,552,184,112,34);
 Make(h,L"BUTTON",L"▶  BOOT SELECTED DASHBOARD",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_DASHRUN,36,230,628,42);
 Make(h,L"STATIC",L"XENIA EXECUTABLE",WS_CHILD|WS_VISIBLE,0,36,286,220,22);
 gXenia=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,36,312,500,34);
 Make(h,L"BUTTON",L"Browse",WS_CHILD|WS_VISIBLE,ID_BX,552,312,112,34);
 Make(h,L"STATIC",L"GAME FILE  ·  XEX / ISO / XCP",WS_CHILD|WS_VISIBLE,0,36,364,300,22);
 gGame=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,36,390,500,34);
 Make(h,L"BUTTON",L"Browse",WS_CHILD|WS_VISIBLE,ID_BG,552,390,112,34);
 Make(h,L"BUTTON",L"DOWNLOAD XENIA CANARY",WS_CHILD|WS_VISIBLE,ID_DL,36,450,628,38);
 Make(h,L"BUTTON",L"▶   LAUNCH GAME",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,36,500,628,42);
 Make(h,L"BUTTON",L"CHECK FOR ALLIANCEX360 UPDATE",WS_CHILD|WS_VISIBLE,ID_UPDATE,36,554,628,36);
 gStatus=Make(h,L"STATIC",L"Ready · Choose a dashboard profile or game",WS_CHILD|WS_VISIBLE,0,36,602,628,26);
 LoadSettings();SelectDash(gDashIndex);SetTimer(h,ID_TIMER,1500,nullptr);return 0;
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);
 HBRUSH bg=CreateSolidBrush(RGB(16,19,27));FillRect(dc,&r,bg);DeleteObject(bg);
 SetBkMode(dc,TRANSPARENT);
 Label(dc,36,28,L"ALLIANCEX360",RGB(242,246,252),gTitle);
 Label(dc,36,66,L"Xenia launcher  ·  Configure paths and launch locally",RGB(155,170,190),gFont);
 HPEN line=CreatePen(PS_SOLID,1,RGB(43,51,65));auto old=SelectObject(dc,line);MoveToEx(dc,36,91,nullptr);LineTo(dc,690,91);SelectObject(dc,old);DeleteObject(line);
 if(gSettingsPage)Label(dc,36,690,L"Settings view  ·  ESC / F4 to return",RGB(155,170,190),gFont);
 EndPaint(h,&ps);return 0;}
case WM_TIMER:if(w==ID_TIMER)Detect();else if(w==ID_TIMER+1){gTileAnim+=(gTile-gTileAnim)*0.28f;if(std::fabs(gTile-gTileAnim)<0.02f){gTileAnim=(float)gTile;KillTimer(h,ID_TIMER+1);}InvalidateRect(h,nullptr,FALSE);}return 0;
case WM_COMMAND:
 if(LOWORD(w)==ID_DASHCOMBO&&HIWORD(w)==CBN_SELCHANGE){SaveDashPath();SelectDash((int)SendMessageW(gDashCombo,CB_GETCURSEL,0,0));SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}
 if(LOWORD(w)==ID_DASHBROWSE){auto p=Browse(h,L"Dashboard executable (*.xex)\0*.xex\0All files\0*.*\0\0",L"Select extracted dashboard XEX");if(!p.empty()){SetWindowTextW(gDashPath,p.c_str());gDashPaths[gDashIndex]=p;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_DASHRUN){SaveDashPath();LaunchDashboard();return 0;}
 if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
 if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Select game");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
 if(LOWORD(w)==ID_RUN){Run();return 0;}if(LOWORD(w)==ID_DL){Download();return 0;}if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;}break;
case WM_DESTROY:SaveDashPath();SaveSettings();KillTimer(h,ID_TIMER);KillTimer(h,ID_TIMER+1);if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360BladeUI";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,1280,760,nullptr,nullptr,i,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
