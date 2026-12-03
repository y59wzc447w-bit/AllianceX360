#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <fstream>
#include <cwctype>
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"shell32.lib")
static HWND gXenia=nullptr,gGame=nullptr,gStatus=nullptr,gDashCombo=nullptr,gDashPath=nullptr;
static std::wstring gDashPaths[3];
static int gDashIndex=0;
static int gTile=0;
static float gTileAnim=0.0f;\nstatic const int gTileCount=5;
static HFONT gFont=nullptr,gTitle=nullptr;
enum { ID_BX=101,ID_BG=102,ID_RUN=103,ID_DL=104,ID_TIMER=105,ID_UPDATE=106,ID_DASHCOMBO=107,ID_DASHBROWSE=108,ID_DASHRUN=109 };
static std::wstring Text(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(n);return s;}
static void Status(const wchar_t*s){if(gStatus)SetWindowTextW(gStatus,s);}
static std::wstring SettingsFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring dir=root;dir+=L"\\AllianceX360";CreateDirectoryW(dir.c_str(),nullptr);return dir+L"\\dashboard.ini";}
static void SaveSettings(){auto f=SettingsFile();WritePrivateProfileStringW(L"Dashboard",L"Blades",gDashPaths[0].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"NXE",gDashPaths[1].c_str(),f.c_str());WritePrivateProfileStringW(L"Dashboard",L"Metro",gDashPaths[2].c_str(),f.c_str());wchar_t n[8]{};wsprintfW(n,L"%d",gDashIndex);WritePrivateProfileStringW(L"Dashboard",L"Selected",n,f.c_str());}
static void LoadSettings(){auto f=SettingsFile();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Blades",L"",b,32768,f.c_str());gDashPaths[0]=b;GetPrivateProfileStringW(L"Dashboard",L"NXE",L"",b,32768,f.c_str());gDashPaths[1]=b;GetPrivateProfileStringW(L"Dashboard",L"Metro",L"",b,32768,f.c_str());gDashPaths[2]=b;gDashIndex=GetPrivateProfileIntW(L"Dashboard",L"Selected",0,f.c_str());if(gDashIndex<0||gDashIndex>2)gDashIndex=0;}
static std::wstring PathFile(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::wstring p=root;p+=L"\\AllianceX360\\Emulator\\xenia-path.txt";return p;}
static void Detect(){std::wifstream f(PathFile());std::wstring p;if(f&&std::getline(f,p)&&!p.empty()&&GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES){if(Text(gXenia)!=p)SetWindowTextW(gXenia,p.c_str());}}
static std::wstring Browse(HWND owner,const wchar_t*filter,const wchar_t*title){wchar_t p[MAX_PATH]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=owner;o.lpstrFile=p;o.nMaxFile=MAX_PATH;o.lpstrFilter=filter;o.lpstrTitle=title;o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;return GetOpenFileNameW(&o)?p:L"";}
static HWND Make(HWND parent,const wchar_t*cls,const wchar_t*txt,DWORD style,int id,int x,int y,int w,int h){HWND q=CreateWindowW(cls,txt,style,x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);if(gFont)SendMessageW(q,WM_SETFONT,(WPARAM)gFont,TRUE);return q;}
static bool ExistingFile(const std::wstring&p){DWORD a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)==0;}
static void Run(){std::wstring exe=Text(gXenia),game=Text(gGame);if(!ExistingFile(exe)||!ExistingFile(game)){Status(L"Choose existing Xenia and game files.");return;}std::wstring cmd=L"\""+exe+L"\" \""+game+L"\"";std::vector<wchar_t>b(cmd.begin(),cmd.end());b.push_back(0);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(exe.c_str(),b.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);Status(L"Xenia launched.");}else Status(L"Launch failed. Verify executable and permissions.");}
static void SaveDashPath(){if(gDashPath&&gDashIndex>=0&&gDashIndex<3){gDashPaths[gDashIndex]=Text(gDashPath);SaveSettings();}}
static void SelectDash(int i){if(i<0||i>2)return;gDashIndex=i;SendMessageW(gDashCombo,CB_SETCURSEL,i,0);SetWindowTextW(gDashPath,gDashPaths[i].c_str());}
static void LaunchDashboard(){std::wstring exe=Text(gXenia),dash=Text(gDashPath);if(!ExistingFile(exe)){Status(L"Select an existing Xenia executable.");return;}if(!ExistingFile(dash)){Status(L"Dashboard XEX file not found. Browse to a local file.");return;}auto dot=dash.find_last_of(L'.');if(dot==std::wstring::npos||_wcsicmp(dash.c_str()+dot,L".xex")!=0){Status(L"Selected dashboard file must have .xex extension.");return;}std::wstring cmd=L"\""+exe+L"\" \""+dash+L"\"";std::vector<wchar_t>b(cmd.begin(),cmd.end());b.push_back(0);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(exe.c_str(),b.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);Status(L"XEX passed to Xenia; dashboard boot is build-dependent.");}else Status(L"CreateProcess failed. Check Xenia path.");}
static std::wstring Base64(const std::wstring&s){DWORD n=0;const BYTE*p=reinterpret_cast<const BYTE*>(s.data());DWORD bytes=(DWORD)(s.size()*sizeof(wchar_t));CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n);std::wstring o(n,L'\0');CryptBinaryToStringW(p,bytes,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,o.data(),&n);if(n)o.resize(n-1);return o;}
static void SpawnPS(const std::wstring&script){std::wstring wrapped=L"try {\\n"+script+L"\\n} catch { Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red } finally { Write-Host 'Finished.'; Read-Host 'Press Enter to close' }";std::wstring cmd=L"powershell.exe -NoExit -NoProfile -ExecutionPolicy Bypass -EncodedCommand "+Base64(wrapped);std::vector<wchar_t>b(cmd.begin(),cmd.end());b.push_back(0);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(nullptr,b.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}else Status(L"PowerShell could not be started.");}
static void Download(){std::wstring ps=LR"PS($ErrorActionPreference='Stop'
$d=Join-Path $env:LOCALAPPDATA 'AllianceX360\Emulator';New-Item -ItemType Directory -Force -Path $d|Out-Null
$r=Invoke-RestMethod -Headers @{'User-Agent'='AllianceX360'} -Uri 'https://api.github.com/repos/xenia-canary/xenia-canary/releases/latest'
$a=$r.assets|Where-Object {$_.name -match '\.7z$'}|Select-Object -First 1
if(!$a){throw 'No 7z asset in latest Canary release'}
$p=Join-Path $d $a.name;Invoke-WebRequest -Headers @{'User-Agent'='AllianceX360'} -Uri $a.browser_download_url -OutFile $p
$z=Get-Command 7z.exe -ErrorAction SilentlyContinue;if(!$z){$z=Get-Command 7z -ErrorAction SilentlyContinue}
if(!$z){Write-Host 'Archive downloaded. Install 7-Zip, then extract:' $p;Start-Process explorer.exe $d;return}
& $z.Source x $p ('-o'+$d) -y;if($LASTEXITCODE){throw 'Extraction failed'}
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
static void Rounded(HDC dc,int x,int y,int w,int h,int r,COLORREF c){HBRUSH b=CreateSolidBrush(c);HPEN p=CreatePen(PS_SOLID,1,c);auto ob=SelectObject(dc,b);auto op=SelectObject(dc,p);RoundRect(dc,x,y,x+w,y+h,r,r);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(b);DeleteObject(p);}
static void Gradient(HDC dc,RECT r,COLORREF top,COLORREF bottom){for(int y=r.top;y<r.bottom;y++){double t=(double)(y-r.top)/(((r.bottom-r.top)>1?(r.bottom-r.top):1));COLORREF c=RGB((BYTE)(GetRValue(top)*(1-t)+GetRValue(bottom)*t),(BYTE)(GetGValue(top)*(1-t)+GetGValue(bottom)*t),(BYTE)(GetBValue(top)*(1-t)+GetBValue(bottom)*t));HPEN p=CreatePen(PS_SOLID,1,c);auto old=SelectObject(dc,p);MoveToEx(dc,r.left,y,nullptr);LineTo(dc,r.right,y);SelectObject(dc,old);DeleteObject(p);}}
static void Label(HDC dc,int x,int y,const wchar_t*s,COLORREF c,HFONT f){SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);auto old=SelectObject(dc,f);TextOutW(dc,x,y,s,(int)wcslen(s));SelectObject(dc,old);}
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
case WM_LBUTTONDOWN:{int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);if(y>=155&&y<=485){int pick=(x<520?0:(x<950?1:2));if(pick==gTile){if(gTile==0)Run();else if(gTile==1)LaunchDashboard();else Download();}else{gTile=pick;SetTimer(h,ID_TIMER+1,16,nullptr);InvalidateRect(h,nullptr,FALSE);}return 0;}break;}
case WM_KEYDOWN:if(w==VK_LEFT||w==VK_RIGHT){gTile=(gTile+(w==VK_RIGHT?1:gTileCount-1))%gTileCount;SetTimer(h,ID_TIMER+1,16,nullptr);InvalidateRect(h,nullptr,FALSE);return 0;}if(w==VK_F1){gDashIndex=(gDashIndex+1)%3;SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}if(w==VK_F2){auto p=Browse(h,L\"Executable (*.exe)\\0*.exe\\0All files\\0*.*\\0\\0\",L\"Select Xenia\");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}if(w==VK_F3){auto p=Browse(h,L\"Game files\\0*.xex;*.iso;*.xcp\\0All files\\0*.*\\0\\0\",L\"Select game\");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}if(w==VK_RETURN){if(gTile==0)Download();else if(gTile==1)Run();else if(gTile==2)LaunchDashboard();else if(gTile==3){gDashIndex=(gDashIndex+1)%3;SaveSettings();InvalidateRect(h,nullptr,FALSE);}else MessageBoxW(h,L\"Social features are visual placeholders; no Xbox Live connection is implemented.\",L\"AllianceX360\",MB_OK);return 0;}break;
case WM_CREATE:
 gFont=CreateFontW(17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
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
 COLORREF top=RGB(75,125,18),mid=RGB(154,183,116),floor1=RGB(178,181,180),floor2=RGB(85,87,89),accent=RGB(190,235,48);
 if(gDashIndex==0){top=RGB(20,88,150);mid=RGB(135,180,210);accent=RGB(80,190,255);}else if(gDashIndex==2){top=RGB(25,34,42);mid=RGB(105,120,130);accent=RGB(0,175,220);}
 Gradient(dc,r,top,mid);RECT sky={0,0,r.right,(int)(r.bottom*.62)};Gradient(dc,sky,top,mid);RECT floor={0,(int)(r.bottom*.59),r.right,r.bottom};Gradient(dc,floor,floor1,floor2);
 // atmospheric rings and soft light spots
 HBRUSH hollow=(HBRUSH)GetStockObject(NULL_BRUSH);HPEN ring=CreatePen(PS_SOLID,2,RGB(165,190,110));auto oldp=SelectObject(dc,ring);auto oldb=SelectObject(dc,hollow);for(int i=0;i<9;i++){int x=(i*173+90)%r.right,y=300+(i*37)%180;Ellipse(dc,x,y,x+42+i%3*18,y+42+i%3*18);}SelectObject(dc,oldb);SelectObject(dc,oldp);DeleteObject(ring);
 // left navigation list
 const wchar_t* nav[]={L"Inside Xbox",L"Friends",L"Video & Music Marketplace",L"Game Marketplace",L"My Xbox"};for(int i=0;i<5;i++)Label(dc,34,28+i*29,nav[i],i==4?RGB(255,255,255):RGB(218,231,201),i==4?gTitle:gFont);Label(dc,18,164,L"■",RGB(255,255,255),gFont);
 // profile block, avatar badge
 Label(dc,r.right-255,40,L"AlliancePlayer",RGB(255,255,255),gTitle);Label(dc,r.right-255,78,L"1245  G",RGB(255,255,255),gFont);Rounded(dc,r.right-112,26,82,82,8,RGB(220,155,25));Ellipse(dc,r.right-96,42,r.right-46,92);Label(dc,r.right-91,48,L"A",RGB(255,255,255),gTitle);
 // perspective carousel, five navigable tiles
 int selected=(int)gTileAnim;int base=35;for(int i=4;i>=0;i--){int rel=i-selected;int x=base+rel*260;int y=255+abs(rel)*23;int w=455-abs(rel)*42;int ht=350-abs(rel)*36;if(w<250)w=250;if(ht<230)ht=230;COLORREF cc=(i==2?RGB(135,180,28):RGB(105,145,22));if(gDashIndex==0)cc=RGB(35,115,190);if(gDashIndex==2)cc=RGB(45,55,65);Rounded(dc,x,y,w,ht,16,cc);RECT gloss={x+2,y+2,x+w-2,y+ht/2};Gradient(dc,gloss,RGB(235,245,210),accent);Rounded(dc,x,y,w,ht,16,cc);
 const wchar_t* names[]={L"Power",L"Game Library",L"Dashboard",L"Settings",L"Social"};Label(dc,x+22,y+ht-62,names[i],RGB(255,255,255),gTitle);
 if(i==0){Label(dc,x+24,y+45,L"AL",RGB(255,255,255),gTitle);Label(dc,x+24,y+82,L"Latest Games",RGB(245,255,225),gFont);for(int k=0;k<4;k++)Rounded(dc,x+22+k*70,y+120,58,58,5,RGB(80+k*20,110+k*15,30));}
 if(i==1){Ellipse(dc,x+w/2-55,y+55,x+w/2+55,y+165);Rounded(dc,x+w/2-65,y+155,130,100,20,RGB(230,235,220));}
 if(i==2){Ellipse(dc,x+w/2-50,y+70,x+w/2+50,y+170);Rounded(dc,x+w/2-60,y+160,120,95,20,RGB(235,240,220));}
 if(i==3){Label(dc,x+35,y+65,L"⚙",RGB(255,255,255),gTitle);}
 if(i==4){Ellipse(dc,x+w/2-70,y+70,x+w/2,y+140);Ellipse(dc,x+w/2+10,y+70,x+w/2+80,y+140);Rounded(dc,x+w/2-75,y+145,170,75,15,RGB(220,235,205));}
 }
 Label(dc,34,r.bottom-58,L"←  →  Navigate     ENTER  Select     F1  Dashboard Style",RGB(255,255,255),gFont);Label(dc,r.right-78,r.bottom-62,L"X",accent,gTitle);
 EndPaint(h,&ps);return 0;}
case WM_TIMER:if(w==ID_TIMER)Detect();else if(w==ID_TIMER+1){gTileAnim+=(gTile-gTileAnim)*0.28f;if(fabs(gTile-gTileAnim)<0.02f){gTileAnim=(float)gTile;KillTimer(h,ID_TIMER+1);}InvalidateRect(h,nullptr,FALSE);}return 0;
case WM_COMMAND:
 if(LOWORD(w)==ID_DASHCOMBO&&HIWORD(w)==CBN_SELCHANGE){SaveDashPath();SelectDash((int)SendMessageW(gDashCombo,CB_GETCURSEL,0,0));SaveSettings();InvalidateRect(h,nullptr,FALSE);return 0;}
 if(LOWORD(w)==ID_DASHBROWSE){auto p=Browse(h,L"Dashboard executable (*.xex)\0*.xex\0All files\0*.*\0\0",L"Select extracted dashboard XEX");if(!p.empty()){SetWindowTextW(gDashPath,p.c_str());gDashPaths[gDashIndex]=p;SaveSettings();}return 0;}
 if(LOWORD(w)==ID_DASHRUN){SaveDashPath();LaunchDashboard();return 0;}
 if(LOWORD(w)==ID_BX){auto p=Browse(h,L"Executable (*.exe)\0*.exe\0All files\0*.*\0\0",L"Select Xenia");if(!p.empty())SetWindowTextW(gXenia,p.c_str());return 0;}
 if(LOWORD(w)==ID_BG){auto p=Browse(h,L"Game files\0*.xex;*.iso;*.xcp\0All files\0*.*\0\0",L"Select game");if(!p.empty())SetWindowTextW(gGame,p.c_str());return 0;}
 if(LOWORD(w)==ID_RUN){Run();return 0;}if(LOWORD(w)==ID_DL){Download();return 0;}if(LOWORD(w)==ID_UPDATE){SelfUpdate();return 0;}break;
case WM_DESTROY:SaveDashPath();SaveSettings();KillTimer(h,ID_TIMER);KillTimer(h,ID_TIMER+1);if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR,int show){WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=i;c.lpszClassName=L"AllianceX360BladeUI";c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&c);HWND h=CreateWindowW(c.lpszClassName,L"AllianceX360",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,720,710,nullptr,nullptr,i,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
