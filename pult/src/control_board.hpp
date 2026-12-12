#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <string>

namespace control_board {
constexpr wchar_t CLASS_NAME[] = L"RTSDSPControlBoard";
constexpr COLORREF BG = RGB(37, 43, 46);
constexpr COLORREF GRID = RGB(54, 61, 64);
constexpr COLORREF RAIL = RGB(190, 190, 178);
constexpr COLORREF RAIL_DARK = RGB(85, 91, 91);
constexpr COLORREF PANEL = RGB(48, 55, 58);
constexpr COLORREF TEXT = RGB(226, 228, 218);
constexpr COLORREF MUTED = RGB(155, 165, 162);
constexpr COLORREF GREEN = RGB(75, 205, 112);
constexpr COLORREF RED = RGB(232, 76, 68);
constexpr COLORREF YELLOW = RGB(242, 190, 58);
constexpr COLORREF BLUE = RGB(90, 160, 220);

struct State {
  int station = 0;
  int selectedX = -1;
  int selectedY = -1;
  int mode = 0;
};
inline State state;

inline void line(HDC dc,int x1,int y1,int x2,int y2,COLORREF color,int width=2) {
  HPEN p=CreatePen(PS_SOLID,width,color); auto old=SelectObject(dc,p);
  MoveToEx(dc,x1,y1,nullptr); LineTo(dc,x2,y2);
  SelectObject(dc,old); DeleteObject(p);
}
inline void fill(HDC dc,RECT r,COLORREF color) {
  HBRUSH b=CreateSolidBrush(color); FillRect(dc,&r,b); DeleteObject(b);
}
inline void text(HDC dc,int x,int y,const wchar_t* s,COLORREF color=TEXT,int size=12,bool bold=false) {
  SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
  HFONT f=CreateFontW(-size,0,0,0,bold?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
    OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
  auto old=SelectObject(dc,f); TextOutW(dc,x,y,s,lstrlenW(s)); SelectObject(dc,old); DeleteObject(f);
}
inline void lamp(HDC dc,int x,int y,COLORREF c,const wchar_t* label) {
  HBRUSH b=CreateSolidBrush(c); HPEN p=CreatePen(PS_SOLID,1,RGB(20,23,24));
  auto ob=SelectObject(dc,b); auto op=SelectObject(dc,p);
  Ellipse(dc,x-6,y-6,x+7,y+7);
  SelectObject(dc,ob); SelectObject(dc,op); DeleteObject(b); DeleteObject(p);
  text(dc,x+10,y-8,label,MUTED,10);
}
inline void track(HDC dc,int x1,int y1,int x2,int y2) {
  line(dc,x1,y1,x2,y2,RAIL_DARK,8);
  line(dc,x1,y1,x2,y2,RAIL,3);
  // sleepers
  if(y1==y2) for(int x=x1+12;x<x2;x+=22) line(dc,x,y1-7,x,y1+7,RAIL_DARK,2);
  if(x1==x2) for(int y=y1+12;y<y2;y+=22) line(dc,x1-7,y,x1+7,y,RAIL_DARK,2);
}
inline void draw(HWND w,HDC dc) {
  RECT r{}; GetClientRect(w,&r); fill(dc,r,BG);
  const int width=r.right, height=r.bottom;
  // Station tabs and tool strip, in the spirit of Simstra's control-board form.
  fill(dc,{0,0,width,38},PANEL);
  const wchar_t* tabs[]={L"Малохитовка",L"Малохитовка ОР",L"Савелово",L"Одеса"};
  int tx=12;
  for(int i=0;i<4;i++) {
    RECT tr{tx,5,tx+142,33}; fill(dc,tr,state.station==i?RGB(83,101,91):RGB(59,67,70));
    text(dc,tx+10,13,tabs[i],state.station==i?RGB(255,255,255):MUTED,11,state.station==i);
    tx+=148;
  }
  text(dc,width-270,13,L"ПОЛЕ УПРАВЛІННЯ  •  РЕЖИМ ОГЛЯДУ",MUTED,10,true);
  // grid
  const int left=34, top=70, cw=42, ch=38;
  for(int x=left;x<width-15;x+=cw) line(dc,x,top,x,height-48,GRID,1);
  for(int y=top;y<height-40;y+=ch) line(dc,left,y,width-15,y,GRID,1);
  // track diagram
  int y1=top+ch*2, y2=top+ch*4, y3=top+ch*6;
  int x1=left+cw, x2=left+cw*7, x3=left+cw*13, x4=left+cw*20;
  track(dc,x1,y1,x4,y1);
  track(dc,x1,y2,x4,y2);
  track(dc,x2,y3,x3,y3);
  track(dc,x2,y1,x2,y3);
  track(dc,x3,y2,x3,y3);
  // turnout diagonals
  line(dc,x2,y1,x2+cw*2,y2,RAIL_DARK,8); line(dc,x2,y1,x2+cw*2,y2,RAIL,3);
  line(dc,x3-cw*2,y2,x3,y1,RAIL_DARK,8); line(dc,x3-cw*2,y2,x3,y1,RAIL,3);
  // block occupancy markers (neutral placeholders until live decoder is implemented)
  for(int i=0;i<5;i++) {
    int xx=x1+cw*(i*4+1);
    RECT b{xx,y1-13,xx+cw*3,y1-9}; fill(dc,b,RGB(99,116,105));
    RECT c{xx,y2+9,xx+cw*3,y2+13}; fill(dc,c,RGB(99,116,105));
  }
  // signals
  lamp(dc,x1+cw,y1-22,GREEN,L"Ч1");
  lamp(dc,x2-cw,y1-22,RED,L"М1");
  lamp(dc,x3+cw,y2-22,YELLOW,L"Н2");
  lamp(dc,x4-cw,y2-22,RED,L"Ч2");
  // crossing and platform labels
  text(dc,x2+cw*2,y2+18,L"ПЕРЕЇЗД №1",YELLOW,10,true);
  line(dc,x2+cw*2,y2+4,x2+cw*2+36,y2+4,YELLOW,3);
  text(dc,x1+cw*2,y1+20,L"ГОЛОВНА КОЛІЯ",MUTED,10);
  text(dc,x1+cw*2,y2+20,L"2 КОЛІЯ",MUTED,10);
  text(dc,x2+cw*2,y3+20,L"СТАНЦІЙНА ГІРКА",MUTED,10);
  // switches
  lamp(dc,x2+cw*2,y1+2,BLUE,L"СО-1");
  lamp(dc,x3-cw*2,y2+2,BLUE,L"СО-2");
  // selected cell outline
  if(state.selectedX>=0 && state.selectedY>=0) {
    RECT sr{left+state.selectedX*cw,top+state.selectedY*ch,
            left+(state.selectedX+1)*cw,top+(state.selectedY+1)*ch};
    HPEN p=CreatePen(PS_SOLID,2,YELLOW); auto old=SelectObject(dc,p);
    auto ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH)); Rectangle(dc,sr.left,sr.top,sr.right,sr.bottom);
    SelectObject(dc,ob); SelectObject(dc,old); DeleteObject(p);
  }
  // legend / status bar
  fill(dc,{0,height-34,width,height},PANEL);
  text(dc,12,height-24,L"ІНДИКАЦІЯ:",TEXT,10,true);
  lamp(dc,108,height-17,GREEN,L"ВІЛЬНО");
  lamp(dc,205,height-17,RED,L"ЗАЙНЯТО / ЗАБОРОНА");
  lamp(dc,365,height-17,YELLOW,L"НЕВІДОМИЙ СТАН");
  lamp(dc,535,height-17,BLUE,L"СТРІЛКА");
  std::wstring sel=L"Комірка: ";
  if(state.selectedX<0) sel+=L"—"; else sel+=std::to_wstring(state.selectedX+1);
  sel += L" / ";
  if(state.selectedY<0) sel+=L"—"; else sel+=std::to_wstring(state.selectedY+1);
  text(dc,width-190,height-24,sel.c_str(),MUTED,10);
}
inline LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b) {
  switch(m) {
    case WM_PAINT: { PAINTSTRUCT ps{}; HDC dc=BeginPaint(w,&ps); draw(w,dc); EndPaint(w,&ps); return 0; }
    case WM_LBUTTONDOWN: {
      int x=LOWORD(b), y=HIWORD(b);
      if(y<38) { state.station=std::clamp(x/148,0,3); InvalidateRect(w,nullptr,FALSE); return 0; }
      RECT r{}; GetClientRect(w,&r);
      if(y>=70 && y<r.bottom-40 && x>=34) {
        state.selectedX=std::max(0,(x-34)/42); state.selectedY=std::max(0,(y-70)/38);
        InvalidateRect(w,nullptr,FALSE);
      }
      return 0;
    }
  }
  return DefWindowProcW(w,m,a,b);
}
inline bool Register(HINSTANCE h) {
  WNDCLASSW c{}; c.lpfnWndProc=Proc; c.hInstance=h; c.lpszClassName=CLASS_NAME;
  c.hCursor=LoadCursorW(nullptr,IDC_ARROW); c.hbrBackground=CreateSolidBrush(BG);
  return RegisterClassW(&c)!=0 || GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
}
}
