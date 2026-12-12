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
inline std::vector<std::wstring> stationNames() {
 std::vector<std::wstring> names;
 if(!route) return names;
 auto add=[&](const std::wstring& s) {
   if(s.empty()) return;
   if(std::find(names.begin(),names.end(),s)==names.end()) names.push_back(s);
 };
 for(const auto& p:route->routePoints) add(p.station);
 for(const auto& r:route->trainRoutes) add(r.station);
 return names;
}
inline int selectedStation=-1;
inline std::vector<std::wstring> cachedStations;
inline void draw(HWND w,HDC dc) {
 RECT r{}; GetClientRect(w,&r); fill(dc,r,BG);
 const int width=r.right,height=r.bottom,top=78,bottom=height-34;
 fill(dc,{0,0,width,36},RGB(43,51,54));
 text(dc,12,11,L"КОЛІЙНА СХЕМА СТАНЦІЙ",TEXT,12,true);
 text(dc,250,12,routeLabel.empty()?L"Маршрут не вибрано":routeLabel,MUTED,11);
 if(!route || !route->tdbLoaded || route->trackNodes.empty()) {
   text(dc,30,100,L"Немає завантаженої геометрії TDB. Перевірте папку маршруту та файл .tdb.",YELLOW,14,true); return;
 }
 cachedStations=stationNames();
 if(selectedStation>static_cast<int>(cachedStations.size())) selectedStation=-1;
 // Clickable tabs: whole route + one tab for every station found in RTSDB.
 int tabX=10;
 auto tab=[&](const std::wstring& label,bool active) {
   int tw=(std::max)(78,static_cast<int>(label.size())*8+22);
   RECT tr{tabX,40,tabX+tw,70}; fill(dc,tr,active?RGB(65,91,91):RGB(43,51,54));
   text(dc,tabX+10,49,label,active?TEXT:MUTED,10,active); tabX+=tw+4;
 };
 tab(L"Увесь маршрут",selectedStation==-1);
 for(size_t i=0;i<cachedStations.size();++i) tab(cachedStations[i],selectedStation==static_cast<int>(i));
 double minX=1e30,maxX=-1e30,minZ=1e30,maxZ=-1e30;
 auto add=[&](const route_data::Point& p){ minX=(std::min)(minX,p.worldX()); maxX=(std::max)(maxX,p.worldX()); minZ=(std::min)(minZ,p.worldZ()); maxZ=(std::max)(maxZ,p.worldZ()); };
 bool stationOnly=selectedStation>=0 && selectedStation<static_cast<int>(cachedStations.size());
 if(stationOnly) {
   const auto& name=cachedStations[static_cast<size_t>(selectedStation)];
   for(const auto& rp:route->routePoints) if(rp.station==name) for(const auto& p:rp.points) add(p);
   if(!(maxX>minX) || !(maxZ>minZ)) {
     for(const auto& n:route->trackNodes) for(const auto& p:n.points) add(p);
   } else {
     // Use the station's longer coordinate as its left-to-right axis. Extend
     // each end to the nearest signal outside the platform/route-point limits.
     const bool alongX=(maxX-minX)>=(maxZ-minZ);
     double lo=alongX?minX:minZ, hi=alongX?maxX:maxZ;
     const double centreOther=alongX?(minZ+maxZ)*0.5:(minX+maxX)*0.5;
     double before=1e30,after=1e30; double beforePos=lo,afterPos=hi;
     for(const auto& s:route->signals) {
       const double axis=alongX?s.position.worldX():s.position.worldZ();
       const double other=alongX?s.position.worldZ():s.position.worldX();
       if(std::abs(other-centreOther)>500.0) continue;
       if(axis<lo && lo-axis<before) { before=lo-axis; beforePos=axis; }
       if(axis>hi && axis-hi<after) { after=axis-hi; afterPos=axis; }
     }
     if(before<1e30) lo=beforePos; else lo-=150.0;
     if(after<1e30) hi=afterPos; else hi+=150.0;
     if(alongX) { minX=lo; maxX=hi; minZ-=250.0; maxZ+=250.0; }
     else { minZ=lo; maxZ=hi; minX-=250.0; maxX+=250.0; }
   }
 } else {
   for(const auto& n:route->trackNodes) for(const auto& p:n.points) add(p);
 }
 if(!(maxX>minX) || !(maxZ>minZ)) { text(dc,30,100,L"Для цієї станції не знайдено координат схеми.",YELLOW,13); return; }
 // The station schematic is deliberately landscape: the longer station axis
 // is mapped left-to-right, even when source world coordinates run north-south.
 const double spanX=maxX-minX,spanZ=maxZ-minZ;
 const double pad=32.0,availW=(std::max)(1.0,width-2*pad),availH=(std::max)(1.0,bottom-top-2*pad);
 const double scale=(std::min)(availW/spanX,availH/spanZ);
 const double ox=(width-spanX*scale)*0.5,oy=top+(bottom-top-spanZ*scale)*0.5;
 const bool rotate=stationOnly && spanZ>spanX;
 auto screen=[&](const route_data::Point& p)->POINT {
   double xx=p.worldX(),zz=p.worldZ();
   if(rotate) std::swap(xx,zz);
   double ax=rotate?minZ:minX, az=rotate?maxZ:maxZ;
   (void)az;
   return {static_cast<LONG>(ox+(xx-ax)*scale),static_cast<LONG>(oy+((rotate?maxX:maxZ)-(rotate?p.worldZ():p.worldZ()))*scale)};
 };
 // Use a common transform for route overview; station views rotate when their
 // dominant axis is Z, keeping the station throat on a horizontal screen axis.
 auto project=[&](double x,double z)->POINT {
   if(rotate) return {static_cast<LONG>(ox+(z-minZ)*scale),static_cast<LONG>(oy+(maxX-x)*scale)};
   return {static_cast<LONG>(ox+(x-minX)*scale),static_cast<LONG>(oy+(maxZ-z)*scale)};
 };
 for(int x=0;x<width;x+=40) line(dc,x,top,x,bottom,GRID);
 for(int y=top;y<bottom;y+=40) line(dc,0,y,width,y,GRID);
 for(const auto& n:route->trackNodes) {
   std::vector<POINT> pts; pts.reserve(n.points.size());
   for(const auto& p:n.points) pts.push_back(project(p.worldX(),p.worldZ()));
   if(pts.size()<2) continue;
   HPEN dark=CreatePen(PS_SOLID,5,RAIL_DARK),light=CreatePen(PS_SOLID,2,RAIL);
   auto old=SelectObject(dc,dark); Polyline(dc,pts.data(),static_cast<int>(pts.size()));
   SelectObject(dc,light); Polyline(dc,pts.data(),static_cast<int>(pts.size()));
   SelectObject(dc,old); DeleteObject(dark); DeleteObject(light);
 }
 for(const auto& s:route->signals) {
   POINT p=project(s.position.worldX(),s.position.worldZ());
   if(p.x<0||p.x>width||p.y<top||p.y>bottom) continue;
   COLORREF col=s.aspect==L"STOP"?RED:GREEN; dot(dc,p.x,p.y,col,4);
   if(!s.name.empty()) text(dc,p.x+6,p.y-15,s.name,TEXT,9,true);
 }
 for(const auto& rp:route->routePoints) {
   if(stationOnly && rp.station!=cachedStations[static_cast<size_t>(selectedStation)]) continue;
   if(rp.points.empty()) continue;
   if(rp.type==2 && rp.points.size()>=2) {
     POINT a=project(rp.points[0].worldX(),rp.points[0].worldZ()),b=project(rp.points[1].worldX(),rp.points[1].worldZ());
     line(dc,a.x,a.y,b.x,b.y,BLUE,3);
   } else {
     POINT p=project(rp.points[0].worldX(),rp.points[0].worldZ()); dot(dc,p.x,p.y,YELLOW,4);
     if(!rp.name.empty()) text(dc,p.x+5,p.y-13,rp.name,YELLOW,9,true);
   }
 }
 fill(dc,{0,height-34,width,height},RGB(43,51,54));
 text(dc,12,height-23,stationOnly?L"СТАНЦІЯ: "+cachedStations[static_cast<size_t>(selectedStation)]:L"УСЯ КОЛІЙНА МЕРЕЖА",TEXT,10,true);
 text(dc,width-390,height-23,L"Колійних вузлів: "+std::to_wstring(route->trackNodes.size())+
      L"  Сигналів: "+std::to_wstring(route->signals.size())+
      L"  Точок RTSDB: "+std::to_wstring(route->routePoints.size()),MUTED,10);
}
inline LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b) {
 if(m==WM_PAINT) { PAINTSTRUCT ps{}; HDC dc=BeginPaint(w,&ps); draw(w,dc); EndPaint(w,ps); return 0; }
 if(m==WM_LBUTTONDOWN) {
   const int x=GET_X_LPARAM(b), y=GET_Y_LPARAM(b);
   if(y>=40 && y<=70) {
     int tabX=10,hit=-2;
     auto test=[&](const std::wstring& label,int index) { int tw=(std::max)(78,static_cast<int>(label.size())*8+22); if(x>=tabX&&x<tabX+tw) hit=index; tabX+=tw+4; };
     test(L"Увесь маршрут",-1);
     for(size_t i=0;i<cachedStations.size();++i) test(cachedStations[i],static_cast<int>(i));
     if(hit!=-2) { selectedStation=hit; InvalidateRect(w,nullptr,FALSE); }
   }
   return 0;
 }
 return DefWindowProcW(w,m,a,b);
}
inline bool Register(HINSTANCE h) {
 WNDCLASSW c{}; c.lpfnWndProc=Proc; c.hInstance=h; c.lpszClassName=CLASS_NAME;
 c.hCursor=LoadCursorW(nullptr,IDC_ARROW); c.hbrBackground=CreateSolidBrush(BG);
 return RegisterClassW(&c)!=0 || GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
}
}
