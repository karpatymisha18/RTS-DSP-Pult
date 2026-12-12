#pragma once
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

namespace route_data {
struct Point { int tileX=0, tileZ=0; double x=0, y=0, z=0; int flags=0; };
struct RoutePoint { std::wstring name, station; int type=0; std::vector<Point> points; };
struct TrainRoute { int id=0; std::wstring name, station, start, end; };
struct TrainPath { int routeId=0; std::vector<Point> points; };
struct Signal { std::wstring name, aspect; Point position; int count=0, flags=0; };
struct Junction { int id=0, state=0; };
struct Data {
    std::vector<RoutePoint> routePoints;
    std::vector<TrainRoute> trainRoutes;
    std::vector<TrainPath> trainPaths;
    std::vector<Signal> signals;
    std::vector<Junction> junctions;
    bool loaded=false;
    std::wstring error;
};

inline std::wstring readText(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if(!f) return {};
    std::vector<unsigned char> b((std::istreambuf_iterator<char>(f)), {});
    if(b.size()>=2 && b[0]==0xff && b[1]==0xfe) {
        std::wstring out; out.reserve((b.size()-2)/2);
        for(size_t i=2;i+1<b.size();i+=2)
            out.push_back(static_cast<wchar_t>(b[i] | (static_cast<unsigned>(b[i+1])<<8)));
        return out;
    }
    if(b.size()>=2 && b[0]==0xfe && b[1]==0xff) {
        std::wstring out; out.reserve((b.size()-2)/2);
        for(size_t i=2;i+1<b.size();i+=2)
            out.push_back(static_cast<wchar_t>((static_cast<unsigned>(b[i])<<8) | b[i+1]));
        return out;
    }
    return std::wstring(b.begin(),b.end());
}
inline std::wstring blockBody(const std::wstring& src,const std::wstring& key) {
    const auto k=src.find(key);
    if(k==std::wstring::npos) return {};
    const auto open=src.find(L'(',k+key.size());
    if(open==std::wstring::npos) return {};
    int depth=0; bool quoted=false, escaped=false;
    for(size_t i=open;i<src.size();++i) {
        wchar_t c=src[i];
        if(quoted) { if(escaped) escaped=false; else if(c==L'\\') escaped=true; else if(c==L'"') quoted=false; continue; }
        if(c==L'"') { quoted=true; continue; }
        if(c==L'(') ++depth;
        else if(c==L')' && --depth==0) return src.substr(open+1,i-open-1);
    }
    return {};
}
inline std::vector<std::wstring> childBlocks(const std::wstring& src,const std::wstring& key) {
    std::vector<std::wstring> out;
    size_t pos=0;
    while((pos=src.find(key,pos))!=std::wstring::npos) {
        const size_t after=pos+key.size();
        if(pos>0 && (iswalnum(src[pos-1]) || src[pos-1]==L'_')) { pos=after; continue; }
        size_t open=src.find(L'(',after);
        if(open==std::wstring::npos) break;
        int depth=0; bool quoted=false, escaped=false; size_t end=open;
        for(;end<src.size();++end) {
            wchar_t c=src[end];
            if(quoted) { if(escaped) escaped=false; else if(c==L'\\') escaped=true; else if(c==L'"') quoted=false; continue; }
            if(c==L'"') { quoted=true; continue; }
            if(c==L'(') ++depth;
            else if(c==L')' && --depth==0) break;
        }
        if(end>=src.size()) break;
        out.push_back(src.substr(open+1,end-open-1));
        pos=end+1;
    }
    return out;
}
inline std::wstring strField(const std::wstring& b,const wchar_t* key) {
    std::wregex re(std::wstring(key)+L"\\s*\\(\\s*\"([^\"]*)\"");
    std::wsmatch m; return std::regex_search(b,m,re)?m[1].str():L"";
}
inline int intField(const std::wstring& b,const wchar_t* key,int fallback=0) {
    std::wregex re(std::wstring(key)+L"\\s*\\(\\s*(-?[0-9]+)");
    std::wsmatch m; return std::regex_search(b,m,re)?std::stoi(m[1].str()):fallback;
}
inline std::vector<double> numbers(const std::wstring& s) {
    static const std::wregex re(L"[-+]?(?:[0-9]+\\.?[0-9]*|\\.[0-9]+)(?:[eE][-+]?[0-9]+)?");
    std::vector<double> v;
    for(std::wsregex_iterator i(s.begin(),s.end(),re),e;i!=e;++i) v.push_back(std::stod(i->str()));
    return v;
}
inline std::vector<Point> parsePoints(const std::wstring& b,const wchar_t* key) {
    std::vector<Point> out;
    const auto section=blockBody(b,key);
    for(const auto& item:childBlocks(section,L"Point")) {
        auto n=numbers(item); if(n.size()<6) continue;
        out.push_back({static_cast<int>(n[0]),static_cast<int>(n[1]),n[2],n[3],n[4],static_cast<int>(n[5])});
    }
    return out;
}
inline Data loadRtsdb(const std::filesystem::path& path) {
    Data d; const auto src=readText(path);
    if(src.empty()) { d.error=L"Не вдалося прочитати RTSDB або файл порожній."; return d; }
    if(src.find(L"SIMISA")==std::wstring::npos) { d.error=L"Невідомий заголовок файлу RTSDB."; return d; }

    auto rp=blockBody(src,L"RoutePoints");
    for(const auto& b:childBlocks(rp,L"RoutePoint")) {
        RoutePoint p; p.name=strField(b,L"Name"); p.station=strField(b,L"StationName"); p.type=intField(b,L"PointType");
        auto one=blockBody(b,L"Point1"), two=blockBody(b,L"Point2");
        for(const auto& raw:{one,two}) { auto n=numbers(raw); if(n.size()>=6) p.points.push_back({static_cast<int>(n[0]),static_cast<int>(n[1]),n[2],n[3],n[4],static_cast<int>(n[5])}); }
        d.routePoints.push_back(std::move(p));
    }
    auto rr=blockBody(src,L"RouteTrainRoutes");
    for(const auto& b:childBlocks(rr,L"TrainRoute")) {
        TrainRoute r; r.id=intField(b,L"ID"); r.name=strField(b,L"Name"); r.station=strField(b,L"StationName");
        r.start=strField(b,L"Start"); r.end=strField(b,L"End"); d.trainRoutes.push_back(std::move(r));
    }
    auto paths=blockBody(src,L"RouteTrainPaths");
    for(const auto& b:childBlocks(paths,L"TrainPath")) {
        TrainPath p; p.routeId=intField(b,L"RouteID"); p.points=parsePoints(b,L"Points"); d.trainPaths.push_back(std::move(p));
    }
    auto sig=blockBody(src,L"SignalUnits");
    for(const auto& b:childBlocks(sig,L"SignalUnit")) {
        Signal x; x.name=strField(b,L"Name"); x.aspect=strField(b,L"DefaultAspect");
        x.count=intField(b,L"NumSigItems"); x.flags=intField(b,L"UnitFlags");
        auto n=numbers(blockBody(b,L"Position"));
        if(n.size()>=5) x.position={static_cast<int>(n[0]),static_cast<int>(n[1]),n[2],n[3],n[4],0};
        d.signals.push_back(std::move(x));
    }
    auto js=blockBody(src,L"JunctionDefaultStates");
    for(const auto& b:childBlocks(js,L"Junction")) { auto n=numbers(b); if(n.size()>=2) d.junctions.push_back({static_cast<int>(n[0]),static_cast<int>(n[1])}); }
    d.loaded=true;
    return d;
}
}
