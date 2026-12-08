#pragma once
#include <string>

struct Preferences {
    int theme=0;
    bool winter=false, motion=true;
    float density=.7f;
    char nickname[80]="admin";
    void load();
    void save() const;
    static std::wstring path();
};
inline bool Authenticate(const char* user,const char* password) {
    return std::string(user)=="admin" && std::string(password)=="admin";
}
