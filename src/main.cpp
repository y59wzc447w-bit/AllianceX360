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
#include <xinput.h>
#include <future>
#include "xex.h"
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
static HWND gXenia=nullptr,gGame=nullptr,gStatus=nullptr,gDashCombo=nullptr,gDashPath=nullptr;
static std::wstring gDashPaths[3];
static int gDashIndex=0;
static int gTile=0;
static constexpr UINT ControllerTimer=200;
static const int gTileCount=5;
static bool gSettingsPage=false;
static HFONT gFont=nullptr,gTitle=nullptr;
enum { ID_BX=101,ID_BG=102,ID_RUN=103,ID_DL=104,ID_TIMER=105,ID_UPDATE=106,ID_DASHCOMBO=107,ID_DASHBROWSE=108,ID_DASHRUN=109, ID_LIBRARY, ID_FOLDER, ID_REFRESH };
static std::wstring Text(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(n);return s;}
static void Status(const wchar_t* message){
 if(gStatus) SetWindowTextW(gStatus,message);
}
static std::wstring SettingsFile(bool writing=false){
 wchar_t root[MAX_PATH]{};
 SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);
 auto dir=std::wstring(root)+L"\\AllianceX360";
 CreateDirectoryW(dir.c_str(),nullptr);
 auto file=dir+L"\\dashboard-unicode.ini";
 if(!writing && GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES)return dir+L"\\dashboard.ini";
 if(writing){
 HANDLE handle=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(handle!=INVALID_HANDLE_VALUE){DWORD written;const wchar_t bom=0xfeff;WriteFile(handle,&bom,sizeof(bom),&written,nullptr);CloseHandle(handle);}
 }
 return file;
}
static void SaveSettings(){auto f=SettingsFile(true);WritePrivateProfileStringW(L"Dashboard",L"Blades",gDashPaths[0].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"NXE",gDashPaths[1].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"Metro",gDashPaths[2].c_str(),f.c_str());if(gXenia)WritePrivateProfileStringW(L"Launcher",L"Xenia",Text(gXenia).c_str(),f.c_str());if(gGame)WritePrivateProfileStringW(L"Launcher",L"LastGame",Text(gGame).c_str(),f.c_str());wchar_t n[8]{};wsprintfW(n,L"%d",gDashIndex);WritePrivateProfileStringW(L"Dashboard",L"Selected",n,f.c_str());}
static void LoadSettings(){auto f=SettingsFile();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Blades",L"",b,32768,f.c_str());gDashPaths[0]=b;GetPrivateProfileStringW(L"Dashboard",L"NXE",L"",b,32768,f.c_str());gDashPaths[1]=b;GetPrivateProfileStringW(L"Dashboard",L"Metro",L"",b,32768,f.c_str());gDashPaths[2]=b;gDashIndex=GetPrivateProfileIntW(L"Dashboard",L"Selected",0,f.c_str());GetPrivateProfileStringW(L"Launcher",L"Xenia",L"",b,32768,f.c_str());if(gXenia&&b[0])SetWindowTextW(gXenia,b);GetPrivateProfileStringW(L"Launcher",L"LastGame",L"",b,32768,f.c_str());if(gGame&&b[0])SetWindowTextW(gGame,b);if(gDashIndex<0||gDashIndex>2)gDashIndex=0;}
static std::wstring PathFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring p=root;p+=L"\\AllianceX360\\Emulator\\xenia-path.txt";return p;}
static void Detect(){
 if(!Text(gXenia).empty() || GetFocus()==gXenia)return;
 std::ifstream file(PathFile(),std::ios::binary);
 std::string bytes;
 if(!std::getline(file,bytes) || bytes.empty())return;
 if(bytes.back()=='\r')bytes.pop_back();
 if(bytes.starts_with("\xef\xbb\xbf"))bytes.erase(0,3);
 for(UINT page:{UINT(CP_UTF8),UINT(CP_ACP)}){
 int count=MultiByteToWideChar(page,MB_ERR_INVALID_CHARS,bytes.data(),(int)bytes.size(),nullptr,0);
 if(!count)continue;
 std::wstring path(count,L'\0');
 MultiByteToWideChar(page,MB_ERR_INVALID_CHARS,bytes.data(),(int)bytes.size(),path.data(),count);
 DWORD attr=GetFileAttributesW(path.c_str());
 if(attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY)){SetWindowTextW(gXenia,path.c_str());return;}
 }
}
static std::wstring Browse(HWND owner,const wchar_t*filter,const wchar_t*title){wchar_t p[32768]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=owner;o.lpstrFile=p;o.nMaxFile=32768;o.lpstrFilter=filter;o.lpstrTitle=title;o.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;return GetOpenFileNameW(&o)?p:L"";}
static HWND Make(HWND parent,const wchar_t*cls,const wchar_t*txt,DWORD style,int id,int x,int y,int w,int h){HWND q=CreateWindowW(cls,txt,style,x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);if(gFont)SendMessageW(q,WM_SETFONT,(WPARAM)gFont,TRUE);return q;}
static bool ExistingFile(const std::wstring&p){DWORD a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)==0;}
static std::wstring CommandLine(const std::wstring& exe,const std::wstring& file){
 return L"\""+exe+L"\" \""+file+L"\"";
}
static void Launch(const std::wstring& exe,const std::wstring& file,const wchar_t* success){
 auto command=CommandLine(exe,file);
 STARTUPINFOW startup{};startup.cb=sizeof(startup);
 PROCESS_INFORMATION process{};
 if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process)){
 Status(L"Launch failed. Verify executable and permissions.");return;}
 CloseHandle(process.hThread);CloseHandle(process.hProcess);Status(success);
}
static void Boot(bool dashboard){
 auto exe=Text(gXenia); std::filesystem::path path=Text(dashboard?gDashPath:gGame);
 if(auto error=xex::Resolve(path,dashboard)){Status(error);return;}
 if(!ExistingFile(exe)||!xex::Is(std::filesystem::path(exe).extension(),L".exe")){
     Status(L"Select the Xenia executable with F2.");return;
 }
 Launch(exe,path.native(),dashboard?L"Dashboard sent to Xenia. Boot support depends on the emulator.":L"Game sent to Xenia.");
}
static void SaveDashPath(){if(gDashPath&&gDashIndex>=0&&gDashIndex<3){gDashPaths[gDashIndex]=Text(gDashPath);SaveSettings();}}
static void SelectDash(int i){if(i<0||i>2)return;gDashIndex=i;SendMessageW(gDashCombo,CB_SETCURSEL,i,0);SetWindowTextW(gDashPath,gDashPaths[i].c_str());}
static void Run(){Boot(false);}
static void LaunchDashboard(){Boot(true);}
static std::wstring Base64(const std::wstring&s){DWORD n=0;const BYTE*p=reinterpret_cast<const BYTE*>(s.data());DWORD bytes=(DWORD)(s.size()*sizeof(wchar_t));if(!CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n))return {};std::wstring o(n,L'\0');if(!CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,o.data(),&n))return {};o.resize(n);return o;}
static bool SpawnPS(const std::wstring&script){std::wstring wrapped=L"try {\r\n"+script+L"\r\n} catch { Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red } finally { Write-Host 'Finished.'; Read-Host 'Press Enter to close' }";auto encoded=Base64(wrapped);if(encoded.empty()){Status(L"Cannot encode PowerShell command.");return false;}std::wstring cmd=L"powershell.exe -NoProfile -EncodedCommand "+encoded;std::vector<wchar_t>b(cmd.begin(),cmd.end());b.push_back(0);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(nullptr,b.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return true;}Status(L"PowerShell could not be started.");return false;}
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
if(!$e){throw 'xenia executable not found'};Set-Content (Join-Path $d 'xenia-path.txt') $e.FullName -Encoding UTF8;Write-Host 'Installed:' $e.FullName
)PS";if(SpawnPS(ps))Status(L"Xenia Canary download started in PowerShell.");}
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
)PS";if(SpawnPS(ps))Status(L"Update check started in PowerShell.");}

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
static constexpr RECT tiles[]={{-95,325,115,545},{70,270,370,560},{300,205,800,590},{790,270,1090,560},{1090,325,1300,545}};
static constexpr int paintOrder[]={0,4,1,3,2};
static int HitTile(POINT point){
 for(int layer=gTileCount-1;layer>=0;--layer){
 int slot=paintOrder[layer];
 if(PtInRect(&tiles[slot],point))return (gTile+slot-2+gTileCount)%gTileCount;
 }
 return -1;
}
static void ShowSettings(HWND window,bool visible){
 gSettingsPage=visible;
 EnumChildWindows(window,[](HWND child,LPARAM show)->BOOL{if(child!=gStatus)ShowWindow(child,(int)show);return TRUE;},visible?SW_SHOW:SW_HIDE);
 SetWindowPos(window,nullptr,0,0,visible?720:1280,760,SWP_NOMOVE|SWP_NOZORDER);
MoveWindow(gStatus,visible?36:320,visible?602:30,visible?628:730,26,TRUE);
 SetFocus(window);InvalidateRect(window,nullptr,TRUE);
}
static void Activate(HWND window){
 switch(gTile){
 case 0:if(MessageBoxW(window,L"Exit AllianceX360?",L"Power",MB_YESNO|MB_DEFBUTTON2)==IDYES)SendMessageW(window,WM_CLOSE,0,0);break;
 case 1:
    if(Text(gGame).empty()){
        ShowSettings(window,true);
        Status(L"Choose an XEX folder (F8), refresh your library or browse for a game (F3).");
    }else Run();
    break;
 case 2:SaveDashPath();LaunchDashboard();break;
 case 3:ShowSettings(window,true);break;
 case 4:Status(L"Social is a preview. Xbox Live is not connected.");break;
 }
}
static void PollController(HWND window){
 static WORD previous=0;XINPUT_STATE state{};
 if(XInputGetState(0,&state)!=ERROR_SUCCESS){previous=0;return;}
 WORD buttons=state.Gamepad.wButtons,pressed=buttons & ~previous;previous=buttons;
 if(GetForegroundWindow()!=window)return;
 if(gSettingsPage){if(pressed&XINPUT_GAMEPAD_B)ShowSettings(window,false);return;}
 if(pressed&XINPUT_GAMEPAD_DPAD_LEFT)SendMessageW(window,WM_KEYDOWN,VK_LEFT,0);
 else if(pressed&XINPUT_GAMEPAD_DPAD_RIGHT)SendMessageW(window,WM_KEYDOWN,VK_RIGHT,0);
 else if(pressed&XINPUT_GAMEPAD_A)Activate(window);
}
static HWND gLibrary=nullptr;
static std::filesystem::path libraryRoot;
static std::atomic_bool cancelScan=false;
static std::future<xex::Library> scan;
static xex::Library library;

