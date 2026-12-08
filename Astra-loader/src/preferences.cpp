#include "preferences.h"
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <cstring>
#include <cmath>

std::wstring Preferences::path() {
    PWSTR base=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&base))) return {};
    const auto folder=std::filesystem::path(base)/L"RageLoader";
    CoTaskMemFree(base);
    std::error_code ec; std::filesystem::create_directories(folder,ec);
    if(ec) return {};
    return (folder/L"preferences.ini").wstring();
}
void Preferences::load() {
    const auto file=path(); if(file.empty()) return;
    std::ifstream in{std::filesystem::path(file)};
    std::string line;
    while(std::getline(in,line)) {
        const auto pos=line.find('='); if(pos==std::string::npos) continue;
        const auto key=line.substr(0,pos), value=line.substr(pos+1);
        try {
            if(key=="theme") theme=std::clamp(std::stoi(value),0,2);
            if(key=="winter") winter=value=="1";
            if(key=="motion") motion=value!="0";
            if(key=="density") {
                const float loaded=std::stof(value);
                if(std::isfinite(loaded)) density=std::clamp(loaded,0.f,1.f);
            }
            if(key=="nickname" && !value.empty() && value.size()<sizeof(nickname))
                strcpy_s(nickname,value.c_str());
        } catch(...) { /* A damaged optional preference keeps its default. */ }
    }
}
void Preferences::save() const {
    const auto file=path(); if(file.empty()) return;
    // Write then replace to keep partially written preferences out of normal startup.
    const std::filesystem::path final(file), temp(file+L".tmp");
    {
        std::ofstream out(temp,std::ios::trunc);
        if(!out) return;
        std::string name(nickname);
        name.erase(std::remove_if(name.begin(),name.end(),[](char c){return c=='\n'||c=='\r';}),name.end());
        out<<"version=1\ntheme="<<theme<<"\nwinter="<<int(winter)<<"\nmotion="<<int(motion)
           <<"\ndensity="<<density<<"\nnickname="<<name<<"\n";
        if(!out.good()) return;
    }
    MoveFileExW(temp.c_str(),final.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
