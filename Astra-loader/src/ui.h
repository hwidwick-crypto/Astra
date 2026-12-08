#pragma once
#include "imgui.h"
#include <algorithm>
#include <cmath>

namespace ui {
inline ImVec4 Rgba(int r, int g, int b, float a=1) { return {r/255.f,g/255.f,b/255.f,a}; }
inline ImVec4 Mix(ImVec4 a, ImVec4 b, float t) {
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t};
}
struct Rect { float x,y,w,h; };
struct Palette {
    ImVec4 background = Rgba(18,18,18), sidebar=Rgba(22,22,22), surface=Rgba(25,25,25);
    ImVec4 raised = Rgba(34,34,34), border=Rgba(53,53,53), text=Rgba(240,240,238);
    ImVec4 muted = Rgba(178,178,175), subtle=Rgba(148,148,145), accent=Rgba(164,153,228);
    ImVec4 ink = Rgba(22,20,30), warning=Rgba(225,182,116), danger=Rgba(239,151,157);
};
enum class Icon { None, Grid, Settings, Arrow, User, Lock, Eye, EyeOff, Logout, Close,
                  Minus, Shield, Target, Snow, Spark, Check, Moon, Sun, Refresh, Chevron, Help };
enum class ButtonKind { Primary, Secondary, Ghost };
struct Fonts { ImFont* regular=nullptr; ImFont* semibold=nullptr; };

// Logical coordinates have one explicit conversion to physical pixels.
// Native widgets own focus/input/IDs; the draw layer only supplies their appearance.
class Canvas {
public:
    ImDrawList* d;
    Fonts fonts;
    Palette p;
    float scale=1, opacity=1;
    bool motion=true;
    ImVec2 origin{};
    Canvas(ImDrawList* list, Fonts f, Palette palette, float s)
        : d(list),fonts(f),p(palette),scale(s) {}
    ImVec2 at(float x,float y) const { return {origin.x+x*scale,origin.y+y*scale}; }
    ImU32 col(ImVec4 c,float alpha=1) const { c.w*=opacity*alpha; return ImGui::ColorConvertFloat4ToU32(c); }
    void rect(Rect r,ImVec4 fill,float radius=12);
    void border(Rect r,ImVec4 color,float radius=12,float thick=1);
    void line(float x,float y,float x2,float y2,ImVec4 color,float thick=1);
    void circle(float x,float y,float radius,ImVec4 color,bool filled=true,float thick=1);
    void glow(float x,float y,float radius,ImVec4 color,float strength=.1f);
    void text(float x,float y,const char* text,float size=15,ImVec4 color={},ImFont* font=nullptr);
    float textWidth(const char* text,float size=15,ImFont* font=nullptr) const;
    void icon(Icon icon,float x,float y,float size,ImVec4 color,float thickness=1.6f);
    void pill(float x,float y,const char* label,ImVec4 color,Icon icon=Icon::None);
    bool button(const char* id,const char* label,Rect r,Icon icon=Icon::None,ButtonKind kind=ButtonKind::Secondary);
    bool iconButton(const char* id,Icon icon,Rect r,const char* tooltip);
    bool toggle(const char* id,bool& value,float x,float y);
    bool input(const char* id,const char* hint,char* buffer,size_t capacity,Rect r,Icon icon,bool password=false);
    float animate(ImGuiID id,bool active,float speed=13);
    void tooltip(const char* text);
};
void ApplyTheme(const Palette& p,float scale);
Palette Theme(int index);
}
