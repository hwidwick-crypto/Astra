#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <shellapi.h>

namespace {
float Ease(float t) { t=std::clamp(t,0.f,1.f);return 1-std::pow(1-t,3.f); }
bool Inside(ImVec2 p,ui::Rect r) { return p.x>=r.x&&p.x<=r.x+r.w&&p.y>=r.y&&p.y<=r.y+r.h; }

void OpenLogFile() {
    const std::wstring path=logging::FilePath();
    if(path.empty()) {
        MessageBoxW(nullptr,L"The log file is not available.",L"Astra",MB_OK|MB_ICONWARNING);
        return;
    }
    ShellExecuteW(nullptr,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
}

ImVec4 LevelColor(const ui::Palette& p,logging::Level level) {
    switch(level) {
    case logging::Level::Success: return p.accent;
    case logging::Level::Warning: return p.warning;
    case logging::Level::Error: return p.danger;
    case logging::Level::Trace: return p.subtle;
    default: return p.muted;
    }
}

// The toast body is one line; long driver errors are cut with an ellipsis and
// stay readable in full on the Logs page.
std::string Shorten(const char* text,size_t limit) {
    std::string value=text?text:"";
    if(value.size()<=limit) return value;
    value.resize(limit);
    value+="...";
    return value;
}
}
App::App(HWND w,ui::Fonts f,ID3D11ShaderResourceView* logo,float scale)
    :window_(w),fonts_(f),logo_(logo),scale_(scale) {
    preferences.load();palette_=ui::Theme(preferences.theme);shelves_.reserve(5);setDpi(scale);
}
void App::setDpi(float scale) { scale_=scale;ui::ApplyTheme(palette_,scale_); }
void App::showcase(const std::wstring& mode) {
    if(mode==L"home"||mode==L"winter"||mode==L"settings"||mode==L"profile")authenticated_=true;
    if(mode==L"winter") {
        preferences.winter=true;
        snow_.addBall({810,596},36);snow_.addBall({810,534},26);snow_.addBall({810,490},18);
    }
    if(mode==L"settings"||mode==L"profile"){page_=Page::Settings;profileTab_=mode==L"profile";}
}
void App::notify(const char* title,const char* body){
    toastTitle_=title;toastBody_=Shorten(body,62);toastAge_=4.5f;
}
void App::go(Page page,bool profile){if(page_!=page||profileTab_!=profile)pageAge_=0;page_=page;profileTab_=profile;}
void App::toggleWinter(){preferences.winter=!preferences.winter;snow_.reset();preferences.save();}
void App::refreshLogs() {
    const std::uint64_t revision=logging::Revision();
    if(revision==logRevision_) return;
    logRevision_=revision;
    logCache_=logging::Entries();
}
void App::brand(ui::Canvas& c,float x,float y){c.text(x,y,"Astra",24,c.p.text,c.fonts.semibold);}
void App::chrome(ui::Canvas& c,bool loginScreen){
    if(loginScreen)brand(c,32,18);
    if(c.iconButton("minimize",ui::Icon::Minus,{width_-88,15,32,32},"Minimize"))ShowWindow(window_,SW_MINIMIZE);
    if(c.iconButton("close",ui::Icon::Close,{width_-47,15,32,32},"Close"))PostMessageW(window_,WM_CLOSE,0,0);
}
void App::logoImage(ui::Canvas& c,ui::Rect r,float alpha){
    if(logo_)c.d->AddImage((ImTextureID)(intptr_t)logo_,c.at(r.x,r.y),c.at(r.x+r.w,r.y+r.h),
        {0,0},{1,1},c.col({1,1,1,alpha}));
}
void App::sidebar(ui::Canvas& c){
    // A single-product launcher uses a compact header rather than a sidebar.
    c.rect({0,0,width_,64},c.p.sidebar,0);c.line(0,64,width_,64,c.p.border);brand(c,32,17);
    const auto tab=[&](const char* id,const char* label,float x,Page page){
        if(c.button(id,label,{x,13,100,38},ui::Icon::None,ui::ButtonKind::Ghost))go(page);
        if(page_==page)c.rect({x+21,62,58,2},c.p.accent,0);
    };
    tab("library","Library",174,Page::Home);tab("settings","Settings",282,Page::Settings);
    const float profileX=width_-261;
    tab("logs","Logs",390,Page::Logs);
    if(c.button("profile","",{profileX,14,145,36},ui::Icon::None,ui::ButtonKind::Ghost))go(Page::Settings,true);
    c.icon(ui::Icon::User,profileX+9,23,18,c.p.muted);
    c.d->PushClipRect(c.at(profileX+36,15),c.at(profileX+122,49),true);
    c.text(profileX+37,23,preferences.nickname,15,c.p.muted);c.d->PopClipRect();
    c.icon(ui::Icon::Chevron,profileX+123,24,15,c.p.subtle);
}
void App::gameCard(ui::Canvas& c,ui::Rect r){
    c.rect(r,c.p.surface,8);c.border(r,c.p.border,8);
    const ui::Rect cover{r.x+1,r.y+1,204,r.h-2};
    c.rect(cover,ui::Rgba(11,11,11),7);
    c.line(cover.x+cover.w,cover.y,cover.x+cover.w,cover.y+cover.h,c.p.border);
    const float cx=cover.x+cover.w*.5f,cy=cover.y+cover.h*.45f;
    logoImage(c,{cx-55,cy-52,110,104});
    c.text(cover.x+22,cover.y+cover.h-57,"RAGE:MP",19,c.p.text,c.fonts.semibold);
    c.text(cover.x+22,cover.y+cover.h-29,"Grand Theft Auto V",14,c.p.subtle);

    const auto status=session_.Snapshot();
    const float x=r.x+236,right=r.x+r.w-28;
    // The status block is drawn with the mouse position saved first: widgets
    // registered later must not inherit the last text position.
    const ImVec2 mouse=ImGui::GetIO().MousePos;

    c.text(x,r.y+26,"RAGE:MP",32,c.p.text,c.fonts.semibold);
    c.text(x,r.y+72,"Multiplayer for Grand Theft Auto V",16,c.p.muted);
    c.line(x,r.y+111,right,r.y+111,c.p.border);

    // Driver row: the real device state, not a preview value.
    const char* driver="Not loaded";ImVec4 driverColor=c.p.text;
    if(status.busy&&status.stage==loader::Stage::Mapping){driver="Mapping...";driverColor=c.p.warning;}
    else if(status.driverLoaded)driver="Loaded";
    else if(status.stage==loader::Stage::Failed)driverColor=c.p.danger;
    c.text(x,r.y+131,"Driver",15,c.p.muted);
    c.text(right-c.textWidth(driver,15),r.y+131,driver,15,driverColor);

    // Target row: the real GTA5.exe process found by the Toolhelp snapshot.
    char target[96]="GTA 5.exe — not found";
    ImVec4 targetColor=c.p.subtle;
    if(status.gameDetected) {
        snprintf(target,sizeof(target),"GTA5.exe · pid %lu",status.gamePid);
        targetColor=c.p.text;
    } else if(status.busy&&status.stage==loader::Stage::WaitingForGame) {
        snprintf(target,sizeof(target),"Waiting for GTA5.exe");
        targetColor=c.p.text;
    }
    c.text(x,r.y+166,"Target",15,c.p.muted);
    c.text(right-c.textWidth(target,15),r.y+166,target,15,targetColor);

    // Status row: the current stage plus its explanation.
    const char* headline=status.headline.empty()?"Not started":status.headline.c_str();
    c.text(x,r.y+202,"Status",15,c.p.muted);
    c.text(right-c.textWidth(headline,15),r.y+202,headline,15,
        status.stage==loader::Stage::Failed?c.p.danger:c.p.text);
    if(!status.detail.empty()) {
        char detail[256]{};
        snprintf(detail,sizeof(detail),"%s",status.detail.c_str());
        c.d->PushClipRect(c.at(x,r.y+223),c.at(right,r.y+246),true);
        c.text(x,r.y+226,detail,14,c.p.subtle);
        c.d->PopClipRect();
    }

    // Buttons stay real ImGui widgets, so the cursor is placed explicitly.
    // No tooltip: the Status row above already explains what the button does.
    const float buttonY=r.y+r.h-69;
    const char* label="Inject";
    if(status.busy) {
        switch(status.stage) {
        case loader::Stage::Mapping:label="Mapping driver...";break;
        case loader::Stage::WaitingForGame:label="Waiting for game...";break;
        case loader::Stage::Injecting:label="Injecting...";break;
        default:label="Preparing...";break;
        }
    } else if(status.stage==loader::Stage::Failed)label="Retry";
    else if(status.stage==loader::Stage::Ready)label="Inject again";
    ImGui::SetCursorScreenPos(c.at(x,buttonY));
    ImGui::BeginDisabled(status.busy);
    const bool pressed=c.button("initialize",label,{x,buttonY,168,42},ui::Icon::None,ui::ButtonKind::Primary);
    ImGui::EndDisabled();
    if(pressed)session_.Start();
    if(status.busy){
        ImGui::SetCursorScreenPos(c.at(x+180,buttonY));
        if(c.button("cancel","Cancel",{x+180,buttonY,108,42},ui::Icon::None,ui::ButtonKind::Ghost))
            session_.Cancel();
    }
    c.text(right-c.textWidth("Version 1.0",14),r.y+r.h-55,"Version 1.0",14,c.p.subtle);

    // Indeterminate activity bar while the worker thread is busy.
    if(status.busy) {
        const float track=right-x,segment=track*.24f;
        const float travel=std::fmod(time_*.55f,1.f);
        c.rect({x,r.y+r.h-21,track,2},c.p.border,0);
        c.rect({x+(track-segment)*travel,r.y+r.h-21,segment,2},c.p.accent,0);
    }

    const ImVec2 logical{mouse.x/scale_,mouse.y/scale_};
    if(Inside(logical,cover)&&ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)){
        sparkAge_=0;if(preferences.winter)snow_.burst({cx,cy},36,true);
    }
    if(sparkAge_<.8f){
        const float t=sparkAge_/.8f;
        for(int i=0;i<12;++i){
            const float a=i*2.399963f,rr=60+50*t;auto color=c.p.accent;color.w=1-t;
            c.circle(cx+std::cos(a)*rr,cy+std::sin(a)*rr,1.8f,color);
        }
    }
}
void App::home(ui::Canvas& c){
    const float x=32,w=width_-64;
    const float offset=preferences.motion?(1-Ease(pageAge_/.22f))*5:0;
    c.text(x,99,"Library",28,c.p.text,c.fonts.semibold);c.text(x+96,110,"1 product",14,c.p.subtle);
    if(c.button("view-log","View log",{width_-150,94,118,34},ui::Icon::None,ui::ButtonKind::Ghost))go(Page::Logs);
    const ui::Rect card{x,156+offset,w,318};gameCard(c,card);
    const float y=501;
    c.icon(ui::Icon::Snow,x+1,y+3,20,c.p.muted);c.text(x+33,y,"Новый год",16,c.p.text);
    if(c.toggle("winter-shortcut",preferences.winter,width_-75,y)){snow_.reset();preferences.save();}
    c.text(x+33,y+28,preferences.winter?"Move to sweep snow. Hold to collect a snowball.":"Snowfall and interactive snowballs",14,c.p.muted);
    if(preferences.winter){
        c.text(x,height_-91,"Stack three snowballs to build a snowman.",14,c.p.subtle);
        if(c.button("clear-snow","Reset snow",{width_-147,height_-102,115,34},ui::Icon::None,ui::ButtonKind::Ghost))snow_.reset();
    }
    shelves_.push_back({1,card.x+9,card.x+card.w-9,card.y+1});
}
void App::login(ui::Canvas& c){
    const float formW=std::min(360.f,width_-64);
    const float x=std::floor((width_-formW)*.5f);
    const float y=std::max(96.f,std::floor((height_-422.f)*.5f)+16.f);
    c.text(x,y,"Sign in to Astra",28,c.p.text,c.fonts.semibold);
    c.text(x,y+48,"Enter your account details to continue.",15,c.p.muted);
    c.text(x,y+104,"Username",15,c.p.text);
    ImGui::BeginDisabled(loggingIn_);
    const bool userEnter=c.input("username","Username",username_,sizeof(username_),{x,y+132,formW,48},ui::Icon::User);
    c.text(x,y+208,"Password",15,c.p.text);
    const bool passEnter=c.input("password","Password",password_,sizeof(password_),{x,y+235,formW-40,48},ui::Icon::Lock,!showPassword_);
    if(c.iconButton("reveal",showPassword_?ui::Icon::EyeOff:ui::Icon::Eye,{x+formW-34,y+242,32,32},
                    showPassword_?"Hide password":"Show password"))showPassword_=!showPassword_;
    if(loginError_)c.text(x,y+299,"Incorrect username or password.",14,c.p.danger);
    const bool clicked=c.button("signin",loggingIn_?"Signing in...":"Sign in",{x,y+337,formW,44},
                    ui::Icon::None,ui::ButtonKind::Primary);
    ImGui::EndDisabled();
    if((clicked||userEnter||passEnter)&&!loggingIn_){
        if(Authenticate(username_,password_)){loggingIn_=true;loginAge_=0;loginError_=false;}
        else loginError_=true;
    }
    c.text(x,y+407,"Demo account: admin / admin",14,c.p.subtle);
}
void App::settings(ui::Canvas& c){
    const float x=32;c.text(x,99,"Settings",28,c.p.text,c.fonts.semibold);
    if(c.button("tab-appearance","Appearance",{x,149,126,35},ui::Icon::None,
                profileTab_?ui::ButtonKind::Ghost:ui::ButtonKind::Secondary))profileTab_=false;
    if(c.button("tab-profile","Profile",{x+138,149,92,35},ui::Icon::None,
                profileTab_?ui::ButtonKind::Secondary:ui::ButtonKind::Ghost))profileTab_=true;
    if(profileTab_)profile(c);else appearance(c);
}
void App::appearance(ui::Canvas& c){
    const float x=32,right=width_-32,y=215;
    c.text(x,y,"Accent color",17,c.p.text,c.fonts.semibold);c.text(x,y+29,"Buttons and selected controls",14,c.p.muted);
    const char* names[]={"Violet","Blue","Amber"};
    for(int i=0;i<3;++i){
        ImGui::PushID(i);const ui::Rect r{right-315+i*108.f,y-3,99,66};
        if(c.button("theme","",r,ui::Icon::None,ui::ButtonKind::Ghost)){preferences.theme=i;preferences.save();}
        c.rect({r.x+9,r.y+9,18,18},ui::Theme(i).accent,3);c.text(r.x+9,r.y+38,names[i],14,c.p.muted);
        if(preferences.theme==i){c.border(r,c.p.accent,5);c.icon(ui::Icon::Check,r.x+71,r.y+10,15,c.p.accent);}
        ImGui::PopID();
    }
    c.line(x,306,right,306,c.p.border);
    c.text(x,333,"Новый год",17,c.p.text,c.fonts.semibold);c.text(x,363,"Falling snow, snowballs and a snowman",14,c.p.muted);
    if(c.toggle("winter-toggle",preferences.winter,right-42,341)){snow_.reset();preferences.save();}
    if(preferences.winter){
        c.text(x,411,"Snowfall",15,c.p.muted);ImGui::SetCursorScreenPos(c.at(153,406));ImGui::SetNextItemWidth((right-290)*scale_);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*scale_,5*scale_});
        ImGui::SliderFloat("##density",&preferences.density,0,1,"");
        if(ImGui::IsItemDeactivatedAfterEdit())preferences.save();ImGui::PopStyleVar();
        if(c.button("winter-play","Open library",{right-120,403,120,32},ui::Icon::None,ui::ButtonKind::Ghost))go(Page::Home);
    }
    c.line(x,457,right,457,c.p.border);
    c.text(x,485,"Animations",17,c.p.text,c.fonts.semibold);c.text(x,515,"Transitions and hover effects",14,c.p.muted);
    if(c.toggle("motion-toggle",preferences.motion,right-42,493))preferences.save();
}
void App::profile(ui::Canvas& c){
    const float x=32,right=width_-32,y=219;
    c.text(x,y,"Display name",17,c.p.text,c.fonts.semibold);c.text(x,y+29,"Shown in the top bar",14,c.p.muted);
    c.input("nickname","Your name",preferences.nickname,sizeof(preferences.nickname),{right-330,y-1,330,48},ui::Icon::User);
    if(ImGui::IsItemDeactivatedAfterEdit()){
        if(!preferences.nickname[0])strcpy_s(preferences.nickname,"admin");
        preferences.save();
    }
    c.line(x,308,right,308,c.p.border);c.text(x,337,"Account",15,c.p.muted);c.text(right-330,337,"admin",16,c.p.text);
    c.text(x,384,"Role",15,c.p.muted);c.text(right-330,384,"Administrator",16,c.p.text);c.line(x,435,right,435,c.p.border);
    if(c.button("logout","Sign out",{x,464,115,38},ui::Icon::None,ui::ButtonKind::Secondary)){
        authenticated_=false;loggingIn_=false;page_=Page::Home;
        password_[0]=0;loginError_=false;snow_.reset();
    }
}
void App::logs(ui::Canvas& c){
    const float x=32,right=width_-32;
    c.text(x,99,"Logs",28,c.p.text,c.fonts.semibold);
    char count[48]{};
    snprintf(count,sizeof(count),"%d entries",static_cast<int>(logCache_.size()));
    c.text(x+66,110,count,14,c.p.subtle);

    c.text(right-107,157,"Follow",14,c.p.muted);
    if(c.toggle("log-follow",followLogs_,right-42,153))logSeenRevision_=0;
    if(c.button("log-open","Open log file",{x,149,150,35},ui::Icon::None,ui::ButtonKind::Secondary))OpenLogFile();
    if(c.button("log-clear","Clear",{x+162,149,92,35},ui::Icon::None,ui::ButtonKind::Secondary))logging::Clear();

    const float top=200,panelH=height_-32-top;
    c.rect({x,top,right-x,panelH},c.p.surface,8);
    c.border({x,top,right-x,panelH},c.p.border,8);

    ImGui::SetCursorScreenPos(c.at(x+16,top+14));
    ImGui::PushStyleColor(ImGuiCol_ChildBg,ImVec4(0,0,0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::BeginChild("##log-view",ImVec2((right-x-34)*scale_,(panelH-28)*scale_),ImGuiChildFlags_None,
        ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::PushTextWrapPos(0);
    if(logCache_.empty()) {
        ImGui::TextColored(c.p.subtle,"No log entries yet.");
    } else {
        for(const auto& entry:logCache_) {
            ImGui::PushStyleColor(ImGuiCol_Text,c.p.subtle);
            ImGui::TextUnformatted(entry.time.c_str());
            ImGui::PopStyleColor();
            ImGui::SameLine(0,10);
            ImGui::PushStyleColor(ImGuiCol_Text,LevelColor(c.p,entry.level));
            ImGui::TextUnformatted(entry.text.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopTextWrapPos();
    if(followLogs_&&logSeenRevision_!=logRevision_) {
        logSeenRevision_=logRevision_;
        ImGui::SetScrollHereY(1.f);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}
void App::drawToast(ui::Canvas& c){
    if(toastAge_<=0)return;
    const float ease=preferences.motion?Ease(std::min(4.5f-toastAge_,toastAge_)/.25f):1;
    const float w=std::min(510.f,width_-64),x=(width_-w)*.5f,y=height_-132+(1-ease)*8;
    const float before=c.opacity;c.opacity=ease;c.rect({x,y,w,70},c.p.raised,6);c.border({x,y,w,70},c.p.border,6);
    c.text(x+18,y+12,toastTitle_.c_str(),16,c.p.text,c.fonts.semibold);
    c.d->PushClipRect(c.at(x+18,y+36),c.at(x+w-18,y+62),true);
    c.text(x+18,y+40,toastBody_.c_str(),14,c.p.muted);
    c.d->PopClipRect();
    c.opacity=before;
}
void App::render(float dt){
    dt=std::clamp(dt,0.f,.05f);time_+=dt;pageAge_+=dt;sparkAge_+=dt;toastAge_=std::max(0.f,toastAge_-dt);
    refreshLogs();
    const auto status=session_.Snapshot();
    if(status.stage!=shownStage_) {
        shownStage_=status.stage;
        if(status.stage==loader::Stage::Ready||status.stage==loader::Stage::Failed)
            notify(status.headline.c_str(),status.detail.c_str());
        else if(status.stage==loader::Stage::Cancelled)notify("Cancelled",status.detail.c_str());
    }
    const auto target=ui::Theme(preferences.theme);const float transition=preferences.motion?1-std::exp(-dt*8):1;
    palette_.accent=ui::Mix(palette_.accent,target.accent,transition);palette_.ink=ui::Mix(palette_.ink,target.ink,transition);
    auto& style=ImGui::GetStyle();style.Colors[ImGuiCol_NavCursor]=palette_.accent;style.Colors[ImGuiCol_SliderGrab]=palette_.accent;
    if(loggingIn_){loginAge_+=dt;if(loginAge_>.5f){loggingIn_=false;authenticated_=true;pageAge_=0;password_[0]=0;}}
    const auto& io=ImGui::GetIO();width_=io.DisplaySize.x/scale_;height_=io.DisplaySize.y/scale_;
    ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("Astra###root",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoScrollbar);
    ui::Canvas c(ImGui::GetWindowDrawList(),fonts_,palette_,scale_);c.motion=preferences.motion;
    c.rect({0,0,width_,height_},c.p.background,0);shelves_.clear();
    if(authenticated_){sidebar(c);if(page_==Page::Home)home(c);else if(page_==Page::Logs)logs(c);else settings(c);}else login(c);
    chrome(c,!authenticated_);
    if(authenticated_&&preferences.winter){
        shelves_.push_back({0,16,width_-16,height_-48});snow_.configure(width_,height_,shelves_);
        const winter::Input input{{io.MousePos.x/scale_,io.MousePos.y/scale_},{io.MouseDelta.x/scale_,io.MouseDelta.y/scale_},
            ImGui::IsMouseClicked(ImGuiMouseButton_Left),ImGui::IsMouseDown(ImGuiMouseButton_Left),
            ImGui::IsMouseReleased(ImGuiMouseButton_Left),ImGui::IsKeyPressed(ImGuiKey_Escape),
            ImGui::IsAnyItemHovered()||ImGui::IsAnyItemActive(),ImGui::IsMouseClicked(ImGuiMouseButton_Right)};
        snow_.update(dt,input,preferences.density);DrawWinter(c,snow_);
        if(snow_.consumeSnowmanEvent())notify("Snowman built","Right-click your snowman to make it wave.");
        if(snow_.dragging())ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    drawToast(c);ImGui::End();
}