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
constexpr double TILE_SIZE=2048.0;
struct Point {
    int tileX=0,tileZ=0; double x=0,y=0,z=0; int flags=0;
    double worldX() const { return static_cast<double>(tileX)*TILE_SIZE+x; }
    double worldZ() const { return static_cast<double>(tileZ)*TILE_SIZE+z; }
};
struct RoutePoint { std::wstring name,station; int type=0; std::vector<Point> points; };
struct TrainRoute { int id=0; std::wstring name,station,start,end; };
struct TrainPath { int routeId=0; std::vector<Point> points; };
struct Signal { std::wstring name,aspect; Point position; int count=0,flags=0; };
struct Junction { int id=0,state=0; };
struct TrackNode { int id=0,kind=0; std::vector<Point> points; std::vector<std::pair<int,int>> pins; };
struct Data {
    std::vector<RoutePoint> routePoints;
    std::vector<TrainRoute> trainRoutes;
    std::vector<TrainPath> trainPaths;
    std::vector<Signal> signals;
    std::vector<Junction> junctions;
    std::vector<TrackNode> trackNodes;
    bool loaded=false,tdbLoaded=false;
    std::wstring error;
};
inline std::wstring readText(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary); if(!f) return {};
    std::vector<unsigned char> b((std::istreambuf_iterator<char>(f)),{});
    std::wstring out;
    if(b.size()>=2 && b[0]==0xff && b[1]==0xfe) {
        out.reserve((b.size()-2)/2);
        for(size_t i=2;i+1<b.size();i+=2) out.push_back(static_cast<wchar_t>(b[i]|(static_cast<unsigned>(b[i+1])<<8)));
    } else if(b.size()>=2 && b[0]==0xfe && b[1]==0xff) {
        out.reserve((b.size()-2)/2);
        for(size_t i=2;i+1<b.size();i+=2) out.push_back(static_cast<wchar_t>((static_cast<unsigned>(b[i])<<8)|b[i+1]));
    } else out.assign(b.begin(),b.end());
    return out;
}
inline std::wstring blockBody(const std::wstring& src,const std::wstring& key) {
    size_t k=src.find(key);
    while(k!=std::wstring::npos) {
        const size_t after=k+key.size();
        if((k==0 || !(iswalnum(src[k-1])||src[k-1]==L'_')) &&
           (after==src.size() || !(iswalnum(src[after])||src[after]==L'_'))) {
            size_t open=src.find(L'(',after); if(open==std::wstring::npos) return {};
            int depth=0; bool quoted=false,escaped=false;
            for(size_t i=open;i<src.size();++i) {
                wchar_t c=src[i];
                if(quoted) { if(escaped) escaped=false; else if(c==L'\\') escaped=true; else if(c==L'"') quoted=false; continue; }
                if(c==L'"') { quoted=true; continue; }
                if(c==L'(') ++depth; else if(c==L')' && --depth==0) return src.substr(open+1,i-open-1);
            }
            return {};
        }
        k=src.find(key,after);
    }
    return {};
}
inline std::vector<std::wstring> childBlocks(const std::wstring& src,const std::wstring& key) {
    std::vector<std::wstring> out; size_t pos=0;
    while((pos=src.find(key,pos))!=std::wstring::npos) {
        const size_t after=pos+key.size();
        if((pos>0 && (iswalnum(src[pos-1])||src[pos-1]==L'_')) ||
           (after<src.size() && (iswalnum(src[after])||src[after]==L'_'))) { pos=after; continue; }
        size_t open=src.find(L'(',after); if(open==std::wstring::npos) break;
        int depth=0; bool quoted=false,escaped=false; size_t end=open;
        for(;end<src.size();++end) {
            wchar_t c=src[end];
            if(quoted) { if(escaped) escaped=false; else if(c==L'\\') escaped=true; else if(c==L'"') quoted=false; continue; }
            if(c==L'"') { quoted=true; continue; }
            if(c==L'(') ++depth; else if(c==L')' && --depth==0) break;
        }
        if(end>=src.size()) break;
        out.push_back(src.substr(open+1,end-open-1)); pos=end+1;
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
inline Point pointFrom(const std::vector<double>& n,size_t at) {
    return {static_cast<int>(n[at]),static_cast<int>(n[at+1]),n[at+2],n[at+3],n[at+4],static_cast<int>(n[at+5])};
}
inline std::vector<Point> parsePoints(const std::wstring& b,const wchar_t* key) {
    std::vector<Point> out; auto section=blockBody(b,key);
    for(const auto& item:childBlocks(section,L"Point")) {
        auto n=numbers(item); if(n.size()>=6) out.push_back(pointFrom(n,0));
    }
    return out;
}
inline Data loadRtsdb(const std::filesystem::path& path) {
    Data d; const auto src=readText(path);
    if(src.empty()) { d.error=L"Не вдалося прочитати RTSDB або файл порожній."; return d; }
    if(src.find(L"SIMISA")==std::wstring::npos) { d.error=L"Невідомий заголовок RTSDB."; return d; }
    for(const auto& b:childBlocks(blockBody(src,L"RoutePoints"),L"RoutePoint")) {
        RoutePoint p; p.name=strField(b,L"Name"); p.station=strField(b,L"StationName"); p.type=intField(b,L"PointType");
        for(const wchar_t* key:{L"Point1",L"Point2"}) { auto n=numbers(blockBody(b,key)); if(n.size()>=6) p.points.push_back(pointFrom(n,0)); }
        d.routePoints.push_back(std::move(p));
    }
    for(const auto& b:childBlocks(blockBody(src,L"RouteTrainRoutes"),L"TrainRoute")) {
        TrainRoute r; r.id=intField(b,L"ID"); r.name=strField(b,L"Name"); r.station=strField(b,L"StationName");
        r.start=strField(b,L"Start"); r.end=strField(b,L"End"); d.trainRoutes.push_back(std::move(r));
    }
    for(const auto& b:childBlocks(blockBody(src,L"RouteTrainPaths"),L"TrainPath")) {
        TrainPath p; p.routeId=intField(b,L"RouteID"); p.points=parsePoints(b,L"Points"); d.trainPaths.push_back(std::move(p));
    }
    for(const auto& b:childBlocks(blockBody(src,L"SignalUnits"),L"SignalUnit")) {
        Signal x; x.name=strField(b,L"Name"); x.aspect=strField(b,L"DefaultAspect");
        x.count=intField(b,L"NumSigItems"); x.flags=intField(b,L"UnitFlags");
        auto n=numbers(blockBody(b,L"Position")); if(n.size()>=5) x.position={static_cast<int>(n[0]),static_cast<int>(n[1]),n[2],n[3],n[4],0};
        d.signals.push_back(std::move(x));
    }
    for(const auto& b:childBlocks(blockBody(src,L"JunctionDefaultStates"),L"Junction")) {
        auto n=numbers(b); if(n.size()>=2) d.junctions.push_back({static_cast<int>(n[0]),static_cast<int>(n[1])});
    }
    d.loaded=true; return d;
}
inline bool loadTdb(Data& d,const std::filesystem::path& path) {
    const auto src=readText(path); if(src.empty() || src.find(L"TrackDB")==std::wstring::npos) return false;
    const auto section=blockBody(src,L"TrackNodes");
    for(const auto& b:childBlocks(section,L"TrackNode")) {
        TrackNode node; auto first=numbers(b); if(first.empty()) continue;
        // The first number in a TrackNode block is its node index.
        node.id=static_cast<int>(first.front());
        const auto vector=blockBody(b,L"TrVectorNode");
        if(!vector.empty()) {
            node.kind=0;
            auto raw=numbers(blockBody(vector,L"TrVectorSections"));
            if(!raw.empty()) {
                const size_t count=static_cast<size_t>(std::max(0.0,raw[0]));
                constexpr size_t fields=16;
                for(size_t i=0;i<count && 1+(i+1)*fields<=raw.size();++i) {
                    const size_t a=1+i*fields;
                    // TrVectorSections record: section, shape, world tile/UID,
                    // flags, tile X/Z, local X/Y/Z, pitch/heading/roll.
                    node.points.push_back({static_cast<int>(raw[a+8]),static_cast<int>(raw[a+9]),
                        raw[a+10],raw[a+11],raw[a+12],static_cast<int>(raw[a+5])});
                }
            }
        } else if(!blockBody(b,L"TrJunctionNode").empty()) node.kind=1;
        else node.kind=2;
        auto pins=blockBody(b,L"TrPins");
        for(const auto& pin:childBlocks(pins,L"TrPin")) {
            auto n=numbers(pin); if(n.size()>=2) node.pins.emplace_back(static_cast<int>(n[0]),static_cast<int>(n[1]));
        }
        if(node.kind==0 && node.points.size()>1) d.trackNodes.push_back(std::move(node));
    }
    d.tdbLoaded=!d.trackNodes.empty(); return d.tdbLoaded;
}
}
