#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <fstream>
#include <cwctype>
#include <algorithm>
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

static constexpr UINT ControllerTimer=200;

static bool gSettingsPage=false;
static HFONT gFont=nullptr,gTitle=nullptr;
enum { ID_BX=101,ID_BG=102,ID_RUN=103,ID_DL=104,ID_TIMER=105,ID_UPDATE=106,ID_DASHCOMBO=107,ID_DASHBROWSE=108,ID_DASHRUN=109, ID_LIBRARY, ID_FOLDER, ID_REFRESH, ID_HOME, ID_SETTINGS, ID_BACKUP, ID_SAVES, ID_INSTALL };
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
static HBRUSH gBackground=nullptr;
static HBRUSH gSurface=nullptr;
static std::vector<HWND> gHomeControls,gSettingsControls;
static HWND gLibrary=nullptr;
static void SelectGame();
static void ShowSettings(HWND window,bool visible){
    gSettingsPage=visible;
    for(auto child:gHomeControls)ShowWindow(child,visible?SW_HIDE:SW_SHOW);
    for(auto child:gSettingsControls)ShowWindow(child,visible?SW_SHOW:SW_HIDE);
    SetFocus(window);
    InvalidateRect(window,nullptr,TRUE);
}
static void MoveSelection(int direction){
    int count=static_cast<int>(SendMessageW(gLibrary,LB_GETCOUNT,0,0));
    if(count<=0)return;
    int current=static_cast<int>(SendMessageW(gLibrary,LB_GETCURSEL,0,0));
    int next=current<0?0:(current+direction+count)%count;
    SendMessageW(gLibrary,LB_SETCURSEL,next,0);
    SelectGame();
}
static void PollController(HWND window){
    static WORD previous=0;
    XINPUT_STATE state{};
    if(XInputGetState(0,&state)!=ERROR_SUCCESS){previous=0;return;}
    WORD pressed=state.Gamepad.wButtons & ~previous;
    previous=state.Gamepad.wButtons;
    if(GetForegroundWindow()!=window)return;
    if(pressed&XINPUT_GAMEPAD_B){ShowSettings(window,false);return;}
    if(gSettingsPage)return;
    if(pressed&XINPUT_GAMEPAD_DPAD_UP)MoveSelection(-1);
    else if(pressed&XINPUT_GAMEPAD_DPAD_DOWN)MoveSelection(1);
    else if(pressed&XINPUT_GAMEPAD_A)Run();
}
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
    SendMessageW(gLibrary,LB_RESETCONTENT,0,0);
    ShowSettings(window,false);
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
    auto index=SendMessageW(gLibrary,LB_GETCURSEL,0,0);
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
        auto index=SendMessageW(gLibrary,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if(index<0)break;
        if(xex::Is(path,current.c_str()))selected=static_cast<int>(index);
    }
    if(selected<0 && current.empty() && !library.games.empty())selected=0;
    SendMessageW(gLibrary,LB_SETCURSEL,selected,0);
    if(current.empty() && selected==0)SelectGame();
    auto message=L"Games found: "+std::to_wstring(library.games.size())+L". Invalid or inaccessible: "+std::to_wstring(library.skipped)+L". F3 selects other XEX files.";
    Status(message.c_str());
}
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
case WM_KEYDOWN:
 if((l&(1LL<<30)) && w!=VK_UP && w!=VK_DOWN)return 0;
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
 case VK_UP:case VK_DOWN:if(!gSettingsPage)MoveSelection(w==VK_UP?-1:1);return 0;
 case VK_RETURN:if(!gSettingsPage)Run();return 0;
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
case WM_CREATE:{
    DragAcceptFiles(h,TRUE);
    gBackground=CreateSolidBrush(RGB(246,247,249));
    gSurface=CreateSolidBrush(RGB(255,255,255));
    gFont=CreateFontW(17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    gTitle=CreateFontW(29,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    auto title=Make(h,L"STATIC",L"AllianceX360",WS_CHILD|WS_VISIBLE,0,32,24,300,40);
    SendMessageW(title,WM_SETFONT,reinterpret_cast<WPARAM>(gTitle),TRUE);
    auto button=[&](const wchar_t* text,int id,int left,int top,int width,std::vector<HWND>* page=nullptr){
        auto control=Make(h,L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,id,left,top,width,36);
        if(page)page->push_back(control);
        return control;
    };
    auto caption=[&](const wchar_t* text,int top,std::vector<HWND>& page){
        page.push_back(Make(h,L"STATIC",text,WS_CHILD|WS_VISIBLE,0,32,top,760,24));
    };
    auto edit=[&](int top,std::vector<HWND>& page){
        auto control=Make(h,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,0,32,top,654,30);
        page.push_back(control);return control;
    };
    button(L"Library",ID_HOME,576,24,96);
    button(L"Settings",ID_SETTINGS,684,24,128);
    caption(L"YOUR GAMES",100,gHomeControls);
    button(L"Add folder",ID_FOLDER,32,138,132,&gHomeControls);
    button(L"Open file",ID_BG,176,138,132,&gHomeControls);
    button(L"Refresh",ID_REFRESH,692,138,120,&gHomeControls);
    gLibrary=Make(h,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,ID_LIBRARY,32,190,780,252);
    gHomeControls.push_back(gLibrary);
    caption(L"SELECTED FILE",464,gHomeControls);
    gGame=edit(494,gHomeControls);
    button(L"Browse",ID_BG,698,492,114,&gHomeControls);
    button(L"Launch game",ID_RUN,32,546,190,&gHomeControls);
    gHomeControls.push_back(Make(h,L"STATIC",L"Drop a game or folder here to add it.",WS_CHILD|WS_VISIBLE,0,244,554,568,24));
    caption(L"XENIA EXECUTABLE",100,gSettingsControls);
    gXenia=edit(132,gSettingsControls);
    button(L"Browse",ID_BX,698,130,114,&gSettingsControls);
    caption(L"DASHBOARD PROFILE",194,gSettingsControls);
    gDashCombo=Make(h,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,ID_DASHCOMBO,32,226,780,180);
    gSettingsControls.push_back(gDashCombo);
    for(auto profile:{L"Blades",L"NXE",L"Metro"})SendMessageW(gDashCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(profile));
    caption(L"DASHBOARD XEX",276,gSettingsControls);
    gDashPath=edit(308,gSettingsControls);
    button(L"Browse",ID_DASHBROWSE,698,306,114,&gSettingsControls);
    button(L"Boot dashboard",ID_DASHRUN,32,360,190,&gSettingsControls);
    caption(L"TOOLS",430,gSettingsControls);
    button(L"Download Xenia",ID_DL,32,464,244,&gSettingsControls);
    button(L"Check for updates",ID_UPDATE,288,464,252,&gSettingsControls);
    button(L"Install launcher",ID_INSTALL,552,464,260,&gSettingsControls);
    button(L"Back up saves",ID_BACKUP,32,516,244,&gSettingsControls);
    button(L"Open saves",ID_SAVES,288,516,252,&gSettingsControls);
    gStatus=Make(h,L"STATIC",L"Add a games folder or open a file to get started.",WS_CHILD|WS_VISIBLE,0,32,618,780,46);
    {wchar_t folder[32768]{};GetPrivateProfileStringW(L"Launcher",L"Library",L"",folder,32768,SettingsFile().c_str());libraryRoot=folder;}
    LoadSettings();SelectDash(gDashIndex);ShowSettings(h,false);Detect();
    SetTimer(h,ID_TIMER,1500,nullptr);SetTimer(h,ControllerTimer,40,nullptr);
    if(!libraryRoot.empty())StartScan(h,libraryRoot);
    return 0;
}
case WM_CTLCOLORSTATIC:{
    auto dc=reinterpret_cast<HDC>(w);
    SetTextColor(dc,reinterpret_cast<HWND>(l)==gStatus?RGB(96,103,115):RGB(46,52,64));
    SetBkColor(dc,RGB(246,247,249));
    return reinterpret_cast<LRESULT>(gBackground);
}
case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
    auto dc=reinterpret_cast<HDC>(w);
    SetTextColor(dc,RGB(32,38,50));SetBkColor(dc,RGB(255,255,255));
    return reinterpret_cast<LRESULT>(gSurface);
}
case WM_DRAWITEM:{
    auto item=reinterpret_cast<DRAWITEMSTRUCT*>(l);
    if(item->CtlType!=ODT_BUTTON)break;
    bool primary=item->CtlID==ID_RUN || item->CtlID==ID_DASHRUN;
    bool active=(item->CtlID==ID_HOME && !gSettingsPage)||(item->CtlID==ID_SETTINGS && gSettingsPage);
    bool pressed=(item->itemState&ODS_SELECTED)!=0;
    auto brush=CreateSolidBrush(primary?(pressed?RGB(35,72,165):RGB(45,93,205)):(active||pressed?RGB(222,229,242):RGB(232,235,240)));
    FillRect(item->hDC,&item->rcItem,brush);DeleteObject(brush);
    SetBkMode(item->hDC,TRANSPARENT);SetTextColor(item->hDC,primary?RGB(255,255,255):RGB(38,45,58));
    auto font=SelectObject(item->hDC,gFont);
    auto text=Text(item->hwndItem);
    DrawTextW(item->hDC,text.c_str(),-1,&item->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    SelectObject(item->hDC,font);
    if(item->itemState&ODS_FOCUS){auto focus=item->rcItem;InflateRect(&focus,-4,-4);DrawFocusRect(item->hDC,&focus);}
    return TRUE;
}
case WM_ERASEBKGND:{RECT client;GetClientRect(h,&client);FillRect(reinterpret_cast<HDC>(w),&client,gBackground);return 1;}
case WM_PAINT:{
    PAINTSTRUCT paint;auto dc=BeginPaint(h,&paint);
    RECT line={32,80,812,81};FillRect(dc,&line,GetSysColorBrush(COLOR_3DSHADOW));
    line={32,602,812,603};FillRect(dc,&line,GetSysColorBrush(COLOR_3DSHADOW));
    EndPaint(h,&paint);return 0;
}
case WM_TIMER:if(w==ID_TIMER)Detect();else if(w==ControllerTimer){FinishScan();PollController(h);}return 0;
case WM_COMMAND:
 if(LOWORD(w)==ID_HOME){SaveDashPath();ShowSettings(h,false);return 0;}
 if(LOWORD(w)==ID_SETTINGS){ShowSettings(h,true);return 0;}
 if(LOWORD(w)==ID_BACKUP){BackupSaves();return 0;}
 if(LOWORD(w)==ID_SAVES){OpenSaves();return 0;}
 if(LOWORD(w)==ID_INSTALL){InstallLauncher();return 0;}
 if(LOWORD(w)==ID_LIBRARY && HIWORD(w)==LBN_DBLCLK){SelectGame();Run();return 0;}
 if(LOWORD(w)==ID_FOLDER){ChooseLibrary(h);return 0;}
 if(LOWORD(w)==ID_REFRESH){if(libraryRoot.empty())ChooseLibrary(h);else StartScan(h,libraryRoot);return 0;}
 if(LOWORD(w)==ID_LIBRARY && HIWORD(w)==LBN_SELCHANGE){SelectGame();return 0;}
 if(reinterpret_cast<HWND>(l)==gGame && HIWORD(w)==EN_CHANGE){
    auto index=SendMessageW(gLibrary,LB_GETCURSEL,0,0);
    if(index>=0 && static_cast<size_t>(index)<library.games.size() && !xex::Is(library.games[index],Text(gGame).c_str()))
        SendMessageW(gLibrary,LB_SETCURSEL,-1,0);
    return 0;
 }
 if(LOWORD(w)==ID_DASHCOMBO&&HIWORD(w)==CBN_SELCHANGE){SaveDashPath();SelectDash((int)SendMessageW(gDashCombo,CB_GETCURSEL,0,0));SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}
 if(LOWORD(w)==ID_DASHBROWSE){auto p=Browse(h,L"Dashboard executable (*.xex)\0*.xex\0All files\0*.*\0\0",L"Select extracted dashboard XEX");if(!p.empty()){SetWindowTextW(gDashPath,p.c_str());gDashPaths[gDashIndex]=p;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_DASHRUN){SaveDashPath();LaunchDashboard();return 0;}
 if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
 if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Select game");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
 if(LOWORD(w)==ID_RUN){Run();return 0;}if(LOWORD(w)==ID_DL){Download();return 0;}if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;}break;
case WM_DESTROY:cancelScan=true;SaveDashPath();KillTimer(h,ID_TIMER);KillTimer(h,ControllerTimer);if(gBackground)DeleteObject(gBackground);if(gSurface)DeleteObject(gSurface);if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360MinimalUI";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_CLIPCHILDREN|WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,860,720,nullptr,nullptr,i,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){if(m.message==WM_KEYDOWN && m.wParam==VK_RETURN && m.hwnd==gLibrary){Run();continue;}if(m.message==WM_KEYDOWN && IsChild(h,m.hwnd) && (m.wParam==VK_ESCAPE || (m.wParam>=VK_F1 && m.wParam<=VK_F8))){SendMessageW(h,WM_KEYDOWN,m.wParam,m.lParam);continue;} if(IsDialogMessageW(h,&m))continue;TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
