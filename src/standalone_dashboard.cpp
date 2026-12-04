#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <cstdint>
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")

enum { ID_MODE_BLADES=101, ID_MODE_NXE=102, ID_MODE_METRO=103, ID_ADD=104, ID_LAUNCH=105, ID_LIST=106, ID_REMOVE=107, ID_RUNTIME=108 };
static HWND gList=nullptr,gStatus=nullptr;
static std::wstring gMode=L"Metro";
static std::vector<std::wstring> gItems;
static HFONT gFont=nullptr,gTitle=nullptr;
static std::wstring SettingsPath(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::filesystem::path d=std::filesystem::path(root)/L"AllianceX360";std::filesystem::create_directories(d);return (d/L"standalone-dashboard.ini").wstring();}
static void Save(){auto f=SettingsPath();WritePrivateProfileStringW(L"Dashboard",L"Mode",gMode.c_str(),f.c_str());wchar_t n[16]{};wsprintfW(n,L"%u",(unsigned)gItems.size());WritePrivateProfileStringW(L"Library",L"Count",n,f.c_str());for(size_t i=0;i<gItems.size();++i){wchar_t k[32]{};wsprintfW(k,L"Item%u",(unsigned)i);WritePrivateProfileStringW(L"Library",k,gItems[i].c_str(),f.c_str());}}
static void Refresh(){SendMessageW(gList,LB_RESETCONTENT,0,0);for(auto&s:gItems)SendMessageW(gList,LB_ADDSTRING,0,(LPARAM)s.c_str());}
static void Load(){auto f=SettingsPath();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Mode",L"Metro",b,32768,f.c_str());gMode=b;if(gMode!=L"Blades"&&gMode!=L"NXE"&&gMode!=L"Metro")gMode=L"Metro";int count=GetPrivateProfileIntW(L"Library",L"Count",0,f.c_str());for(int i=0;i<count&&i<500;i++){wchar_t k[32]{};wsprintfW(k,L"Item%d",i);GetPrivateProfileStringW(L"Library",k,L"",b,32768,f.c_str());if(b[0]&&std::filesystem::is_regular_file(b)&&std::find(gItems.begin(),gItems.end(),b)==gItems.end())gItems.emplace_back(b);}Refresh();}
static void SetStatus(const wchar_t*s){if(gStatus)SetWindowTextW(gStatus,s);}
static void BrowseAdd(){wchar_t p[32768]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=GetActiveWindow();o.lpstrFile=p;o.nMaxFile=32768;o.lpstrFilter=L"Dashboard items\0*.exe;*.xex\0Windows applications\0*.exe\0Xbox executable\0*.xex\0All files\0*.*\0\0";o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_EXPLORER;if(!GetOpenFileNameW(&o))return;
 std::wstring first=p;wchar_t*cur=p+first.size()+1;if(!*cur){if(std::find(gItems.begin(),gItems.end(),first)==gItems.end())gItems.push_back(first);}else{while(*cur){std::wstring full=first+L"\\"+cur;if(std::find(gItems.begin(),gItems.end(),full)==gItems.end())gItems.push_back(full);cur+=wcslen(cur)+1;}}
 Refresh();Save();SetStatus(L"Added to saved library. Select an item and press LAUNCH.");
}
static bool InspectXex(const std::filesystem::path& p,std::wstring& report){
 std::ifstream in(p,std::ios::binary);if(!in){report=L"Cannot open XEX file.";return false;}
 in.seekg(0,std::ios::end);auto size=in.tellg();if(size<0x18){report=L"File is too small to contain an XEX2 header.";return false;}
 in.seekg(0);unsigned char h[0x18]{};in.read(reinterpret_cast<char*>(h),sizeof(h));if(in.gcount()!=sizeof(h)){report=L"Could not read XEX header.";return false;}
 if(h[0]!='X'||h[1]!='E'||h[2]!='X'||h[3]!='2'){report=L"Unsupported or invalid XEX format. Expected XEX2 magic.";return false;}
 auto be32=[&](int o)->uint32_t{return (uint32_t(h[o])<<24)|(uint32_t(h[o+1])<<16)|(uint32_t(h[o+2])<<8)|uint32_t(h[o+3]);};
 uint32_t headerSize=be32(8),imageSize=be32(12),loadAddress=be32(16),sections=be32(20);
 if(headerSize<0x18||headerSize>(uint64_t)size){report=L"XEX header size is out of file bounds.";return false;}
 report=L"Alliance Native Runtime — XEX2 recognized\\n\\nFile: "+p.filename().wstring()+L"\\nFile size: "+std::to_wstring((uint64_t)size)+L" bytes\\nHeader size: "+std::to_wstring(headerSize)+L"\\nImage size: "+std::to_wstring(imageSize)+L"\\nLoad address: 0x";wchar_t hex[16]{};wsprintfW(hex,L"%08X",loadAddress);report+=hex;report+=L"\\nSection count: "+std::to_wstring(sections)+L"\\n\\nThe XEX container was validated. CPU execution, memory mapping, imports, kernel syscalls, XAM/XUI and GPU/audio APIs are not implemented yet, so this build cannot execute game code.";
 return true;
}
static void Launch(){int n=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(n<0||n>=(int)gItems.size()){SetStatus(L"Select a title in the library first.");return;}std::filesystem::path p=gItems[n];if(!std::filesystem::is_regular_file(p)){SetStatus(L"Selected file no longer exists.");return;}auto ext=p.extension();if(ext==L".xex"||ext==L".XEX"){std::wstring report;bool valid=InspectXex(p,report);MessageBoxW(GetActiveWindow(),report.c_str(),valid?L"Alliance Native XEX Runtime":L"XEX validation failed",valid?MB_ICONINFORMATION:MB_ICONERROR);SetStatus(valid?L"XEX validated by native runtime prototype; execution engine is under development.":L"XEX validation failed.");return;}HINSTANCE r=ShellExecuteW(GetActiveWindow(),L"open",p.c_str(),nullptr,p.parent_path().c_str(),SW_SHOWNORMAL);if((INT_PTR)r<=32){SetStatus(L"Windows failed to start this application.");return;}SetStatus(L"Launch request sent to Windows.");}
static void Mode(const wchar_t*m){gMode=m;Save();InvalidateRect(GetActiveWindow(),nullptr,TRUE);std::wstring s=L"Dashboard theme switched: "+gMode;SetStatus(s.c_str());}
static LRESULT CALLBACK WndProc(HWND h,UINT msg,WPARAM w,LPARAM l){switch(msg){
case WM_CREATE:
 gFont=CreateFontW(17,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 gTitle=CreateFontW(27,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 {HWND b=CreateWindowW(L"BUTTON",L"NATIVE XEX",WS_CHILD|WS_VISIBLE,514,82,160,42,h,(HMENU)ID_RUNTIME,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"Blades",WS_CHILD|WS_VISIBLE,24,82,150,42,h,(HMENU)ID_MODE_BLADES,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"NXE",WS_CHILD|WS_VISIBLE,184,82,150,42,h,(HMENU)ID_MODE_NXE,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"Metro",WS_CHILD|WS_VISIBLE,344,82,150,42,h,(HMENU)ID_MODE_METRO,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);}
 gList=CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|LBS_NOTIFY|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,24,145,650,300,h,(HMENU)ID_LIST,nullptr,nullptr);
 {HWND b=CreateWindowW(L"BUTTON",L"+ ADD EXE / XEX",WS_CHILD|WS_VISIBLE,24,460,180,42,h,(HMENU)ID_ADD,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"▶ START GAME",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,214,460,180,42,h,(HMENU)ID_LAUNCH,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"REMOVE",WS_CHILD|WS_VISIBLE,404,460,150,42,h,(HMENU)ID_REMOVE,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);}
 gStatus=CreateWindowW(L"STATIC",L"MY GAMES · Select a title and press START GAME (double-click also launches)",WS_CHILD|WS_VISIBLE,24,525,700,34,h,nullptr,nullptr,nullptr);SendMessageW(gList,WM_SETFONT,(WPARAM)gFont,TRUE);SendMessageW(gStatus,WM_SETFONT,(WPARAM)gFont,TRUE);Load();return 0;
case WM_COMMAND:switch(LOWORD(w)){case ID_LIST:if(HIWORD(w)==LBN_DBLCLK)Launch();return 0;case ID_RUNTIME:{int n=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(n>=0&&n<(int)gItems.size()){std::wstring report;bool ok=InspectXex(gItems[n],report);MessageBoxW(h,report.c_str(),ok?L"Native runtime status":L"XEX validation",ok?MB_ICONINFORMATION:MB_ICONERROR);}else SetStatus(L"Select an XEX title first.");return 0;}case ID_MODE_BLADES:Mode(L"Blades");return 0;case ID_MODE_NXE:Mode(L"NXE");return 0;case ID_MODE_METRO:Mode(L"Metro");return 0;case ID_ADD:BrowseAdd();return 0;case ID_LAUNCH:Launch();return 0;case ID_REMOVE:{int n=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(n>=0&&n<(int)gItems.size()){gItems.erase(gItems.begin()+n);Refresh();Save();SetStatus(L"Removed from library.");}else SetStatus(L"Select an item to remove.");return 0;}}return 0;
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);COLORREF bg=RGB(16,22,34),accent=RGB(90,180,255);if(gMode==L"Blades"){bg=RGB(5,32,74);accent=RGB(70,190,255);}else if(gMode==L"NXE"){bg=RGB(18,55,31);accent=RGB(120,235,130);}else{bg=RGB(16,22,34);accent=RGB(125,190,255);}HBRUSH b=CreateSolidBrush(bg);FillRect(dc,&r,b);DeleteObject(b);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(244,247,255));SelectObject(dc,gTitle);const wchar_t*title=L"AllianceX360 Dashboard";TextOutW(dc,24,22,title,(int)wcslen(title));SelectObject(dc,gFont);SetTextColor(dc,accent);std::wstring sub=L"Mode: "+gMode+L"   ·   XEX handled by experimental native runtime";TextOutW(dc,24,55,sub.c_str(),(int)sub.size());HPEN pen=CreatePen(PS_SOLID,2,accent);auto old=SelectObject(dc,pen);MoveToEx(dc,24,72,nullptr);LineTo(dc,674,72);SelectObject(dc,old);DeleteObject(pen);EndPaint(h,&ps);return 0;}
case WM_DESTROY:Save();if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,msg,w,l);}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){WNDCLASSW wc{};wc.hInstance=inst;wc.lpfnWndProc=WndProc;wc.lpszClassName=L"AllianceStandaloneDashboard";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);HWND h=CreateWindowW(wc.lpszClassName,L"AllianceX360 Dashboard",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,740,620,nullptr,nullptr,inst,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;}
