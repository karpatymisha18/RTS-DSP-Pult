#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commctrl.h>
#include <string>

namespace {
constexpr int BACKEND=1001, HOST=1002, PORT=1003, CONNECT=1004, STATUS=1005, LOG=1006;
HWND backendBox{}, hostBox{}, portBox{}, statusLabel{}, logBox{}, connectButton{};
SOCKET activeSocket=INVALID_SOCKET;
bool connected=false;
void Log(const std::wstring& s) {
  int n=GetWindowTextLengthW(logBox);
  SendMessageW(logBox,EM_SETSEL,n,n);
  std::wstring line=s+L"\r\n";
  SendMessageW(logBox,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(line.c_str()));
}
void Disconnect() {
  if(activeSocket!=INVALID_SOCKET) { shutdown(activeSocket,SD_BOTH); closesocket(activeSocket); activeSocket=INVALID_SOCKET; }
  connected=false;
}
void ConnectTcp() {
  wchar_t host[256]{}, portText[32]{}, backend[64]{};
  GetWindowTextW(hostBox,host,255); GetWindowTextW(portBox,portText,31);
  int p=_wtoi(portText);
  if(p<1||p>65535) { MessageBoxW(nullptr,L"Вкажіть TCP-порт від 1 до 65535.",L"RTS DSP Pult",MB_ICONWARNING); return; }
  int index=(int)SendMessageW(backendBox,CB_GETCURSEL,0,0);
  SendMessageW(backendBox,CB_GETLBTEXT,index,(LPARAM)backend);
  WSADATA wsa{};
  if(WSAStartup(MAKEWORD(2,2),&wsa)!=0) { SetWindowTextW(statusLabel,L"Помилка Winsock"); return; }
  addrinfoW hints{}; hints.ai_family=AF_UNSPEC; hints.ai_socktype=SOCK_STREAM; hints.ai_protocol=IPPROTO_TCP;
  addrinfoW* list=nullptr;
  if(GetAddrInfoW(host,portText,&hints,&list)!=0) {
    SetWindowTextW(statusLabel,L"Не вдалося знайти адресу"); WSACleanup(); return;
  }
  SOCKET s=INVALID_SOCKET;
  for(auto* a=list;a;a=a->ai_next) {
    s=socket(a->ai_family,a->ai_socktype,a->ai_protocol);
    if(s==INVALID_SOCKET) continue;
    if(connect(s,a->ai_addr,(int)a->ai_addrlen)==0) break;
    closesocket(s); s=INVALID_SOCKET;
  }
  FreeAddrInfoW(list);
  if(s==INVALID_SOCKET) {
    SetWindowTextW(statusLabel,L"TCP-підключення не вдалося");
    Log(std::wstring(L"Помилка TCP: ")+backend+L" "+host+L":"+portText);
    WSACleanup(); return;
  }
  activeSocket=s; connected=true;
  SetWindowTextW(statusLabel,L"TCP підключено — лише транспортний тест");
  SetWindowTextW(connectButton,L"Відключити");
  Log(std::wstring(L"TCP підключено: ")+backend+L" "+host+L":"+portText);
  Log(L"Handshake та диспетчерські пакети ще не реалізовані.");
}
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b) {
  switch(m) {
  case WM_CREATE:
    CreateWindowW(L"STATIC",L"Сервер:",WS_CHILD|WS_VISIBLE,18,20,80,24,w,nullptr,nullptr,nullptr);
    backendBox=CreateWindowW(WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST,100,16,270,180,w,(HMENU)BACKEND,nullptr,nullptr);
    SendMessageW(backendBox,CB_ADDSTRING,0,(LPARAM)L"RTS DSP Server");
    SendMessageW(backendBox,CB_ADDSTRING,0,(LPARAM)L"OpenRTS Server");
    SendMessageW(backendBox,CB_SETCURSEL,0,0);
    CreateWindowW(L"STATIC",L"Адреса:",WS_CHILD|WS_VISIBLE,18,58,80,24,w,nullptr,nullptr,nullptr);
    hostBox=CreateWindowW(L"EDIT",L"127.0.0.1",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,100,54,180,26,w,(HMENU)HOST,nullptr,nullptr);
    CreateWindowW(L"STATIC",L"Порт:",WS_CHILD|WS_VISIBLE,292,58,45,24,w,nullptr,nullptr,nullptr);
    portBox=CreateWindowW(L"EDIT",L"3410",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,340,54,75,26,w,(HMENU)PORT,nullptr,nullptr);
    connectButton=CreateWindowW(L"BUTTON",L"Підключити (TCP)",WS_CHILD|WS_VISIBLE,100,94,170,32,w,(HMENU)CONNECT,nullptr,nullptr);
    statusLabel=CreateWindowW(L"STATIC",L"Не підключено",WS_CHILD|WS_VISIBLE,18,142,430,24,w,(HMENU)STATUS,nullptr,nullptr);
    logBox=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL,18,174,430,190,w,(HMENU)LOG,nullptr,nullptr);
    return 0;
  case WM_COMMAND:
    if(LOWORD(a)==CONNECT) {
      if(connected) { Disconnect(); WSACleanup(); SetWindowTextW(statusLabel,L"Не підключено"); SetWindowTextW(connectButton,L"Підключити (TCP)"); Log(L"З'єднання закрито."); }
      else ConnectTcp();
      return 0;
    } break;
  case WM_DESTROY: Disconnect(); WSACleanup(); PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(w,m,a,b);
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR,int show) {
  INITCOMMONCONTROLSEX c{sizeof(c),ICC_STANDARD_CLASSES}; InitCommonControlsEx(&c);
  WNDCLASSW wc{}; wc.lpfnWndProc=Proc; wc.hInstance=h; wc.lpszClassName=L"RTSDSPPultWindow";
  wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1); RegisterClassW(&wc);
  HWND w=CreateWindowW(wc.lpszClassName,L"RTS DSP Pult — початковий каркас",WS_OVERLAPPEDWINDOW,
    CW_USEDEFAULT,CW_USEDEFAULT,490,430,nullptr,nullptr,h,nullptr);
  if(!w) return 1; ShowWindow(w,show); UpdateWindow(w);
  MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  return (int)msg.wParam;
}
