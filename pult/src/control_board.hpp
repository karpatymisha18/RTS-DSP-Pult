#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_set>
#include "route_data.hpp"

namespace control_board {
constexpr wchar_t CLASS_NAME[]=L"RTSDSPControlBoard";
constexpr COLORREF BG=RGB(25,31,34),GRID=RGB(42,49,52),RAIL=RGB(190,194,184);
constexpr COLORREF RAIL_DARK=RGB(91,99,98),TEXT=RGB(226,230,221),MUTED=RGB(151,163,160);
constexpr COLORREF GREEN=RGB(70,210,112),RED=RGB(235,75,67),YELLOW=RGB(244,190,58),BLUE=RGB(86,160,225);
struct State { int selectedX=-1,selectedY=-1; };
inline State state;
inline const route_data::Data* route=nullptr;
inline std::wstring routeLabel;
inline void SetRoute(const route_data::Data* d,const std::wstring& name) { route=d; routeLabel=name; }
inline void line(HDC dc,int x1,int y1,int x2,int y2,COLORREF c,int w=1) {
 HPEN p=CreatePen(PS_SOLID,w,c); auto old=SelectObject(dc,p); MoveToEx(dc,x1,y1,nullptr); LineTo(dc,x2,y2); SelectObject(dc,old); DeleteObject(p);
}
inline void fill(HDC dc,RECT r,COLORREF c) { HBRUSH b=CreateSolidBrush(c); FillRect(dc,&r,b); DeleteObject(b); }
inline void text(HDC dc,int x,int y,const std::wstring& s,COLORREF c=TEXT,int size=12,bool bold=false) {
 SetBkMode(dc,TRANSPARENT); SetTextColor(dc,c);
 HFONT f=CreateFontW(-size,0,0,0,bold?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 auto old=SelectObject(dc,f); TextOutW(dc,x,y,s.c_str(),static_cast<int>(s.size())); SelectObject(dc,old); DeleteObject(f);
}
inline void dot(HDC dc,int x,int y,COLORREF c,int r=3) {
 HBRUSH b=CreateSolidBrush(c); HPEN p=CreatePen(PS_SOLID,1,RGB(15,18,19)); auto ob=SelectObject(dc,b); auto op=SelectObject(dc,p);
 Ellipse(dc,x-r,y-r,x+r+1,y+r+1); SelectObject(dc,ob); SelectObject(dc,op); DeleteObject(b); DeleteObject(p);
}
inline void draw(HWND w,HDC dc) {
 RECT r{}; GetClientRect(w,&r); fill(dc,r,BG);
 const int width=r.right,height=r.bottom,top=44,bottom=height-34;
 fill(dc,{0,0,width,38},RGB(43,51,54));
 text(dc,12,12,L"РЕАЛЬНА КОЛІЙНА СХЕМА",TEXT,12,true);
 text(dc,230,13,routeLabel.empty()?L"Маршрут не вибрано":routeLabel,MUTED,11);
 if(!route || !route->tdbLoaded || route->trackNodes.empty()) {
   text(dc,30,85,L"Немає завантаженої геометрії TDB. Перевірте папку маршруту та файл .tdb.",YELLOW,14,true);
   text(dc,30,112,L"Після вибору маршруту тут відображатимуться реальні колії, сигнали, маршрутні точки та стрілки.",MUTED,11);
   return;
 }
 double minX=1e30,maxX=-1e30,minZ=1e30,maxZ=-1e30;
 auto add=[&](const route_data::Point& p){ minX=(std::min)(minX,p.worldX()); maxX=(std::max)(maxX,p.worldX()); minZ=(std::min)(minZ,p.worldZ()); maxZ=(std::max)(maxZ,p.worldZ()); };
 for(const auto& n:route->trackNodes) for(const auto& p:n.points) add(p);
 if(!(maxX>minX) || !(maxZ>minZ)) { text(dc,30,80,L"У TDB не знайдено придатних координат.",YELLOW,13); return; }
 const double pad=32.0, availW=(std::max)(1.0,width-2*pad),availH=(std::max)(1.0,bottom-top-2*pad);
 const double sx=availW/(maxX-minX),sz=availH/(maxZ-minZ),scale=(std::min)(sx,sz);
 const double ox=(width-(maxX-minX)*scale)*0.5,oy=top+(bottom-top-(maxZ-minZ)*scale)*0.5;
 auto screen=[&](const route_data::Point& p)->POINT {
   return {static_cast<LONG>(ox+(p.worldX()-minX)*scale),static_cast<LONG>(oy+(maxZ-p.worldZ())*scale)};
 };
 // Background grid in screen space.
 for(int x=0;x<width;x+=40) line(dc,x,top,x,bottom,GRID);
 for(int y=top;y<bottom;y+=40) line(dc,0,y,width,y,GRID);
 // Actual track vector nodes from TDB. Each node preserves its source section order.
 for(const auto& n:route->trackNodes) {
   std::vector<POINT> pts; pts.reserve(n.points.size());
   for(const auto& p:n.points) pts.push_back(screen(p));
   if(pts.size()<2) continue;
   HPEN dark=CreatePen(PS_SOLID,5,RAIL_DARK),light=CreatePen(PS_SOLID,2,RAIL);
   auto old=SelectObject(dc,dark); Polyline(dc,pts.data(),static_cast<int>(pts.size()));
   SelectObject(dc,light); Polyline(dc,pts.data(),static_cast<int>(pts.size()));
   SelectObject(dc,old); DeleteObject(dark); DeleteObject(light);
 }
 // RTSDB signal units are positioned in the same tile/local coordinate system.
 for(const auto& s:route->signals) {
   POINT p{static_cast<LONG>(ox+(s.position.worldX()-minX)*scale),static_cast<LONG>(oy+(maxZ-s.position.worldZ())*scale)};
   if(p.x<0||p.x>width||p.y<top||p.y>bottom) continue;
   dot(dc,p.x,p.y,s.aspect==L"STOP"?RED:GREEN,scale>0.08?4:2);
 }
 // Route points: type 1 is a named control point; type 2 commonly marks a
 // station track/platform span, drawn between Point1 and Point2.
 std::unordered_set<std::wstring> stationNames;
 for(const auto& rp:route->routePoints) {
   if(rp.points.empty()) continue;
   if(rp.type==2 && rp.points.size()>=2) {
     POINT a=screen(rp.points[0]),b=screen(rp.points[1]);
     line(dc,a.x,a.y,b.x,b.y,BLUE,2);
   } else {
     POINT p=screen(rp.points[0]); dot(dc,p.x,p.y,YELLOW,3);
   }
   if(!rp.station.empty() && stationNames.insert(rp.station).second && scale>0.018) {
     POINT p=screen(rp.points[0]); text(dc,p.x+5,p.y-13,rp.station,RGB(225,205,135),10,true);
   }
 }
 // Legend and parser diagnostics.
 fill(dc,{0,height-34,width,height},RGB(43,51,54));
 text(dc,12,height-23,L"КОЛІЇ TDB",RAIL,10,true);
 line(dc,105,height-17,135,height-17,RAIL,3);
 dot(dc,170,height-17,RED,4); text(dc,181,height-23,L"СИГНАЛИ RTSDB",MUTED,10);
 dot(dc,310,height-17,YELLOW,4); text(dc,321,height-23,L"МАРШРУТНІ ТОЧКИ",MUTED,10);
 text(dc,width-380,height-23,L"Вузлів: "+std::to_wstring(route->trackNodes.size())+
      L"  Сигналів: "+std::to_wstring(route->signals.size())+
      L"  Точок: "+std::to_wstring(route->routePoints.size()),MUTED,10);
}
inline LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b) {
 if(m==WM_PAINT) { PAINTSTRUCT ps{}; HDC dc=BeginPaint(w,&ps); draw(w,dc); EndPaint(w,&ps); return 0; }
 return DefWindowProcW(w,m,a,b);
}
inline bool Register(HINSTANCE h) {
 WNDCLASSW c{}; c.lpfnWndProc=Proc; c.hInstance=h; c.lpszClassName=CLASS_NAME;
 c.hCursor=LoadCursorW(nullptr,IDC_ARROW); c.hbrBackground=CreateSolidBrush(BG);
 return RegisterClassW(&c)!=0 || GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
}
}
