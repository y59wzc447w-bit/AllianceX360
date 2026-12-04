#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <filesystem>
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"shell32.lib")

enum { ID_MODE_BLADES=101, ID_MODE_NXE=102, ID_MODE_METRO=103, ID_ADD=104, ID_LAUNCH=105, ID_LIST=106 };
static HWND gList, gStatus;
static std::wstring gMode=L"Metro";
static std::vector<std::wstring> gItems;
static HFONT gFont;
static void SetStatus(const wchar_t* s){SetWindowTextW(gStatus,s);}
static std::wstring Browse(){
 wchar_t p[32768]{}; OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=GetActiveWindow();o.lpstrFile=p;o.nMaxFile=32768;
 o.lpstrFilter=L"Applications and Xbox files\0*.exe;*.xex\0Windows applications\0*.exe\0Xbox executable\0*.xex\0All files\0*.*\0";
 o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_EXPLORER;
 return GetOpenFileNameW(&o)?p:L"";
}
static void AddFiles(){
 wchar_t p[32768]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=GetActiveWindow();o.lpstrFile=p;o.nMaxFile=32768;
 o.lpstrFilter=L"Dashboard items\0*.exe;*.xex\0All files\0*.*\0";o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_EXPLORER;
 if(!GetOpenFileNameW(&o))return;
 // Explorer multi-select format: directory followed by filenames.
 wchar_t* cur=p;std::wstring first=cur;cur+=first.size()+1;
 if(!*cur){gItems.push_back(first);}else{while(*cur){gItems.push_back(first+L"\\"+cur);cur+=wcslen(cur)+1;}}
 SendMessageW(gList,LB_RESETCONTENT,0,0);for(auto&s:gItems)SendMessageW(gList,LB_ADDSTRING,0,(LPARAM)s.c_str());
 SetStatus(L"Library loaded. EXE launches natively; XEX requires an Xbox 360 runtime.");
}
static void Launch(){
 int n=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(n<0||n>=(int)gItems.size()){SetStatus(L"Choose an item first.");return;}
 auto p=gItems[n];auto ext=std::filesystem::path(p).extension();
 if(ext==L".xex"||ext==L".XEX"){SetStatus(L"XEX is catalogued, but cannot execute natively: Xbox 360 kernel/XAM/XUI runtime is not implemented yet.");MessageBoxW(GetActiveWindow(),L"This standalone Dashboard does not use Xenia. Windows cannot execute Xbox 360 XEX directly. Native XEX compatibility is a future runtime-engine task.",L"XEX compatibility",MB_ICONINFORMATION);return;}
 ShellExecuteW(nullptr,L"open",p.c_str(),nullptr,std::filesystem::path(p).parent_path().c_str(),SW_SHOWNORMAL);SetStatus(L"Launch request sent to Windows.");
}
static void Mode(const wchar_t*m){gMode=m;InvalidateRect(GetActiveWindow(),nullptr,TRUE);SetStatus((std::wstring(L"Presentation selected: ")+m+L" (native shell)").c_str());}
static LRESULT CALLBACK WndProc(HWND h,UINT msg,WPARAM w,LPARAM l){
 switch(msg){
 case WM_CREATE:
  gFont=CreateFontW(18,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
  CreateWindowW(L"BUTTON",L"Blades",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,24,76,150,42,h,(HMENU)ID_MODE_BLADES,nullptr,nullptr);
  CreateWindowW(L"BUTTON",L"NXE",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,184,76,150,42,h,(HMENU)ID_MODE_NXE,nullptr,nullptr);
  CreateWindowW(L"BUTTON",L"Metro",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,344,76,150,42,h,(HMENU)ID_MODE_METRO,nullptr,nullptr);
  gList=CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|LBS_NOTIFY|WS_VSCROLL,24,140,650,300,h,(HMENU)ID_LIST,nullptr,nullptr);
  CreateWindowW(L"BUTTON",L"Add EXE / XEX",WS_CHILD|WS_VISIBLE,24,456,160,42,h,(HMENU)ID_ADD,nullptr,nullptr);
  CreateWindowW(L"BUTTON",L"Launch selected",WS_CHILD|WS_VISIBLE,194,456,180,42,h,(HMENU)ID_LAUNCH,nullptr,nullptr);
  gStatus=CreateWindowW(L"STATIC",L"Independent native dashboard shell — no xenia.exe required.",WS_CHILD|WS_VISIBLE,24,520,720,32,h,nullptr,nullptr,nullptr);
  SendMessageW(gList,WM_SETFONT,(WPARAM)gFont,TRUE);return 0;
 case WM_COMMAND:
  switch(LOWORD(w)){case ID_MODE_BLADES:Mode(L"Blades");break;case ID_MODE_NXE:Mode(L"NXE");break;case ID_MODE_METRO:Mode(L"Metro");break;case ID_ADD:AddFiles();break;case ID_LAUNCH:Launch();break;}return 0;
 case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);HBRUSH b=CreateSolidBrush(RGB(16,22,34));FillRect(dc,&r,b);DeleteObject(b);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(242,246,255));SelectObject(dc,gFont);TextOutW(dc,24,24,L"AllianceX360  /  Standalone Dashboard",37);std::wstring sub=L"Selected shell: "+gMode+L"   •   Native Windows host";SetTextColor(dc,RGB(125,190,255));TextOutW(dc,24,55,sub.c_str(),(int)sub.size());EndPaint(h,&ps);return 0;}
 case WM_DESTROY:if(gFont)DeleteObject(gFont);PostQuitMessage(0);return 0;
 }return DefWindowProcW(h,msg,w,l);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){
 WNDCLASSW wc{};wc.hInstance=inst;wc.lpfnWndProc=WndProc;wc.lpszClassName=L"AllianceStandaloneDashboard";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);
 HWND h=CreateWindowW(wc.lpszClassName,L"AllianceX360 Dashboard Runtime",WS_OVERLAPPEDWINDOW|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,740,620,nullptr,nullptr,inst,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;
}
