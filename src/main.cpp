#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <string>
#include <algorithm>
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
static bool gSettingsPage=false;
static HFONT gFont=nullptr,gTitle=nullptr;
enum { ID_BX=101,ID_BG=102,ID_RUN=103,ID_DL=104,ID_TIMER=105,ID_UPDATE=106,ID_DASHCOMBO=107,ID_DASHBROWSE=108,ID_DASHRUN=109,ID_GAMEADD=110,ID_GAMEPLAY=111,ID_GAMEDEL=112,ID_DASHADD=113,ID_DASHPLAY=114,ID_DASHDEL=115,ID_TABGAMES=116,ID_TABDASH=117,ID_TABTOOLS=118,ID_BACK=119 };
static std::vector<std::wstring> gGames,gDashboards;
static bool gDashboardTab=false,gToolsTab=false;
static int gSelectedGame=-1,gSelectedDash=-1;
static std::wstring gLastXenia;
static std::wstring Text(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(n);return s;}
static void Status(const wchar_t*s){if(gStatus)SetWindowTextW(gStatus,s);}
static std::wstring SettingsFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring dir=root;dir+=L"\\AllianceX360";CreateDirectoryW(dir.c_str(),nullptr);return dir+L"\\dashboard.ini";}
static void SaveSettings(){auto f=SettingsFile();WritePrivateProfileStringW(L"Dashboard",L"Blades",gDashPaths[0].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"NXE",gDashPaths[1].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"Metro",gDashPaths[2].c_str(),f.c_str());if(gXenia)WritePrivateProfileStringW(L"Launcher",L"Xenia",Text(gXenia).c_str(),f.c_str());if(gGame)WritePrivateProfileStringW(L"Launcher",L"LastGame",Text(gGame).c_str(),f.c_str());wchar_t n[8]{};wsprintfW(n,L"%d",gDashIndex);WritePrivateProfileStringW(L"Dashboard",L"Selected",n,f.c_str());wsprintfW(n,L"%d",(int)gGames.size());WritePrivateProfileStringW(L"Library",L"GameCount",n,f.c_str());for(size_t i=0;i<gGames.size();++i){wchar_t k[32]{};wsprintfW(k,L"Game%u",(unsigned)i);WritePrivateProfileStringW(L"Library",k,gGames[i].c_str(),f.c_str());}wsprintfW(n,L"%d",(int)gDashboards.size());WritePrivateProfileStringW(L"Library",L"DashCount",n,f.c_str());for(size_t i=0;i<gDashboards.size();++i){wchar_t k[32]{};wsprintfW(k,L"Dash%u",(unsigned)i);WritePrivateProfileStringW(L"Library",k,gDashboards[i].c_str(),f.c_str());}}
static bool ExistingFile(const std::wstring&p);
static void LoadSettings(){auto f=SettingsFile();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Blades",L"",b,32768,f.c_str());gDashPaths[0]=b;GetPrivateProfileStringW(L"Dashboard",L"NXE",L"",b,32768,f.c_str());gDashPaths[1]=b;GetPrivateProfileStringW(L"Dashboard",L"Metro",L"",b,32768,f.c_str());gDashPaths[2]=b;gDashIndex=GetPrivateProfileIntW(L"Dashboard",L"Selected",0,f.c_str());GetPrivateProfileStringW(L"Launcher",L"Xenia",L"",b,32768,f.c_str());if(gXenia&&b[0])SetWindowTextW(gXenia,b);GetPrivateProfileStringW(L"Launcher",L"LastGame",L"",b,32768,f.c_str());if(gGame&&b[0])SetWindowTextW(gGame,b);if(gDashIndex<0||gDashIndex>2)gDashIndex=0;int gc=GetPrivateProfileIntW(L"Library",L"GameCount",0,f.c_str());for(int i=0;i<gc&&i<256;i++){wchar_t k[32]{};wsprintfW(k,L"Game%d",i);GetPrivateProfileStringW(L"Library",k,L"",b,32768,f.c_str());if(b[0]&&ExistingFile(b))gGames.emplace_back(b);}int dc=GetPrivateProfileIntW(L"Library",L"DashCount",0,f.c_str());for(int i=0;i<dc&&i<256;i++){wchar_t k[32]{};wsprintfW(k,L"Dash%d",i);GetPrivateProfileStringW(L"Library",k,L"",b,32768,f.c_str());if(b[0]&&ExistingFile(b))gDashboards.emplace_back(b);}}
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

static bool LaunchStandaloneDashboard(){
 wchar_t module[MAX_PATH]{};if(!GetModuleFileNameW(nullptr,module,MAX_PATH)){Status(L"Could not resolve launcher location.");return false;}
 std::filesystem::path dashboard=std::filesystem::path(module).parent_path()/L"AllianceDashboard.exe";
 if(!ExistingFile(dashboard.wstring())){Status(L"AllianceDashboard.exe is missing. Download the latest paired release or place it beside AllianceX360.exe.");MessageBoxW(nullptr,L"AllianceDashboard.exe was not found next to AllianceX360.exe.",L"AllianceX360",MB_ICONWARNING);return false;}
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};std::wstring exe=dashboard.wstring(),cmd=QuoteWindowsArg(exe);std::vector<wchar_t>mutableCmd(cmd.begin(),cmd.end());mutableCmd.push_back(0);
 if(!CreateProcessW(exe.c_str(),mutableCmd.data(),nullptr,nullptr,FALSE,0,nullptr,dashboard.parent_path().c_str(),&si,&pi)){DWORD e=GetLastError();wchar_t msg[128]{};swprintf_s(msg,L"Dashboard launch failed (Win32 %lu).",e);Status(msg);return false;}
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);Status(L"AllianceDashboard launched.");return true;
}
static void Run(){LaunchStandaloneDashboard();SaveSettings();}
static void SaveDashPath(){if(gDashPath&&gDashIndex>=0&&gDashIndex<3){gDashPaths[gDashIndex]=Text(gDashPath);SaveSettings();}}
static void SelectDash(int i){if(i<0||i>2)return;gDashIndex=i;if(gDashCombo)SendMessageW(gDashCombo,CB_SETCURSEL,i,0);}
static void LaunchDashboard(){std::wstring dash=(gSelectedDash>=0&&gSelectedDash<(int)gDashboards.size())?gDashboards[gSelectedDash]:L"";if(!ExistingFile(dash)){Status(L"Select a dashboard executable/XEX.");return;}LaunchXenia(Text(gXenia),dash,L"Dashboard launch requested in Xenia (compatibility is not guaranteed).");SaveDashPath();SaveSettings();}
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
static void AddPath(std::vector<std::wstring>&v,const std::wstring&p){if(ExistingFile(p)&&std::find(v.begin(),v.end(),p)==v.end())v.push_back(p);}
static void RefreshList(HWND list,const std::vector<std::wstring>&items){SendMessageW(list,LB_RESETCONTENT,0,0);for(const auto&p:items)SendMessageW(list,LB_ADDSTRING,0,(LPARAM)p.c_str());}
static void SetTab(HWND h,int tab){ShowWindow(gGame,tab==0?SW_SHOW:SW_HIDE);ShowWindow(gDashCombo,tab==1?SW_SHOW:SW_HIDE);int ids[]={ID_GAMEADD,ID_RUN,ID_GAMEDEL,ID_DASHADD,ID_DASHRUN,ID_DASHDEL,ID_DL,ID_GAMEPLAY+100,ID_GAMEPLAY+101,ID_GAMEPLAY+102,ID_UPDATE};for(int id:ids){HWND q=GetDlgItem(h,id);if(q)ShowWindow(q,SW_HIDE);}int sets[3][4]={{ID_GAMEADD,ID_RUN,ID_GAMEDEL,-1},{ID_DASHADD,ID_DASHRUN,ID_DASHDEL,-1},{ID_DL,ID_GAMEPLAY+100,ID_GAMEPLAY+101,ID_GAMEPLAY+102}};for(int id:sets[tab])if(id!=-1){HWND q=GetDlgItem(h,id);if(q)ShowWindow(q,SW_SHOW);}if(tab==2){HWND q=GetDlgItem(h,ID_UPDATE);if(q)ShowWindow(q,SW_SHOW);}}
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
case WM_KEYDOWN:if(w==VK_ESCAPE||w==VK_F4){gSettingsPage=!gSettingsPage;InvalidateRect(h,nullptr,TRUE);return 0;}if(w==VK_F5){BackupSaves();return 0;}if(w==VK_F6){OpenSaves();return 0;}if(w==VK_F7){InstallLauncher();return 0;}if(w==VK_F2){auto p=Browse(h,L"Executable (*.exe)\\0*.exe\\0All files\\0*.*\\0\\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}if(w==VK_F3){auto p=Browse(h,L"Game files\\0*.xex;*.iso;*.xcp\\0All files\\0*.*\\0\\0",L"Add game");if(!p.empty()){AddPath(gGames,p);RefreshList(gGame,gGames);SaveSettings();}return 0;}break;
case WM_CREATE:
 gFont=CreateFontW(16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_NATURAL_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");gTitle=CreateFontW(29,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 Make(h,L"BUTTON",L"GAMES",WS_CHILD|WS_VISIBLE,ID_TABGAMES,28,102,100,34);Make(h,L"BUTTON",L"DASHBOARDS",WS_CHILD|WS_VISIBLE,ID_TABDASH,136,102,130,34);Make(h,L"BUTTON",L"TOOLS",WS_CHILD|WS_VISIBLE,ID_TABTOOLS,274,102,90,34);
 Make(h,L"STATIC",L"XENIA EXECUTABLE",WS_CHILD|WS_VISIBLE,0,28,158,180,22);gXenia=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,28,184,510,32);Make(h,L"BUTTON",L"Browse",WS_CHILD|WS_VISIBLE,ID_BX,548,184,100,32);
 Make(h,L"STATIC",L"LIBRARY",WS_CHILD|WS_VISIBLE,0,28,236,200,22);gGame=Make(h,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|LBS_NOTIFY|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,ID_GAMEPLAY,28,262,620,245);
 Make(h,L"BUTTON",L"+ ADD GAME",WS_CHILD|WS_VISIBLE,ID_GAMEADD,28,520,190,38);Make(h,L"BUTTON",L"▶ PLAY",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_RUN,228,520,190,38);Make(h,L"BUTTON",L"REMOVE",WS_CHILD|WS_VISIBLE,ID_GAMEDEL,428,520,190,38);
 gDashCombo=Make(h,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|LBS_NOTIFY|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,ID_DASHCOMBO,28,262,620,245);
 Make(h,L"BUTTON",L"+ ADD DASHBOARD",WS_CHILD|WS_VISIBLE,ID_DASHADD,28,520,190,38);Make(h,L"BUTTON",L"▶ BOOT",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,ID_DASHRUN,228,520,190,38);Make(h,L"BUTTON",L"REMOVE",WS_CHILD|WS_VISIBLE,ID_DASHDEL,428,520,190,38);
 Make(h,L"BUTTON",L"DOWNLOAD XENIA",WS_CHILD|WS_VISIBLE,ID_DL,28,262,190,38);Make(h,L"BUTTON",L"OPEN SAVES",WS_CHILD|WS_VISIBLE,ID_GAMEPLAY+100,228,262,190,38);Make(h,L"BUTTON",L"BACKUP SAVES",WS_CHILD|WS_VISIBLE,ID_GAMEPLAY+101,28,314,190,38);Make(h,L"BUTTON",L"INSTALL SHORTCUT",WS_CHILD|WS_VISIBLE,ID_GAMEPLAY+102,228,314,190,38);Make(h,L"BUTTON",L"CHECK UPDATE",WS_CHILD|WS_VISIBLE,ID_UPDATE,428,314,190,38);
 gStatus=Make(h,L"STATIC",L"Ready · Add games or dashboard XEX files to your library",WS_CHILD|WS_VISIBLE,0,28,590,620,30);
 LoadSettings();RefreshList(gGame,gGames);RefreshList(gDashCombo,gDashboards);SetTab(h,0);SetTimer(h,ID_TIMER,1500,nullptr);return 0;
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);HBRUSH bg=CreateSolidBrush(RGB(16,19,27));FillRect(dc,&r,bg);DeleteObject(bg);SetBkMode(dc,TRANSPARENT);Label(dc,28,25,L"ALLIANCEX360",RGB(242,246,252),gTitle);Label(dc,28,65,L"Your library · Games, dashboards and utilities",RGB(155,170,190),gFont);HPEN p=CreatePen(PS_SOLID,1,RGB(43,51,65));auto old=SelectObject(dc,p);MoveToEx(dc,28,88,nullptr);LineTo(dc,648,88);SelectObject(dc,old);DeleteObject(p);if(gSettingsPage)Label(dc,28,650,L"F4 / ESC closes · F5 backup · F6 saves · F7 install",RGB(155,170,190),gFont);EndPaint(h,&ps);return 0;}
case WM_TIMER:if(w==ID_TIMER)Detect();return 0;
case WM_COMMAND:
 if(LOWORD(w)==ID_TABGAMES){SetTab(h,0);return 0;}if(LOWORD(w)==ID_TABDASH){SetTab(h,1);return 0;}if(LOWORD(w)==ID_TABTOOLS){SetTab(h,2);return 0;}
 if(LOWORD(w)==ID_GAMEADD){auto p=Browse(h,L"Games\\0*.xex;*.iso;*.xcp\\0All files\\0*.*\\0\\0",L"Add game");if(!p.empty()){AddPath(gGames,p);RefreshList(gGame,gGames);SaveSettings();Status(L"Game added to persistent library.");}return 0;}
 if(LOWORD(w)==ID_GAMEPLAY&&HIWORD(w)==LBN_SELCHANGE){gSelectedGame=(int)SendMessageW(gGame,LB_GETCURSEL,0,0);return 0;}
 if(LOWORD(w)==ID_GAMEDEL){int i=(int)SendMessageW(gGame,LB_GETCURSEL,0,0);if(i>=0&&i<(int)gGames.size()){gGames.erase(gGames.begin()+i);RefreshList(gGame,gGames);gSelectedGame=-1;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_RUN){int i=(int)SendMessageW(gGame,LB_GETCURSEL,0,0);if(i<0||i>=(int)gGames.size()){Status(L"Select a game in your library.");return 0;}gSelectedGame=i;LaunchXenia(Text(gXenia),gGames[i],L"Launching selected title in Xenia.");SaveSettings();return 0;}
 if(LOWORD(w)==ID_DASHCOMBO&&HIWORD(w)==LBN_SELCHANGE){gSelectedDash=(int)SendMessageW(gDashCombo,LB_GETCURSEL,0,0);return 0;}
 if(LOWORD(w)==ID_DASHADD){auto p=Browse(h,L"Dashboard XEX\\0*.xex\\0All files\\0*.*\\0\\0",L"Add dashboard XEX");if(!p.empty()){AddPath(gDashboards,p);RefreshList(gDashCombo,gDashboards);SaveSettings();Status(L"Dashboard XEX saved in library.");}return 0;}
 if(LOWORD(w)==ID_DASHRUN){int i=(int)SendMessageW(gDashCombo,LB_GETCURSEL,0,0);if(i<0||i>=(int)gDashboards.size()){Status(L"Choose a dashboard from the library.");return 0;}gSelectedDash=i;LaunchXenia(Text(gXenia),gDashboards[i],L"Dashboard XEX launch requested; dashboard compatibility is not guaranteed.");return 0;}
 if(LOWORD(w)==ID_DASHDEL){int i=(int)SendMessageW(gDashCombo,LB_GETCURSEL,0,0);if(i>=0&&i<(int)gDashboards.size()){gDashboards.erase(gDashboards.begin()+i);RefreshList(gDashCombo,gDashboards);gSelectedDash=-1;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable\\0*.exe\\0All files\\0*.*\\0\\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}if(LOWORD(w)==ID_DL){Download();return 0;}if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;}
 if(LOWORD(w)==ID_GAMEPLAY+100){OpenSaves();return 0;}if(LOWORD(w)==ID_GAMEPLAY+101){BackupSaves();return 0;}if(LOWORD(w)==ID_GAMEPLAY+102){InstallLauncher();return 0;}break;
case WM_DESTROY:SaveSettings();KillTimer(h,ID_TIMER);if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360Native";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,700,700,nullptr,nullptr,i,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
