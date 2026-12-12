#pragma comment(lib, "ws2_32.lib")
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>
#include <sstream>
#include <iomanip>
#include "control_board.hpp"
#include "route_catalog.hpp"
#include "route_data.hpp"

namespace {
constexpr UINT TIMER_ID=1;
constexpr int HOST_RTS=1001, PORT_RTS=1002, BTN_RTS=1003, STATUS_RTS=1004;
constexpr int HOST_OPEN=1011, PORT_OPEN=1012, BTN_OPEN=1013, STATUS_OPEN=1014;
constexpr int NICK=1020, LOG=1021, ROUTE_SELECT=1030;
constexpr UINT WM_SOCKET_RESULT=WM_APP+10;

struct Backend {
  const wchar_t* name;
  HWND host{},port{},button{},status{};
  SOCKET socket=INVALID_SOCKET;
  bool connecting=false;
  bool connected=false;
  std::vector<char> tx;
  size_t txOffset=0;
  std::vector<unsigned char> rtsReplyPrefix;
  std::vector<unsigned char> rtsRx;
  bool rtsReplyDecoded=false;
  bool rtsGreetingDecoded=false;
  std::wstring terminalStatus;
};
Backend rts{L"RTS DSP"}, openrts{L"OpenRTS"};
HWND nickname{}, logBox{}, boardWindow{}, routeCombo{}, logLabel{};
std::vector<route_catalog::Route> availableRoutes;
route_data::Data activeRouteData;
bool winsockStarted=false;

void Log(const std::wstring& s) {
  if(!logBox) return;
  int n=GetWindowTextLengthW(logBox);
  SendMessageW(logBox,EM_SETSEL,n,n);
  std::wstring line=s+L"\r\n";
  SendMessageW(logBox,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(line.c_str()));
  // Keep the diagnostic window bounded.
  if(GetWindowTextLengthW(logBox)>60000) {
    SendMessageW(logBox,EM_SETSEL,0,12000);
    SendMessageW(logBox,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(L""));
  }
}
void SetStatus(Backend& b,const wchar_t* s) { if(b.status) SetWindowTextW(b.status,s); }
void SetButton(Backend& b,const wchar_t* s) { if(b.button) SetWindowTextW(b.button,s); }

std::wstring ReadText(HWND h) {
  int n=GetWindowTextLengthW(h);
  std::wstring s(static_cast<size_t>(n)+1,L'\0');
  GetWindowTextW(h,s.data(),n+1);
  s.resize(static_cast<size_t>(n));
  return s;
}
void Put16(std::vector<char>& out,uint16_t v) {
  out.push_back(static_cast<char>(v&0xff));
  out.push_back(static_cast<char>((v>>8)&0xff));
}
void Put32(std::vector<char>& out,uint32_t v) {
  for(int i=0;i<4;i++) out.push_back(static_cast<char>((v>>(i*8))&0xff));
}
std::vector<char> MakeRtsInitialPacket(const std::wstring& rawName) {
  std::wstring name=rawName.empty()?L"Dispatcher":rawName;
  if(name.size()>15) name.resize(15);
  std::vector<char> p;
  p.reserve(12+name.size()*2);
  Put16(p,0x4500);
  Put32(p,static_cast<uint32_t>(12+name.size()*2));
  Put16(p,101);
  Put16(p,static_cast<uint16_t>(name.size()));
  for(wchar_t c:name) Put16(p,static_cast<uint16_t>(c));
  Put16(p,0);
  return p;
}
void CloseBackend(Backend& b) {
  if(b.socket!=INVALID_SOCKET) { shutdown(b.socket,SD_BOTH); closesocket(b.socket); }
  b.socket=INVALID_SOCKET; b.connecting=false; b.connected=false;
  b.tx.clear(); b.txOffset=0; b.rtsRx.clear(); b.rtsReplyPrefix.clear(); b.rtsReplyDecoded=false; b.rtsGreetingDecoded=false;
  SetStatus(b,b.terminalStatus.empty()?L"Не підключено":b.terminalStatus.c_str()); SetButton(b,L"Підключити");
}
void ConnectBackend(Backend& b,bool isRts) {
  if(b.socket!=INVALID_SOCKET) { CloseBackend(b); Log(std::wstring(b.name)+L": з'єднання закрито."); return; }
  const std::wstring host=ReadText(b.host), portText=ReadText(b.port);
  wchar_t* end=nullptr; long port=wcstol(portText.c_str(),&end,10);
  if(host.empty()||!end||*end||port<1||port>65535) {
    MessageBoxW(nullptr,L"Перевірте адресу та TCP-порт (1–65535).",L"RTS DSP Pult",MB_ICONWARNING); return;
  }
  addrinfoW hints{}; hints.ai_family=AF_UNSPEC; hints.ai_socktype=SOCK_STREAM; hints.ai_protocol=IPPROTO_TCP;
  addrinfoW* list=nullptr;
  if(GetAddrInfoW(host.c_str(),portText.c_str(),&hints,&list)!=0) {
    SetStatus(b,L"Не вдалося знайти адресу"); return;
  }
  SOCKET s=INVALID_SOCKET;
  for(auto* a=list;a;a=a->ai_next) {
    s=socket(a->ai_family,a->ai_socktype,a->ai_protocol);
    if(s==INVALID_SOCKET) continue;
    u_long nonblocking=1; ioctlsocket(s,FIONBIO,&nonblocking);
    int rc=connect(s,a->ai_addr,static_cast<int>(a->ai_addrlen));
    if(rc==0 || WSAGetLastError()==WSAEWOULDBLOCK || WSAGetLastError()==WSAEINPROGRESS) break;
    closesocket(s); s=INVALID_SOCKET;
  }
  FreeAddrInfoW(list);
  if(s==INVALID_SOCKET) { SetStatus(b,L"TCP-підключення не вдалося"); Log(std::wstring(b.name)+L": помилка TCP."); return; }
  b.terminalStatus.clear(); b.rtsReplyPrefix.clear(); b.rtsReplyDecoded=false;
  b.socket=s; b.connecting=true; b.connected=false;
  SetStatus(b,L"Підключення...");
  SetButton(b,L"Відключити");
  Log(std::wstring(b.name)+L": встановлюється TCP-з'єднання з "+host+L":"+portText);
  // The timer completes non-blocking connect and services both independent sockets.
  (void)isRts;
}
void CompleteConnect(Backend& b,bool isRts) {
  if(!b.connecting||b.socket==INVALID_SOCKET) return;
  fd_set wr,ex; FD_ZERO(&wr); FD_ZERO(&ex); FD_SET(b.socket,&wr); FD_SET(b.socket,&ex);
  timeval tv{};
  int rc=select(0,nullptr,&wr,&ex,&tv);
  if(rc<=0) return;
  int err=0; int len=sizeof(err);
  getsockopt(b.socket,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&err),&len);
  if(FD_ISSET(b.socket,&ex)||err!=0) {
    Log(std::wstring(b.name)+L": TCP-помилка "+std::to_wstring(err));
    CloseBackend(b); return;
  }
  if(!FD_ISSET(b.socket,&wr)) return;
  b.connecting=false; b.connected=true;
  SetStatus(b,isRts?L"TCP є; очікується вхід":L"TCP є; протокол не активовано");
  Log(std::wstring(b.name)+L": TCP-з'єднання встановлено.");
  if(isRts) {
    b.tx=MakeRtsInitialPacket(ReadText(nickname));
    b.txOffset=0;
    Log(L"RTS DSP: підготовлено початковий пакет 0x4500, версія 101, ім'я UTF-16 (за декомпільованим клієнтом).");
  } else {
    Log(L"OpenRTS: TCP-канал відкрито, але протокол/авторизація ще не реалізовані; команди керування не надсилаються.");
  }
}
uint16_t Read16LE(const std::vector<unsigned char>& v,size_t p) {
  return static_cast<uint16_t>(v[p]) | (static_cast<uint16_t>(v[p+1])<<8);
}
uint32_t Read32LE(const std::vector<unsigned char>& v,size_t p) {
  return static_cast<uint32_t>(v[p]) | (static_cast<uint32_t>(v[p+1])<<8) |
         (static_cast<uint32_t>(v[p+2])<<16) | (static_cast<uint32_t>(v[p+3])<<24);
}
std::wstring Utf16LE(const std::vector<unsigned char>& v,size_t p,size_t chars) {
  std::wstring out; out.reserve(chars);
  for(size_t i=0;i<chars && p+1<v.size();++i) out.push_back(static_cast<wchar_t>(Read16LE(v,p+i*2)));
  return out;
}
void DecodeRtsStream(Backend& b,const unsigned char* data,size_t count) {
  b.rtsRx.insert(b.rtsRx.end(),data,data+count);
  auto& v=b.rtsRx;
  if(!b.rtsReplyDecoded && v.size()>=2) {
    const uint16_t code=Read16LE(v,0);
    const wchar_t* refusal=nullptr;
    switch(code) {
      case 0x4701: refusal=L"RTS DSP: відмова входу — це ім'я диспетчера вже зайняте."; break;
      case 0x4702: refusal=L"RTS DSP: відмова входу — сервер не приймає нових диспетчерів."; break;
      case 0x4703: refusal=L"RTS DSP: відмова входу — повторні/дубльовані початкові дані."; break;
      case 0x4704: refusal=L"RTS DSP: відмова входу — неочікувана помилка або несумісна версія рушія."; break;
      case 0x4705: refusal=L"RTS DSP: відмова входу — несумісний мережевий протокол RTS."; break;
      default: break;
    }
    if(refusal) {
      Log(refusal); b.terminalStatus=refusal; b.rtsReplyDecoded=true;
      v.erase(v.begin(),v.begin()+2);
    } else if(code==0x4600) {
      if(v.size()>=6) {
        const uint16_t version=Read16LE(v,2), chars=Read16LE(v,4);
        const size_t textEnd=6+static_cast<size_t>(chars)*2;
        if(chars<=4096 && v.size()>=textEnd) {
          const std::wstring info=Utf16LE(v,6,chars);
          std::wstring msg=L"RTS DSP: отримано відповідь 0x4600, версія ";
          msg+=std::to_wstring(version); msg+=L"; дані сервера: "; msg+=info;
          Log(msg);
          b.rtsReplyDecoded=true; b.rtsGreetingDecoded=true;
          SetStatus(b,L"RTS DSP: вхід підтверджено");
          size_t p=textEnd;
          // Observed greeting tail: reserved word, flags, UTF-16 route-key length and key.
          if(v.size()>=p+6) {
            const uint16_t reserved=Read16LE(v,p), flags=Read16LE(v,p+2), keyChars=Read16LE(v,p+4);
            if(keyChars<=256 && v.size()>=p+6+static_cast<size_t>(keyChars)*2) {
              const std::wstring key=Utf16LE(v,p+6,keyChars);
              Log(L"RTS DSP 0x4600: ідентифікатор маршруту: "+key+
                  L"; додаткові поля (поки без інтерпретації): "+std::to_wstring(reserved)+L", "+std::to_wstring(flags));
              p+=6+static_cast<size_t>(keyChars)*2;
              if(v.size()>=p+4) {
                std::wostringstream meta;
                meta<<L"RTS DSP 0x4600: числові поля сервера: ";
                for(size_t q=p;q+4<=v.size();q+=4) {
                  if(q>p) meta<<L", ";
                  meta<<Read32LE(v,q);
                }
                Log(meta.str());
              }
            }
          }
          v.erase(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(textEnd));
        }
      }
    } else {
      // Do not classify arbitrary first bytes as a failed login; TCP may split or coalesce frames.
      return;
    }
  }
  if(!b.rtsReplyDecoded || !b.rtsGreetingDecoded) return;
  // Observed 0x460A telemetry record: 0A 46, uint32 length=15,
  // uint32 object id, uint32 value, trailing 0A. Decode only this confirmed shape.
  for(;;) {
    size_t pos=v.size();
    for(size_t i=0;i+6<=v.size();++i) {
      if(v[i]==0x0A && v[i+1]==0x46 && v[i+2]==0x0F &&
         v[i+3]==0 && v[i+4]==0 && v[i+5]==0) { pos=i; break; }
    }
    if(pos==v.size()) {
      if(v.size()>14) v.erase(v.begin(),v.end()-14);
      break;
    }
    if(v.size()<pos+15) {
      if(pos>0) v.erase(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(pos));
      break;
    }
    if(v[pos+14]!=0x0A) {
      v.erase(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(pos+1));
      continue;
    }
    const uint32_t objectId=Read32LE(v,pos+6), value=Read32LE(v,pos+10);
    Log(L"RTS DSP 0x460A: об'єкт ID="+std::to_wstring(objectId)+L", значення="+std::to_wstring(value));
    v.erase(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(pos+15));
  }
}
void ServiceBackend(Backend& b,bool isRts) {
  if(b.connecting) CompleteConnect(b,isRts);
  if(!b.connected||b.socket==INVALID_SOCKET) return;
  while(b.txOffset<b.tx.size()) {
    int n=send(b.socket,b.tx.data()+b.txOffset,static_cast<int>(b.tx.size()-b.txOffset),0);
    if(n>0) { b.txOffset+=static_cast<size_t>(n); continue; }
    int e=WSAGetLastError(); if(e==WSAEWOULDBLOCK) break;
    Log(std::wstring(b.name)+L": помилка відправлення "+std::to_wstring(e)); CloseBackend(b); return;
  }
  if(!b.tx.empty()&&b.txOffset==b.tx.size()) {
    Log(L"RTS DSP: початковий пакет 0x4500 передано TCP.");
    b.tx.clear(); b.txOffset=0;
  }
  char buf[2048];
  for(;;) {
    int n=recv(b.socket,buf,sizeof(buf),0);
    if(n>0) {
      std::wostringstream hex; hex<<b.name<<L" RX ("<<n<<L" байт): ";
      for(int i=0;i<n;i++) hex<<std::hex<<std::uppercase<<std::setw(2)<<std::setfill(L'0')<<(static_cast<unsigned>(static_cast<unsigned char>(buf[i])))<<L' ';
      Log(hex.str());
      if(isRts) DecodeRtsStream(b,reinterpret_cast<const unsigned char*>(buf),static_cast<size_t>(n));
      continue;
    }
    if(n==0) { Log(std::wstring(b.name)+L": сервер закрив з'єднання."); CloseBackend(b); return; }
    int e=WSAGetLastError(); if(e==WSAEWOULDBLOCK) break;
    Log(std::wstring(b.name)+L": помилка приймання "+std::to_wstring(e)); CloseBackend(b); return;
  }
}
void LoadSelectedRoute(size_t index) {
  if(index>=availableRoutes.size()) return;
  const auto& r=availableRoutes[index];
  Log(L"Вибрано маршрут: "+r.profile+L" / "+r.name);
  Log(L"Папка: "+r.folder.wstring());
  if(!r.tdb.empty()) Log(L"TDB: "+r.tdb.wstring());
  if(!r.trk.empty()) Log(L"TRK: "+r.trk.wstring());
  if(!r.rtst.empty()) Log(L"RTST: "+r.rtst.wstring());
  activeRouteData={};
  if(!r.rtsdb.empty()) {
    Log(L"RTSDB: "+r.rtsdb.wstring());
    activeRouteData=route_data::loadRtsdb(r.rtsdb);
    if(!activeRouteData.loaded) Log(L"Помилка читання RTSDB: "+activeRouteData.error);
  } else Log(L"RTSDB: файл у папці маршруту не знайдений.");
  if(!r.tdb.empty()) {
    Log(L"Читання геометрії TDB...");
    if(!route_data::loadTdb(activeRouteData,r.tdb))
      Log(L"Не вдалося розібрати геометрію TDB.");
  }
  Log(L"Дані маршруту: TDB-вузлів="+std::to_wstring(activeRouteData.trackNodes.size())+
      L", RTSDB-точок="+std::to_wstring(activeRouteData.routePoints.size())+
      L", маршрутів="+std::to_wstring(activeRouteData.trainRoutes.size())+
      L", траєкторій="+std::to_wstring(activeRouteData.trainPaths.size())+
      L", сигналів="+std::to_wstring(activeRouteData.signals.size())+
      L", стрілок="+std::to_wstring(activeRouteData.junctions.size()));
  control_board::SetRoute(&activeRouteData,r.name);
  if(boardWindow) InvalidateRect(boardWindow,nullptr,FALSE);
}
void RefreshRouteCatalog() {
  availableRoutes=route_catalog::Scan();
  SendMessageW(routeCombo,CB_RESETCONTENT,0,0);
  for(const auto& r:availableRoutes) {
    std::wstring label=r.profile+L"  /  "+r.name;
    SendMessageW(routeCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
  }
  if(!availableRoutes.empty()) {
    SendMessageW(routeCombo,CB_SETCURSEL,0,0);
    const auto& r=availableRoutes.front();
    Log(L"Маршрут із реєстру: "+r.profile+L" / "+r.name);
    LoadSelectedRoute(0);
  } else {
    Log(L"Маршрути не знайдено. Перевірте профілі Open Rails у HKCU\\Software\\OpenRails\\ORTS\\Folders та теку ROUTES.");
  }
}
HWND AddLabel(HWND w,const wchar_t* t,int x,int y,int width) {
  return CreateWindowW(L"STATIC",t,WS_CHILD|WS_VISIBLE,x,y,width,22,w,nullptr,nullptr,nullptr);
}
void CreateBackendRow(HWND w,Backend& b,int y,int idHost,int idPort,int idButton,int idStatus,const wchar_t* port) {
  AddLabel(w,b.name,18,y+4,95);
  b.host=CreateWindowW(L"EDIT",L"127.0.0.1",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,112,y,180,25,w,(HMENU)idHost,nullptr,nullptr);
  b.port=CreateWindowW(L"EDIT",port,WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,300,y,65,25,w,(HMENU)idPort,nullptr,nullptr);
  b.button=CreateWindowW(L"BUTTON",L"Підключити",WS_CHILD|WS_VISIBLE,374,y,112,26,w,(HMENU)idButton,nullptr,nullptr);
  b.status=CreateWindowW(L"STATIC",L"Не підключено",WS_CHILD|WS_VISIBLE,496,y+4,250,22,w,(HMENU)idStatus,nullptr,nullptr);
}
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b) {
  switch(m) {
  case WM_CREATE:
    AddLabel(w,L"Ім'я диспетчера RTS (до 15 символів):",18,18,260);
    nickname=CreateWindowW(L"EDIT",L"Dispatcher",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,280,14,205,26,w,(HMENU)NICK,nullptr,nullptr);
    CreateBackendRow(w,rts,58,HOST_RTS,PORT_RTS,BTN_RTS,STATUS_RTS,L"3410");
    CreateBackendRow(w,openrts,98,HOST_OPEN,PORT_OPEN,BTN_OPEN,STATUS_OPEN,L"800");
    AddLabel(w,L"Маршрут із реєстру Open Rails / MSTS:",18,136,260);
    routeCombo=CreateWindowW(L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|CBS_DROPDOWNLIST,280,132,700,300,w,(HMENU)ROUTE_SELECT,nullptr,nullptr);
    boardWindow=CreateWindowW(control_board::CLASS_NAME,L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,18,170,1628,620,w,nullptr,GetModuleHandleW(nullptr),nullptr);
    logLabel=AddLabel(w,L"Журнал з'єднань і сирих мережевих даних:",18,804,500);
    logBox=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL,18,830,1628,170,w,(HMENU)LOG,nullptr,nullptr);
    SetTimer(w,TIMER_ID,100,nullptr);
    Log(L"Пульт RTS DSP + OpenRTS. Сервери підключаються незалежно.");
    RefreshRouteCatalog();
    Log(L"RTS: початковий handshake 0x4500 реалізовано за декомпільованим файлом 3; розбір відповіді ще триває.");
    return 0;
  case WM_COMMAND:
    if(LOWORD(a)==BTN_RTS) { ConnectBackend(rts,true); return 0; }
    if(LOWORD(a)==BTN_OPEN) { ConnectBackend(openrts,false); return 0; }
    if(LOWORD(a)==ROUTE_SELECT && HIWORD(a)==CBN_SELCHANGE) {
      const int index=static_cast<int>(SendMessageW(routeCombo,CB_GETCURSEL,0,0));
      if(index>=0 && static_cast<size_t>(index)<availableRoutes.size()) {
        LoadSelectedRoute(static_cast<size_t>(index));
      }
      return 0;
    }
    break;
  case WM_SIZE: {
    const int clientW=static_cast<int>(LOWORD(b)), clientH=static_cast<int>(HIWORD(b));
    if(routeCombo) MoveWindow(routeCombo,280,132,std::max(240,clientW-300),300,TRUE);
    const int boardH=std::max(420,clientH-360);
    if(boardWindow) MoveWindow(boardWindow,18,170,std::max(500,clientW-36),boardH,TRUE);
    const int logY=170+boardH+28;
    if(logLabel) MoveWindow(logLabel,18,logY-24,500,22,TRUE);
    if(logBox) MoveWindow(logBox,18,logY,std::max(500,clientW-36),std::max(72,clientH-logY-18),TRUE);
    return 0;
  }
  case WM_TIMER:
    ServiceBackend(rts,true); ServiceBackend(openrts,false); return 0;
  case WM_DESTROY:
    KillTimer(w,TIMER_ID); CloseBackend(rts); CloseBackend(openrts);
    if(winsockStarted) WSACleanup();
    PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(w,m,a,b);
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR,int show) {
  WSADATA data{};
  if(WSAStartup(MAKEWORD(2,2),&data)!=0) return 1;
  winsockStarted=true;
  INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES}; InitCommonControlsEx(&cc);
  control_board::Register(h);
  WNDCLASSW wc{}; wc.lpfnWndProc=Proc; wc.hInstance=h; wc.lpszClassName=L"RTSDSPPultWindow";
  wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);
  RegisterClassW(&wc);
  HWND w=CreateWindowW(wc.lpszClassName,L"RTS DSP + OpenRTS — спільний диспетчерський пульт",
    WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1680,1080,nullptr,nullptr,h,nullptr);
  if(!w) { WSACleanup(); return 1; }
  ShowWindow(w,show); UpdateWindow(w);
  MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  return static_cast<int>(msg.wParam);
}
