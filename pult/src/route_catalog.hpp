#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>
#include <algorithm>
#include <cwctype>

namespace route_catalog {
struct Route {
    std::wstring profile;
    std::filesystem::path root;
    std::filesystem::path folder;
    std::filesystem::path tdb;
    std::filesystem::path trk;
    std::filesystem::path rtsdb;
    std::filesystem::path rtst;
    std::wstring name;
};

inline std::wstring RegistryString(HKEY hive, const wchar_t* key, const wchar_t* value) {
    HKEY h{};
    if (RegOpenKeyExW(hive, key, 0, KEY_READ | KEY_WOW64_64KEY, &h) != ERROR_SUCCESS)
        if (RegOpenKeyExW(hive, key, 0, KEY_READ | KEY_WOW64_32KEY, &h) != ERROR_SUCCESS) return {};
    DWORD type=0, bytes=0;
    if (RegQueryValueExW(h, value, nullptr, &type, nullptr, &bytes)!=ERROR_SUCCESS ||
        (type!=REG_SZ && type!=REG_EXPAND_SZ) || bytes<sizeof(wchar_t)) { RegCloseKey(h); return {}; }
    std::wstring out(bytes/sizeof(wchar_t),L'\0');
    if (RegQueryValueExW(h,value,nullptr,&type,reinterpret_cast<BYTE*>(out.data()),&bytes)!=ERROR_SUCCESS) {
        RegCloseKey(h); return {};
    }
    RegCloseKey(h);
    while(!out.empty() && out.back()==L'\0') out.pop_back();
    if(type==REG_EXPAND_SZ) {
        DWORD n=ExpandEnvironmentStringsW(out.c_str(),nullptr,0);
        if(n) { std::wstring expanded(n,L'\0'); ExpandEnvironmentStringsW(out.c_str(),expanded.data(),n); while(!expanded.empty()&&expanded.back()==L'\0') expanded.pop_back(); out=std::move(expanded); }
    }
    return out;
}

inline std::vector<std::pair<std::wstring,std::filesystem::path>> RootsFromRegistry() {
    std::vector<std::pair<std::wstring,std::filesystem::path>> roots;
    const wchar_t* profiles=L"Software\\OpenRails\\ORTS\\Folders";
    HKEY h{};
    if(RegOpenKeyExW(HKEY_CURRENT_USER,profiles,0,KEY_READ,&h)==ERROR_SUCCESS) {
        for(DWORD i=0;;++i) {
            wchar_t name[512]{}; DWORD nameLen=512, type=0, bytes=0;
            LONG rc=RegEnumValueW(h,i,name,&nameLen,nullptr,&type,nullptr,&bytes);
            if(rc==ERROR_NO_MORE_ITEMS) break;
            if(rc!=ERROR_SUCCESS || (type!=REG_SZ && type!=REG_EXPAND_SZ) || bytes<sizeof(wchar_t)) continue;
            std::wstring path(bytes/sizeof(wchar_t),L'\0');
            if(RegQueryValueExW(h,name,nullptr,&type,reinterpret_cast<BYTE*>(path.data()),&bytes)!=ERROR_SUCCESS) continue;
            while(!path.empty()&&path.back()==L'\0') path.pop_back();
            if(type==REG_EXPAND_SZ) {
                DWORD n=ExpandEnvironmentStringsW(path.c_str(),nullptr,0);
                if(n) { std::wstring expanded(n,L'\0'); ExpandEnvironmentStringsW(path.c_str(),expanded.data(),n); while(!expanded.empty()&&expanded.back()==L'\0') expanded.pop_back(); path=std::move(expanded); }
            }
            if(!path.empty()) roots.emplace_back(name,std::filesystem::path(path));
        }
        RegCloseKey(h);
    }
    const wchar_t* keys[]={
        L"SOFTWARE\\Microsoft\\Microsoft Games\\Train Simulator\\1.0",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Microsoft Games\\Train Simulator\\1.0"
    };
    for(const auto* key:keys) {
        for(const auto* value:{L"Path",L"InstallationPath"}) {
            auto p=RegistryString(HKEY_LOCAL_MACHINE,key,value);
            if(p.empty()) p=RegistryString(HKEY_CURRENT_USER,key,value);
            if(!p.empty()) roots.emplace_back(L"MSTS",std::filesystem::path(p));
        }
    }
    std::vector<std::pair<std::wstring,std::filesystem::path>> unique;
    for(auto& entry:roots) {
        std::error_code ec;
        auto p=std::filesystem::weakly_canonical(entry.second,ec);
        if(ec) p=entry.second;
        bool seen=false;
        for(const auto& old:unique) {
            std::error_code e2;
            auto q=std::filesystem::weakly_canonical(old.second,e2);
            if((e2?old.second:q)==p) { seen=true; break; }
        }
        if(!seen) unique.emplace_back(entry.first,p);
    }
    return unique;
}

inline std::vector<Route> Scan() {
    std::vector<Route> routes;
    for(const auto& [profile,root]:RootsFromRegistry()) {
        std::error_code ec;
        auto routesDir=root;
        if(!std::filesystem::is_directory(routesDir/L"ROUTES",ec)) {
            if(std::filesystem::is_directory(routesDir/L"Routes",ec)) routesDir/=L"Routes";
            else continue;
        } else routesDir/=L"ROUTES";
        for(std::filesystem::directory_iterator it(routesDir,ec),end; !ec && it!=end; it.increment(ec)) {
            if(!it->is_directory(ec)) continue;
            Route r; r.profile=profile; r.root=root; r.folder=it->path(); r.name=r.folder.filename().wstring();
            for(std::filesystem::directory_iterator f(r.folder,ec),fe; !ec && f!=fe; f.increment(ec)) {
                if(!f->is_regular_file(ec)) continue;
                auto ext=f->path().extension().wstring();
                std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return static_cast<wchar_t>(towlower(c));});
                if(ext==L".tdb" && r.tdb.empty()) r.tdb=f->path();
                if(ext==L".trk" && r.trk.empty()) r.trk=f->path();
                if(ext==L".rtsdb" && r.rtsdb.empty()) r.rtsdb=f->path();
                if(ext==L".rtst" && r.rtst.empty()) r.rtst=f->path();
            }
            if(!r.tdb.empty()) routes.push_back(std::move(r));
        }
    }
    return routes;
}
}
