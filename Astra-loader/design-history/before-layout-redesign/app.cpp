#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
constexpr float Sidebar=200;
float Ease(float t) { t=std::clamp(t,0.f,1.f); return 1-std::pow(1-t,3.f); }
bool Inside(ImVec2 p,ui::Rect r) { return p.x>=r.x && p.x<=r.x+r.w && p.y>=r.y && p.y<=r.y+r.h; }
}
App::App(HWND w,ui::Fonts f,ID3D11ShaderResourceView* logo,float scale)
    :window_(w),fonts_(f),logo_(logo),scale_(scale) {
    preferences.load(); palette_=ui::Theme(preferences.theme);
    shelves_.reserve(5); setDpi(scale);
}
void App::setDpi(float scale) { scale_=scale; ui::ApplyTheme(palette_,scale_); }
void App::showcase(const std::wstring& mode) {
    if(mode==L"home"||mode==L"winter"||mode==L"settings"||mode==L"profile") authenticated_=true;
    if(mode==L"winter") {
        preferences.winter=true;
        // Only the explicit showcase starts with a completed snowman.
        snow_.addBall({930,674},36); snow_.addBall({930,612},26); snow_.addBall({930,568},18);
    }
    if(mode==L"settings"||mode==L"profile") { page_=Page::Settings; profileTab_=mode==L"profile"; }
}
void App::notify(const char* title,const char* body) { toastTitle_=title; toastBody_=body; toastAge_=4.5f; }
void App::go(Page page,bool profile) { if(page_!=page||profileTab_!=profile) pageAge_=0; page_=page; profileTab_=profile; }
void App::toggleWinter() {
    preferences.winter=!preferences.winter; snow_.reset(); preferences.save();
    if(preferences.winter) notify("A little winter magic","Sweep the snow. Hold to make a snowball. Stack three.");
}
void App::brand(ui::Canvas& c,float x,float y) {
    for(int i=0;i<3;++i) {
        const float xx=x+i*7.f;
        c.line(xx,y+19,xx+6,y,c.p.accent,3);
    }
    c.text(x+32,y-5,"Astra",25,c.p.text,c.fonts.semibold);
    c.text(x+33,y+25,"Launcher",13,c.p.muted);
}
void App::chrome(ui::Canvas& c,bool loginScreen) {
    if(loginScreen) {
        brand(c,32,24);
        if(c.iconButton("login-theme",ui::Icon::Moon,{width_-127,16,30,30},"Change accent color")) {
            preferences.theme=(preferences.theme+1)%3; preferences.save();
        }
    } else {
        c.text(Sidebar+36,24,page_==Page::Home?"Overview":"Settings",14,c.p.muted);
    }
    if(c.iconButton("minimize",ui::Icon::Minus,{width_-83,16,30,30},"Minimize"))
        ShowWindow(window_,SW_MINIMIZE);
    if(c.iconButton("close",ui::Icon::Close,{width_-46,16,30,30},"Close"))
        PostMessageW(window_,WM_CLOSE,0,0);
}
void App::logoImage(ui::Canvas& c,ui::Rect r,float alpha) {
    if(logo_) c.d->AddImage((ImTextureID)(intptr_t)logo_,c.at(r.x,r.y),c.at(r.x+r.w,r.y+r.h),
        {0,0},{1,1},c.col({1,1,1,alpha}));
}
void App::gameCard(ui::Canvas& c,ui::Rect r,bool loginArt) {
    c.rect(r,c.p.surface,18);
    c.border(r,ui::Mix(c.p.border,c.p.accent,.11f),18);
    c.d->PushClipRect(c.at(r.x+1,r.y+1),c.at(r.x+r.w-1,r.y+r.h-1),true);
    const float cx=loginArt?r.x+r.w*.5f:r.x+r.w-132;
    const float cy=loginArt?r.y+100:r.y+103;
    c.glow(cx,cy,180,c.p.accent,.16f);
    const auto mouse=ImGui::GetIO().MousePos;
    const float parallax=preferences.motion?std::clamp((mouse.x/scale_-cx)*.008f,-4.f,4.f):0;
    c.circle(cx+parallax,cy,84,ui::Mix(c.p.surface,c.p.accent,.15f),false);
    c.circle(cx+parallax,cy,110,ui::Mix(c.p.surface,c.p.accent,.08f),false);
    c.circle(cx+parallax,cy,143,ui::Mix(c.p.surface,c.p.accent,.045f),false);
    if(loginArt) {
        logoImage(c,{cx-47+parallax,cy-44,94,88});
        c.text(r.x+24,r.y+r.h-58,"RAGE:MP",22,c.p.text,c.fonts.semibold);
        c.text(r.x+24,r.y+r.h-30,"Grand Theft Auto V",14,c.p.muted);
    } else {
        c.pill(r.x+28,r.y+24,"Multiplayer",c.p.accent);
        c.text(r.x+27,r.y+73,"RAGE:MP",39,c.p.text,c.fonts.semibold);
        c.text(r.x+29,r.y+122,"Grand Theft Auto V",14,c.p.muted);
        c.rect({cx-56+parallax,cy-56,112,112},ui::Rgba(12,12,17),22);
        c.border({cx-56+parallax,cy-56,112,112},ui::Mix(c.p.border,c.p.accent,.2f),22);
        logoImage(c,{cx-36+parallax,cy-34,72,68});
        c.line(r.x+28,r.y+160,r.x+r.w-28,r.y+160,c.p.border);
        c.icon(ui::Icon::Shield,r.x+28,r.y+177,18,c.p.warning);
        c.text(r.x+55,r.y+179,"Driver: not loaded",13,c.p.muted);
        c.icon(ui::Icon::Target,r.x+258,r.y+177,18,c.p.subtle);
        c.text(r.x+285,r.y+179,"Target: GTA 5.exe - not found",13,c.p.muted);
        const bool busy=initializing_;
        ImGui::BeginDisabled(busy);
        if(c.button("initialize",busy?"Previewing...":"Initialize",{r.x+28,r.y+222,180,42},
                    busy?ui::Icon::Refresh:ui::Icon::Arrow,ui::ButtonKind::Primary)) {
            initializing_=true; initializeAge_=0;
        }
        ImGui::EndDisabled();
        c.tooltip("Runs a visual preview. Driver and target are placeholders.");
        if(busy) {
            const float progress=std::min(initializeAge_/1.6f,1.f);
            c.rect({r.x+28,r.y+271,180*progress,2},c.p.accent,1);
        }
        c.text(r.x+r.w-146,r.y+235,"Preview · 1.0",13,c.p.subtle);
        const ImVec2 logicalMouse{mouse.x/scale_,mouse.y/scale_};
        if(Inside(logicalMouse,{cx-56,cy-56,112,112})&&ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            sparkAge_=0;
            if(preferences.winter) snow_.burst({cx,cy},50,true);
        }
        if(sparkAge_<1.6f) {
            const float t=sparkAge_/1.6f;
            for(int i=0;i<22;++i) {
                const float a=i*2.399963f, radius=36+140*t;
                auto color=i%3==0?ui::Rgba(255,214,85):c.p.accent; color.w=1-t;
                c.icon(ui::Icon::Spark,cx+std::cos(a)*radius,cy+std::sin(a)*radius,3+(1-t)*5,color,1);
            }
        }
    }
    c.d->PopClipRect();
}
void App::login(ui::Canvas& c) {
    const float left=std::floor(width_*.47f);
    c.rect({0,0,left,height_},ui::Rgba(15,15,21),0);
    c.glow(left*.35f,height_*.25f,330,c.p.accent,.07f);
    c.line(left,0,left,height_,c.p.border);
    c.text(40,144,"Astra",43,c.p.text,c.fonts.semibold);
    c.text(42,207,"RAGE:MP launcher",20,c.p.muted);
    gameCard(c,{40,294,left-80,250},true);
    const float formW=std::min(350.f,width_-left-80);
    const float x=left+(width_-left-formW)*.5f, y=164;
    c.text(x,y+49,"Sign in",32,c.p.text,c.fonts.semibold);
    c.text(x,y+98,"Enter your username and password.",15,c.p.muted);
    c.text(x,y+145,"Username",12,c.p.muted,c.fonts.semibold);
    ImGui::BeginDisabled(loggingIn_);
    const bool userEnter=c.input("username","Enter username",username_,sizeof(username_),{x,y+168,formW,49},ui::Icon::User);
    c.text(x,y+238,"Password",12,c.p.muted,c.fonts.semibold);
    const bool passEnter=c.input("password","Enter password",password_,sizeof(password_),{x,y+261,formW-43,49},ui::Icon::Lock,!showPassword_);
    if(c.iconButton("reveal",showPassword_?ui::Icon::EyeOff:ui::Icon::Eye,{x+formW-36,y+269,34,33},
                    showPassword_?"Hide password":"Show password")) showPassword_=!showPassword_;
    if(loginError_) {
        c.icon(ui::Icon::Help,x,y+324,14,c.p.danger);
        c.text(x+21,y+324,"Incorrect credentials. Try admin / admin.",11.5f,c.p.danger);
    }
    const bool clicked=c.button("signin",loggingIn_?"Signing in...":"Sign in",{x,y+354,formW,48},ui::Icon::Arrow,ui::ButtonKind::Primary);
    ImGui::EndDisabled();
    if((clicked||userEnter||passEnter)&&!loggingIn_) {
        if(Authenticate(username_,password_)) { loggingIn_=true; loginAge_=0; loginError_=false; }
        else loginError_=true;
    }
    c.rect({x,y+426,formW,57},c.p.surface,10);
    c.icon(ui::Icon::Lock,x+15,y+445,17,c.p.subtle);
    c.text(x+43,y+438,"Demo account",11.5f,c.p.muted);
    c.text(x+43,y+458,"admin / admin",14,c.p.text);
}
void App::sidebar(ui::Canvas& c) {
    c.rect({0,0,Sidebar,height_},c.p.sidebar,0);
    c.line(Sidebar,0,Sidebar,height_,c.p.border);
    brand(c,25,26);
    const bool homeSelected=page_==Page::Home;
    const bool settingsSelected=page_==Page::Settings;
    const ui::Rect homeRect{16,128,168,44},settingsRect{16,181,168,44};
    if(c.button("nav-home","",homeRect,ui::Icon::None,ui::ButtonKind::Ghost)) go(Page::Home);
    if(homeSelected) {
        c.rect(homeRect,ui::Mix(c.p.sidebar,c.p.accent,.12f),9);
        c.rect({16,140,3,20},c.p.accent,1);
    }
    c.icon(ui::Icon::Grid,31,141,18,homeSelected?c.p.accent:c.p.muted);
    c.text(62,140,"Overview",16,homeSelected?c.p.text:c.p.muted,c.fonts.semibold);
    if(c.button("nav-settings","",settingsRect,ui::Icon::None,ui::ButtonKind::Ghost)) go(Page::Settings);
    if(settingsSelected) {
        c.rect(settingsRect,ui::Mix(c.p.sidebar,c.p.accent,.12f),9);
        c.rect({16,193,3,20},c.p.accent,1);
    }
    c.icon(ui::Icon::Settings,31,194,18,settingsSelected?c.p.accent:c.p.muted);
    c.text(62,193,"Settings",16,settingsSelected?c.p.text:c.p.muted,c.fonts.semibold);
    if(preferences.winter) {
        c.rect({20,307,160,83},ui::Mix(c.p.sidebar,c.p.accent,.05f),10);
        c.icon(ui::Icon::Snow,34,321,20,c.p.accent);
        c.text(63,322,"Winter mode",14,c.p.text,c.fonts.semibold);
        c.text(34,355,"Snowfall enabled",13,c.p.muted);
    }
    c.line(24,height_-162,176,height_-162,c.p.border);
    if(c.button("profile","",{19,height_-144,162,59},ui::Icon::None,ui::ButtonKind::Ghost)) go(Page::Settings,true);
    c.circle(43,height_-115,15,ui::Mix(c.p.sidebar,c.p.accent,.16f));
    c.text(38,height_-123,"A",15,c.p.accent,c.fonts.semibold);
    c.d->PushClipRect(c.at(67,height_-139),c.at(157,height_-90),true);
    c.text(68,height_-134,preferences.nickname,15,c.p.text,c.fonts.semibold);
    c.text(68,height_-112,"Profile",13,c.p.subtle);
    c.d->PopClipRect();
    c.icon(ui::Icon::Chevron,158,height_-125,14,c.p.subtle);
    if(c.button("logout","",{21,height_-73,156,36},ui::Icon::None,ui::ButtonKind::Ghost)) {
        authenticated_=false; loggingIn_=false; initializing_=false; page_=Page::Home;
        password_[0]=0; loginError_=false; snow_.reset();
    }
    c.icon(ui::Icon::Logout,33,height_-64,16,c.p.subtle);
    c.text(61,height_-66,"Sign out",14,c.p.muted);
}
void App::home(ui::Canvas& c) {
    const float x=Sidebar+36,w=width_-x-36;
    const float offset=preferences.motion?(1-Ease(pageAge_/.35f))*10:0;
    char welcome[160]; sprintf_s(welcome,"Welcome, %s",preferences.nickname);
    c.d->PushClipRect(c.at(x,110),c.at(width_-91,156),true);
    c.text(x,115+offset,welcome,30,c.p.text,c.fonts.semibold);
    c.d->PopClipRect();
    c.text(x,161+offset,"Select RAGE:MP to get started.",15,c.p.muted);
    if(c.iconButton("refresh",ui::Icon::Refresh,{width_-69,120,32,32},"Refresh preview statuses"))
        notify("Statuses refreshed","Driver and target are not connected in this preview.");
    const ui::Rect hero{x,207+offset,w,286};
    gameCard(c,hero);
    const float smallW=(w-16)*.5f;
    const ui::Rect a{x,517+offset,smallW,103},b{x+smallW+16,517+offset,smallW,103};
    if(c.button("appearance-shortcut","",a,ui::Icon::None)) go(Page::Settings);
    c.rect({a.x+19,a.y+23,37,37},ui::Mix(c.p.raised,c.p.accent,.12f),10);
    c.icon(ui::Icon::Moon,a.x+28,a.y+32,19,c.p.accent);
    c.text(a.x+71,a.y+24,"Appearance",16,c.p.text,c.fonts.semibold);
    c.text(a.x+71,a.y+54,"Theme and accent color",14,c.p.muted);
    c.icon(ui::Icon::Chevron,a.x+a.w-31,a.y+43,15,c.p.subtle);
    if(c.button("winter-shortcut","",b,ui::Icon::None)) toggleWinter();
    c.rect({b.x+19,b.y+23,37,37},ui::Mix(c.p.raised,c.p.accent,.12f),10);
    c.icon(ui::Icon::Snow,b.x+28,b.y+32,19,c.p.accent);
    c.text(b.x+71,b.y+24,"Winter mode",16,c.p.text,c.fonts.semibold);
    c.text(b.x+71,b.y+54,preferences.winter?"Snowfall enabled":"Click to enable snowfall",14,c.p.muted);
    if(preferences.winter) {
        c.icon(ui::Icon::Snow,x+2,height_-88,17,c.p.accent);
        c.text(x+28,height_-86,"Move to sweep  /  Hold on snow to collect  /  Stack 3 to build",11,c.p.muted);
        if(c.button("clear-snow","Reset",{width_-103,height_-99,67,31},ui::Icon::None,ui::ButtonKind::Ghost)) snow_.reset();
    } else {
        c.text(x,height_-86,"Driver and target statuses are shown as a preview.",13,c.p.subtle);
    }
    shelves_.push_back({1,hero.x+16,hero.x+hero.w-16,hero.y+1});
    shelves_.push_back({2,a.x+12,a.x+a.w-12,a.y+1});
    shelves_.push_back({3,b.x+12,b.x+b.w-12,b.y+1});
}
void App::settings(ui::Canvas& c) {
    const float x=Sidebar+36;
    c.text(x,115,"Settings",30,c.p.text,c.fonts.semibold);
    c.text(x,161,"Appearance, profile and seasonal effects.",15,c.p.muted);
    if(c.button("tab-appearance","Appearance",{x,202,126,35},ui::Icon::None,profileTab_?ui::ButtonKind::Ghost:ui::ButtonKind::Secondary))
        {profileTab_=false;pageAge_=0;}
    if(c.button("tab-profile","Profile",{x+136,202,99,35},ui::Icon::None,profileTab_?ui::ButtonKind::Secondary:ui::ButtonKind::Ghost))
        {profileTab_=true;pageAge_=0;}
    if(profileTab_) profile(c); else appearance(c);
}
void App::appearance(ui::Canvas& c) {
    const float x=Sidebar+36,w=width_-x-36,y=259;
    c.rect({x,y,w,174},c.p.surface,13); c.border({x,y,w,174},c.p.border,13);
    c.text(x+23,y+20,"Accent color",15,c.p.text,c.fonts.semibold);
    c.text(x+23,y+45,"Choose the accent used across the launcher.",14,c.p.muted);
    const char* names[]={"Violet","Glacier","Ember"};
    const float gap=12,sw=(w-46-gap*2)/3;
    for(int i=0;i<3;++i) {
        ImGui::PushID(i);
        const ui::Rect r{x+23+i*(sw+gap),y+78,sw,73};
        if(c.button("theme","",r)) {preferences.theme=i;preferences.save();}
        const auto color=ui::Theme(i).accent;
        c.rect({r.x+13,r.y+13,27,27},ui::Mix(c.p.background,color,.17f),8);
        c.rect({r.x+21,r.y+21,11,11},color,2);
        c.text(r.x+51,r.y+17,names[i],15,c.p.text,c.fonts.semibold);
        c.text(r.x+14,r.y+50,i==0?"Purple accent":i==1?"Blue accent":"Warm accent",13,c.p.subtle);
        if(preferences.theme==i) {
            c.border(r,color,9,1.5f);
            c.icon(ui::Icon::Check,r.x+r.w-26,r.y+23,14,color);
        }
        ImGui::PopID();
    }
    const float wy=451;
    c.rect({x,wy,w,130},c.p.surface,13); c.border({x,wy,w,130},c.p.border,13);
    c.rect({x+23,wy+23,41,41},ui::Mix(c.p.surface,c.p.accent,.1f),10);
    c.icon(ui::Icon::Snow,x+33,wy+33,21,c.p.accent);
    c.text(x+80,wy+23,"Новый год",17,c.p.text,c.fonts.semibold);
    c.text(x+80,wy+51,"Falling snow and interactive snowballs.",14,c.p.muted);
    if(c.toggle("winter-toggle",preferences.winter,x+w-66,wy+30)) {
        snow_.reset();preferences.save();
        if(preferences.winter) notify("Let it snow","Snow collects on cards and along the bottom edge.");
    }
    c.line(x+23,wy+81,x+w-23,wy+81,c.p.border);
    if(preferences.winter) {
        c.text(x+24,wy+100,"Snowfall",11,c.p.muted);
        ImGui::SetCursorScreenPos(c.at(x+104,wy+93));
        ImGui::SetNextItemWidth((w-288)*scale_);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*scale_,5*scale_});
        ImGui::SliderFloat("##snow-density",&preferences.density,0,1,"");
        if(ImGui::IsItemDeactivatedAfterEdit()) preferences.save();
        ImGui::PopStyleVar();
        if(c.button("winter-play","Go play",{x+w-155,wy+91,131,28},ui::Icon::Arrow,ui::ButtonKind::Ghost)) go(Page::Home);
    } else c.text(x+24,wy+100,"Sweep with your mouse. Hold to collect. Stack three for a surprise.",11,c.p.subtle);
    const float my=599;
    c.rect({x,my,w,67},c.p.surface,13); c.border({x,my,w,67},c.p.border,13);
    c.icon(ui::Icon::Spark,x+25,my+22,20,c.p.muted);
    c.text(x+63,my+13,"Interface animations",15,c.p.text,c.fonts.semibold);
    c.text(x+63,my+38,"Transitions and background motion",13,c.p.muted);
    if(c.toggle("motion-toggle",preferences.motion,x+w-66,my+22)) preferences.save();
    shelves_.push_back({4,x+15,x+w-15,y+1});
}
void App::profile(ui::Canvas& c) {
    const float x=Sidebar+36,w=width_-x-36,y=259;
    c.rect({x,y,w,365},c.p.surface,13); c.border({x,y,w,365},c.p.border,13);
    c.circle(x+49,y+48,23,ui::Mix(c.p.surface,c.p.accent,.14f));
    c.text(x+42,y+35,"A",23,c.p.accent,c.fonts.semibold);
    c.text(x+89,y+29,"Your profile",18,c.p.text,c.fonts.semibold);
    c.text(x+90,y+58,"Manage the name shown in the launcher.",14,c.p.muted);
    c.line(x+24,y+94,x+w-24,y+94,c.p.border);
    c.text(x+25,y+119,"Display name",12,c.p.muted);
    c.input("display-name","Your name",preferences.nickname,sizeof(preferences.nickname),
            {x+24,y+144,std::min(370.f,w-48),49},ui::Icon::User);
    const bool changed=ImGui::IsItemDeactivatedAfterEdit();
    if(changed) {
        if(preferences.nickname[0]==0) strcpy_s(preferences.nickname,"admin");
        preferences.save();
    }
    c.text(x+26,y+218,"Account",13,c.p.subtle);
    c.text(x+26,y+242,"admin",14,c.p.text,c.fonts.semibold);
    c.text(x+228,y+218,"Role",13,c.p.subtle);
    c.text(x+228,y+242,"Administrator",14,c.p.text);
    c.pill(x+26,y+290,"Demo profile",c.p.accent,ui::Icon::Shield);
    shelves_.push_back({4,x+15,x+w-15,y+1});
}
void App::drawToast(ui::Canvas& c) {
    if(toastAge_<=0) return;
    const float ease=preferences.motion?Ease(std::min(4.5f-toastAge_,toastAge_)/.25f):1;
    const float w=std::min(450.f,width_-270),x=width_-w-28,y=height_-123+(1-ease)*15;
    const float before=c.opacity; c.opacity=ease;
    c.rect({x,y,w,65},ui::Rgba(28,27,39),12);
    c.border({x,y,w,65},ui::Mix(c.p.border,c.p.accent,.3f),12);
    c.icon(ui::Icon::Check,x+17,y+21,21,c.p.accent);
    c.text(x+52,y+15,toastTitle_.c_str(),12,c.p.text,c.fonts.semibold);
    c.text(x+52,y+39,toastBody_.c_str(),10,c.p.muted);
    c.opacity=before;
}
void App::render(float dt) {
    dt=std::clamp(dt,0.f,.05f); time_+=dt;pageAge_+=dt;sparkAge_+=dt;toastAge_=std::max(0.f,toastAge_-dt);
    auto target=ui::Theme(preferences.theme);
    const float transition=preferences.motion?1-std::exp(-dt*8):1;
    palette_.accent=ui::Mix(palette_.accent,target.accent,transition);
    palette_.ink=ui::Mix(palette_.ink,target.ink,transition);
    auto& style=ImGui::GetStyle();
    style.Colors[ImGuiCol_NavCursor]=palette_.accent;
    style.Colors[ImGuiCol_SliderGrab]=palette_.accent;
    if(loggingIn_) {
        loginAge_+=dt;
        if(loginAge_>.65f) {
            loggingIn_=false; authenticated_=true; pageAge_=0; password_[0]=0;
            notify("Welcome to your workspace","Everything is right where you left it.");
        }
    }
    if(initializing_) {
        initializeAge_+=dt;
        if(initializeAge_>1.6f) {
            initializing_=false;sparkAge_=0;
            notify("Preview complete","Driver and target are placeholders in this build.");
        }
    }
    const auto& io=ImGui::GetIO();
    width_=io.DisplaySize.x/scale_;height_=io.DisplaySize.y/scale_;
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("Astra###root",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoScrollbar);
    ui::Canvas c(ImGui::GetWindowDrawList(),fonts_,palette_,scale_);
    c.motion=preferences.motion;
    c.rect({0,0,width_,height_},c.p.background,0);
    shelves_.clear();
    if(authenticated_) {
        sidebar(c);
        if(page_==Page::Home) home(c);else settings(c);
        c.line(Sidebar,height_-44,width_,height_-44,c.p.border);
        c.text(Sidebar+36,height_-28,"Astra",13,c.p.subtle);
        c.text(width_-132,height_-28,"Local preview",13,c.p.subtle);
    } else login(c);
    chrome(c,!authenticated_);
    if(authenticated_&&preferences.winter) {
        shelves_.push_back({0,Sidebar+12,width_-14,height_-48});
        snow_.configure(width_,height_,shelves_);
        const winter::Input input{
            {io.MousePos.x/scale_,io.MousePos.y/scale_},{io.MouseDelta.x/scale_,io.MouseDelta.y/scale_},
            ImGui::IsMouseClicked(ImGuiMouseButton_Left),ImGui::IsMouseDown(ImGuiMouseButton_Left),
            ImGui::IsMouseReleased(ImGuiMouseButton_Left),ImGui::IsKeyPressed(ImGuiKey_Escape),
            ImGui::IsAnyItemHovered()||ImGui::IsAnyItemActive(),ImGui::IsMouseClicked(ImGuiMouseButton_Right)};
        snow_.update(dt,input,preferences.density);
        DrawWinter(c,snow_);
        if(snow_.consumeSnowmanEvent()) notify("You made a friend","Three snowballs. One very happy snowman.");
        if(snow_.dragging()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    drawToast(c);
    ImGui::End();
}