static void StartScan(HWND window,const std::filesystem::path& folder){
    if(scan.valid()){Status(L"Scan already in progress.");return;}
    std::error_code error;
    if(!std::filesystem::is_directory(folder,error)){Status(L"Library folder unavailable. Choose a folder with F8.");return;}
    cancelScan=false;
    try {scan=std::async(std::launch::async,xex::Scan,folder,std::cref(cancelScan));}
    catch(const std::exception&){Status(L"Could not start folder scan.");return;}
    libraryRoot=folder;
    WritePrivateProfileStringW(L"Launcher",L"Library",folder.c_str(),SettingsFile(true).c_str());
    SendMessageW(gLibrary,CB_RESETCONTENT,0,0);
    ShowSettings(window,true);
    Status(L"Looking for default.xex files...");
}

static void ChooseLibrary(HWND window){
    if(scan.valid()){Status(L"Scan already in progress.");return;}
    auto init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(init)){Status(L"Folder picker unavailable.");return;}
    IFileOpenDialog* picker=nullptr;
    if(SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)))){
        picker->SetOptions(FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR);
        picker->SetTitle(L"Choose a folder containing extracted Xbox 360 games");
        IShellItem* item=nullptr;
        if(SUCCEEDED(picker->Show(window)) && SUCCEEDED(picker->GetResult(&item))){
            PWSTR path=nullptr;
            if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))){
                StartScan(window,path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
        picker->Release();
    }else Status(L"Could not open folder picker.");
    CoUninitialize();
}

