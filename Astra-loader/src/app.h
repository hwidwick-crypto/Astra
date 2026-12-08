#pragma once
#include <windows.h>
#include <d3d11.h>
#include "ui.h"
#include "snow_model.h"
#include "preferences.h"
#include "loader.h"
#include "log.h"
#include <cstdint>
#include <string>
#include <vector>

void DrawWinter(ui::Canvas& c,const winter::World& world);

class App {
public:
    App(HWND window,ui::Fonts fonts,ID3D11ShaderResourceView* logo,float scale);
    void render(float dt);
    void setDpi(float scale);
    void showcase(const std::wstring& mode);
    Preferences preferences;
private:
    enum class Page { Home,Settings,Logs };
    HWND window_;
    ui::Fonts fonts_;
    ID3D11ShaderResourceView* logo_;
    float scale_=1,width_=1140,height_=760,time_=0,pageAge_=0,loginAge_=0;
    bool authenticated_=false,loggingIn_=false,showPassword_=false,loginError_=false;
    bool profileTab_=false,followLogs_=true;
    float toastAge_=0,sparkAge_=10;
    char username_[80]="",password_[80]="";
    std::string toastTitle_,toastBody_;
    Page page_=Page::Home;
    ui::Palette palette_;
    winter::World snow_;
    std::vector<winter::ShelfSpec> shelves_;
    loader::Session session_;
    loader::Stage shownStage_=loader::Stage::Idle;
    std::vector<logging::Entry> logCache_;
    std::uint64_t logRevision_=0,logSeenRevision_=0;
    void chrome(ui::Canvas& c,bool login);
    void login(ui::Canvas& c);
    void sidebar(ui::Canvas& c);
    void home(ui::Canvas& c);
    void settings(ui::Canvas& c);
    void appearance(ui::Canvas& c);
    void profile(ui::Canvas& c);
    void logs(ui::Canvas& c);
    void brand(ui::Canvas& c,float x,float y);
    void gameCard(ui::Canvas& c,ui::Rect r);
    void drawToast(ui::Canvas& c);
    void go(Page page,bool profile=false);
    void notify(const char* title,const char* body);
    void toggleWinter();
    void refreshLogs();
    void logoImage(ui::Canvas& c,ui::Rect rect,float alpha=1);
};