static void SelectGame(){
    auto index=SendMessageW(gLibrary,CB_GETCURSEL,0,0);
    if(index<0 || static_cast<size_t>(index)>=library.games.size())return;
    SetWindowTextW(gGame,library.games[index].c_str());
    SaveSettings();
    Status(L"XEX selected. Press Launch Game to start Xenia.");
}

static void FinishScan(){
    if(!scan.valid() || scan.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try {library=scan.get();}
    catch(const std::exception&){Status(L"Folder scan failed.");return;}
    const auto current=Text(gGame);
    int selected=-1;
    for(const auto& path:library.games){
        auto label=path.parent_path().lexically_relative(libraryRoot);
        if(label==L".")label=libraryRoot.filename();
        if(label.empty())label=path.filename();
        auto index=SendMessageW(gLibrary,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if(index<0)break;
        if(xex::Is(path,current.c_str()))selected=static_cast<int>(index);
    }
    if(selected<0 && current.empty() && !library.games.empty())selected=0;
    SendMessageW(gLibrary,CB_SETCURSEL,selected,0);
    if(current.empty() && selected==0)SelectGame();
    auto message=L"Games found: "+std::to_wstring(library.games.size())+L". Invalid or inaccessible: "+std::to_wstring(library.skipped)+L". F3 selects other XEX files.";
    Status(message.c_str());
}
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
case WM_LBUTTONDOWN:{
 if(gSettingsPage)break;
 int pick=HitTile({GET_X_LPARAM(l),GET_Y_LPARAM(l)});
 if(pick<0)break;
 if(pick==gTile)Activate(h);
 else{gTile=pick;InvalidateRect(h,nullptr,FALSE);}return 0;
}
case WM_KEYDOWN:
 if((l&(1LL<<30)) && w!=VK_LEFT && w!=VK_RIGHT)return 0;
 switch(w){
 case VK_ESCAPE:if(gSettingsPage)ShowSettings(h,false);return 0;
 case VK_F4:ShowSettings(h,!gSettingsPage);return 0;
 case VK_F1:SaveDashPath();SelectDash((gDashIndex+1)%3);SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;
 case VK_F2:SendMessageW(h,WM_COMMAND,ID_BX,0);return 0;
 case VK_F3:SendMessageW(h,WM_COMMAND,ID_BG,0);return 0;
 case VK_F5:BackupSaves();return 0;
 case VK_F6:OpenSaves();return 0;
 case VK_F7:InstallLauncher();return 0;
 case VK_F8:ChooseLibrary(h);return 0;
 case VK_LEFT:case VK_RIGHT:if(!gSettingsPage){gTile=(gTile+(w==VK_RIGHT?1:gTileCount-1))%gTileCount;InvalidateRect(h,nullptr,FALSE);}return 0;
 case VK_RETURN:if(!gSettingsPage)Activate(h);return 0;
 }break;
case WM_DROPFILES:{
    auto drop=reinterpret_cast<HDROP>(w);
    wchar_t path[32768]{};
    auto count=DragQueryFileW(drop,0xffffffff,nullptr,0);
    DragQueryFileW(drop,0,path,32768);DragFinish(drop);
    if(count!=1){Status(L"Drop one game or folder at a time.");return 0;}
    std::filesystem::path file(path);
    std::error_code error;
    if(std::filesystem::is_directory(file,error)){StartScan(h,file);return 0;}
    bool dash=xex::Is(file.filename(),L"dash.xex");
    if(auto problem=xex::Resolve(file,dash)){Status(problem);return 0;}
    SetWindowTextW(dash?gDashPath:gGame,path);
    SaveDashPath();
    Status(dash?L"Dashboard selected for current profile.":L"Game selected. Use Game Library to launch.");return 0;
}
case WM_CREATE:
 DragAcceptFiles(h,TRUE);
 gFont=CreateFontW(17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_NATURAL_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 gTitle=CreateFontW(30,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 gLibrary=Make(h,L"COMBOBOX",L"",WS_CHILD|CBS_DROPDOWNLIST|WS_VSCROLL,ID_LIBRARY,36,62,390,260);
 Make(h,L"BUTTON",L"XEX Folder (F8)",WS_CHILD,ID_FOLDER,436,59,135,31);
 Make(h,L"BUTTON",L"Refresh",WS_CHILD,ID_REFRESH,578,59,86,31);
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
 {wchar_t folder[32768]{};GetPrivateProfileStringW(L"Launcher",L"Library",L"",folder,32768,SettingsFile().c_str());libraryRoot=folder;}
 LoadSettings();SelectDash(gDashIndex);ShowSettings(h,false);Detect();SetTimer(h,ID_TIMER,1500,nullptr);SetTimer(h,ControllerTimer,40,nullptr);return 0;
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);if(gSettingsPage){Gradient(dc,r,RGB(28,66,120),RGB(80,150,210));Label(dc,28,24,L"ALLIANCEX360 · SETTINGS",RGB(255,255,255),gTitle);Label(dc,28,665,L"F4/ESC Back · F5 Backup saves · F6 Open saves · F7 Install",RGB(255,255,255),gFont);EndPaint(h,&ps);return 0;}
 COLORREF top=RGB(75,125,18),mid=RGB(154,183,116),floor1=RGB(178,181,180),floor2=RGB(85,87,89),accent=RGB(190,235,48),tile=RGB(135,180,28);
 const wchar_t*edition=L"NXE · 2008";
 if(gDashIndex==0){top=RGB(15,62,125);mid=RGB(100,155,205);accent=RGB(95,190,255);tile=RGB(35,105,185);edition=L"BLADES · 2005";}
 else if(gDashIndex==2){top=RGB(18,24,31);mid=RGB(80,92,102);accent=RGB(0,175,220);tile=RGB(42,52,62);edition=L"METRO · 2011";}
 Gradient(dc,r,top,mid);RECT sky={0,0,r.right,(int)(r.bottom*.62)};Gradient(dc,sky,top,mid);RECT floor={0,(int)(r.bottom*.59),r.right,r.bottom};Gradient(dc,floor,floor1,floor2);
 HPEN ring=CreatePen(PS_SOLID,2,RGB(165,190,110));HBRUSH hollow=(HBRUSH)GetStockObject(NULL_BRUSH);auto oldp=SelectObject(dc,ring);auto oldb=SelectObject(dc,hollow);for(int i=0;i<11;i++){int x=(i*173+90)%r.right,y=300+(i*37)%180;Ellipse(dc,x,y,x+42+i%3*18,y+42+i%3*18);}SelectObject(dc,oldb);SelectObject(dc,oldp);DeleteObject(ring);
 const wchar_t* nav[]={L"Inside Xbox",L"Friends",L"Video & Music Marketplace",L"Game Marketplace",L"My Xbox"};for(int i=0;i<5;i++)Label(dc,34,28+i*29,nav[i],i==4?RGB(255,255,255):RGB(218,231,201),i==4?gTitle:gFont);Label(dc,18,164,L"■",RGB(255,255,255),gFont);
 Label(dc,r.right-255,40,L"AlliancePlayer",RGB(255,255,255),gTitle);Label(dc,r.right-255,78,L"1245  G",RGB(255,255,255),gFont);
 Rounded(dc,r.right-112,26,82,82,8,RGB(225,155,25));Ellipse(dc,r.right-99,39,r.right-43,95);Rounded(dc,r.right-96,70,50,27,15,RGB(35,105,190));Ellipse(dc,r.right-84,50,r.right-75,59);Ellipse(dc,r.right-65,50,r.right-56,59);
int selected=gTile;

 // NXE-style horizontal perspective carousel: central focus, receding neighbors.
for(int slot:paintOrder){
   int offset=slot-2; int i=(selected+offset+gTileCount)%gTileCount;
auto bounds=tiles[slot];int x=bounds.left,y=bounds.top,w=bounds.right-x,ht=bounds.bottom-y;





   COLORREF card=tile;if(gDashIndex==0)card=RGB(32,100,177);if(gDashIndex==2)card=RGB(38,48,58);
   // cast shadow and soft reflection
   Rounded(dc,x+10,y+ht+10,w,ht/5,12,RGB(55,62,60));
   RECT refl={x+4,y+ht+5,x+w-4,y+ht+ht/5};Gradient(dc,refl,RGB(155,165,155),RGB(82,86,86));
   Rounded(dc,x,y,w,ht,18,card);
   RECT gloss={x+3,y+3,x+w-3,y+ht/2};Gradient(dc,gloss,RGB(235,245,210),accent);
   HPEN edge=CreatePen(PS_SOLID,1,RGB(235,245,220));HBRUSH hollow=(HBRUSH)GetStockObject(NULL_BRUSH);auto ep=SelectObject(dc,edge);auto eb=SelectObject(dc,hollow);RoundRect(dc,x+1,y+1,x+w-1,y+ht-1,18,18);SelectObject(dc,eb);SelectObject(dc,ep);DeleteObject(edge);
   if(i==0){Label(dc,x+24,y+28,L"AL",RGB(255,255,255),gTitle);Label(dc,x+24,y+72,L"1245  G",RGB(255,255,255),gTitle);Label(dc,x+24,y+132,L"Latest Games",RGB(255,255,255),gFont);
     for(int k=0;k<4 && 24+k*66+58<w;k++){int gx=x+24+k*66;Rounded(dc,gx,y+170,58,58,5,RGB(65+k*27,95+k*20,35+k*15));Label(dc,gx+8,y+189,k==0?L"N":k==1?L"S":k==2?L"22":L"G",RGB(255,255,255),gTitle);}
     Label(dc,x+24,y+ht-42,L"Power",RGB(255,255,255),gTitle);
   }else if(i==1){int cx=x+w/2,cy=y+ht/2-18;Rounded(dc,cx-92,cy-48,184,102,24,RGB(225,232,218));Rounded(dc,cx-55,cy-14,40,19,4,card);Ellipse(dc,cx+32,cy-25,cx+53,cy-5);Ellipse(dc,cx+57,cy+3,cx+78,cy+23);Label(dc,x+22,y+ht-42,L"Game Library",RGB(255,255,255),gTitle);
   }else if(i==2){int cx=x+w/2,cy=y+ht/2-15;Ellipse(dc,cx-48,cy-48,cx+48,cy+48);Ellipse(dc,cx-18,cy-18,cx+18,cy+18);Label(dc,x+18,y+ht-42,L"Dashboard",RGB(255,255,255),gFont);
   }else if(i==3){int cx=x+w/2,cy=y+ht/2-15;Ellipse(dc,cx-50,cy-50,cx+50,cy+50);Ellipse(dc,cx-18,cy-18,cx+18,cy+18);Label(dc,x+18,y+ht-42,L"Settings",RGB(255,255,255),gTitle);
   }else{int cx=x+w/2,cy=y+ht/2-20;Ellipse(dc,cx-28,cy-55,cx+28,cy+1);Arc(dc,cx-68,cy,cx+68,cy+105,0,0,0,0);Label(dc,x+18,y+ht-42,L"Social",RGB(255,255,255),gTitle);}
   if(offset==0){HPEN sel=CreatePen(PS_SOLID,4,accent);HBRUSH nb=(HBRUSH)GetStockObject(NULL_BRUSH);auto op=SelectObject(dc,sel);auto ob=SelectObject(dc,nb);RoundRect(dc,x+2,y+2,x+w-2,y+ht-2,18,18);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(sel);}
 }
 Label(dc,34,r.bottom-58,L"Enter / A Select     ← → Navigate     F1 Dashboard style     F4 Settings  F5 Backup  F6 Saves  F7 Install  F8 XEX Folder",RGB(255,255,255),gFont);Label(dc,r.right-78,r.bottom-62,L"X",accent,gTitle);Label(dc,34,r.bottom-86,edition,RGB(255,255,255),gFont);
 EndPaint(h,&ps);return 0;}
case WM_TIMER:if(w==ID_TIMER)Detect();else if(w==ControllerTimer){FinishScan();PollController(h);}return 0;
case WM_COMMAND:
 if(LOWORD(w)==ID_FOLDER){ChooseLibrary(h);return 0;}
 if(LOWORD(w)==ID_REFRESH){if(libraryRoot.empty())ChooseLibrary(h);else StartScan(h,libraryRoot);return 0;}
 if(LOWORD(w)==ID_LIBRARY && HIWORD(w)==CBN_SELCHANGE){SelectGame();return 0;}
 if(reinterpret_cast<HWND>(l)==gGame && HIWORD(w)==EN_CHANGE){
    auto index=SendMessageW(gLibrary,CB_GETCURSEL,0,0);
    if(index>=0 && static_cast<size_t>(index)<library.games.size() && !xex::Is(library.games[index],Text(gGame).c_str()))
        SendMessageW(gLibrary,CB_SETCURSEL,-1,0);
    return 0;
 }
 if(LOWORD(w)==ID_DASHCOMBO&&HIWORD(w)==CBN_SELCHANGE){SaveDashPath();SelectDash((int)SendMessageW(gDashCombo,CB_GETCURSEL,0,0));SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}
 if(LOWORD(w)==ID_DASHBROWSE){auto p=Browse(h,L"Dashboard executable (*.xex)\0*.xex\0All files\0*.*\0\0",L"Select extracted dashboard XEX");if(!p.empty()){SetWindowTextW(gDashPath,p.c_str());gDashPaths[gDashIndex]=p;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_DASHRUN){SaveDashPath();LaunchDashboard();return 0;}
 if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
 if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Select game");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
 if(LOWORD(w)==ID_RUN){Run();return 0;}if(LOWORD(w)==ID_DL){Download();return 0;}if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;}break;
case WM_DESTROY:cancelScan=true;SaveDashPath();KillTimer(h,ID_TIMER);KillTimer(h,ControllerTimer);if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360BladeUI";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_CLIPCHILDREN|WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,1280,760,nullptr,nullptr,i,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){if(m.message==WM_KEYDOWN && IsChild(h,m.hwnd) && (m.wParam==VK_ESCAPE || (m.wParam>=VK_F1 && m.wParam<=VK_F8))){SendMessageW(h,WM_KEYDOWN,m.wParam,m.lParam);continue;} TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
