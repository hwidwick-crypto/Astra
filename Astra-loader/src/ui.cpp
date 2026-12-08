#include "ui.h"
#include <cstring>

namespace ui {
Palette Theme(int index) {
    Palette p;
    if(index==1) { p.accent=Rgba(133,181,242); p.ink=Rgba(13,23,37); }
    if(index==2) { p.accent=Rgba(239,182,127); p.ink=Rgba(35,23,15); }
    return p;
}
// Adapted from the imgui-ui-ux-engineering theme template; host owns DPI.
void ApplyTheme(const Palette& p,float scale) {
    auto& s=ImGui::GetStyle();
    s=ImGuiStyle{};
    s.WindowPadding={0,0}; s.WindowBorderSize=0; s.WindowRounding=0;
    s.FramePadding={14,12}; s.FrameRounding=5; s.FrameBorderSize=0;
    s.ItemSpacing={12,12}; s.PopupRounding=12; s.PopupBorderSize=1;
    s.ScrollbarSize=10; s.GrabRounding=8; s.ScrollbarRounding=8;
    s.DisabledAlpha=.45f; s.FontScaleDpi=std::clamp(scale,.75f,4.f);
    s.Colors[ImGuiCol_Text]=p.text;
    s.Colors[ImGuiCol_TextDisabled]=p.muted;
    s.Colors[ImGuiCol_WindowBg]=p.background;
    s.Colors[ImGuiCol_FrameBg]=p.raised;
    s.Colors[ImGuiCol_FrameBgHovered]=Mix(p.raised,p.accent,.08f);
    s.Colors[ImGuiCol_FrameBgActive]=Mix(p.raised,p.accent,.12f);
    s.Colors[ImGuiCol_Border]=p.border;
    s.Colors[ImGuiCol_CheckMark]=p.ink;
    s.Colors[ImGuiCol_SliderGrab]=p.accent;
    s.Colors[ImGuiCol_SliderGrabActive]=Mix(p.accent,p.text,.2f);
    s.Colors[ImGuiCol_Button]=p.raised;
    s.Colors[ImGuiCol_ButtonHovered]=Mix(p.raised,p.accent,.1f);
    s.Colors[ImGuiCol_ButtonActive]=Mix(p.raised,p.accent,.2f);
    s.Colors[ImGuiCol_NavCursor]=p.accent;
    s.Colors[ImGuiCol_TextSelectedBg]=Mix(p.background,p.accent,.35f);
    s.Colors[ImGuiCol_PopupBg]=p.raised;
    s.Colors[ImGuiCol_ModalWindowDimBg]=Rgba(0,0,0,.6f);
    s.ScaleAllSizes(scale);
}
void Canvas::rect(Rect r,ImVec4 fill,float radius) {
    d->AddRectFilled(at(r.x,r.y),at(r.x+r.w,r.y+r.h),col(fill),radius*scale);
}
void Canvas::border(Rect r,ImVec4 color,float radius,float thick) {
    d->AddRect(at(r.x,r.y),at(r.x+r.w,r.y+r.h),col(color),radius*scale,0,thick*scale);
}
void Canvas::line(float x,float y,float x2,float y2,ImVec4 color,float thick) {
    d->AddLine(at(x,y),at(x2,y2),col(color),thick*scale);
}
void Canvas::circle(float x,float y,float r,ImVec4 c,bool filled,float thick) {
    if(filled) d->AddCircleFilled(at(x,y),r*scale,col(c),40);
    else d->AddCircle(at(x,y),r*scale,col(c),60,thick*scale);
}
void Canvas::glow(float x,float y,float r,ImVec4 c,float strength) {
    for(int i=64;i>0;--i) {
        const float f=i/64.f;
        ImVec4 layer=c; layer.w*=strength*(1-f)*.12f;
        circle(x,y,r*f,layer,true);
    }
}
void Canvas::text(float x,float y,const char* value,float size,ImVec4 color,ImFont* font) {
    if(!font) font=fonts.regular;
    if(color.w==0) color=p.text;
    const float fontSize=std::round(std::max(14.f,size)*scale);
    const auto pos=at(x,y);
    d->AddText(font,fontSize,{std::round(pos.x),std::round(pos.y)},col(color),value);
}
float Canvas::textWidth(const char* value,float size,ImFont* font) const {
    if(!font) font=fonts.regular;
    const float fontSize=std::round(std::max(14.f,size)*scale);
    return font->CalcTextSizeA(fontSize,10000,0,value).x/scale;
}
void Canvas::icon(Icon name,float x,float y,float size,ImVec4 color,float thickness) {
    auto l=[&](float a,float b,float c,float e) { line(x+a*size/24,y+b*size/24,x+c*size/24,y+e*size/24,color,thickness); };
    auto circ=[&](float a,float b,float r,bool filled=false) { circle(x+a*size/24,y+b*size/24,r*size/24,color,filled,thickness); };
    switch(name) {
    case Icon::Grid:
        for(int row=0;row<2;++row) for(int c=0;c<2;++c)
            border({x+(4+c*9)*size/24,y+(4+row*9)*size/24,6*size/24,6*size/24},color,1.1f,thickness);
        break;
    case Icon::Settings:
        circ(12,12,4);
        for(int i=0;i<8;++i) { const float a=i*3.14159265f/4; l(12+7*std::cos(a),12+7*std::sin(a),12+10*std::cos(a),12+10*std::sin(a)); }
        circ(12,12,8); break;
    case Icon::Arrow: l(4,12,20,12); l(14,6,20,12); l(14,18,20,12); break;
    case Icon::Chevron: l(9,6,15,12); l(15,12,9,18); break;
    case Icon::User:
        circ(12,8,3.5f); l(5,20,5,18); l(5,18,8,14); l(8,14,16,14); l(16,14,19,18); l(19,18,19,20); break;
    case Icon::Lock:
        border({x+5*size/24,y+10*size/24,14*size/24,11*size/24},color,2,thickness);
        l(8,10,8,6); l(8,6,10,3); l(10,3,14,3); l(14,3,16,6); l(16,6,16,10); circ(12,15,1,true); l(12,16,12,18); break;
    case Icon::Eye: case Icon::EyeOff:
        l(2,12,6,7); l(6,7,12,5); l(12,5,18,7); l(18,7,22,12);
        l(22,12,18,17); l(18,17,12,19); l(12,19,6,17); l(6,17,2,12); circ(12,12,3);
        if(name==Icon::EyeOff) l(3,3,21,21); break;
    case Icon::Logout: l(10,4,4,4); l(4,4,4,20); l(4,20,10,20); l(10,12,22,12); l(17,7,22,12); l(17,17,22,12); break;
    case Icon::Close: l(6,6,18,18); l(18,6,6,18); break;
    case Icon::Minus: l(5,12,19,12); break;
    case Icon::Shield:
        l(12,2,21,6); l(21,6,19,16); l(19,16,12,22); l(12,22,5,16); l(5,16,3,6); l(3,6,12,2);
        l(8,12,11,15); l(11,15,16,9); break;
    case Icon::Target: circ(12,12,8); circ(12,12,3); l(12,0,12,5); l(12,19,12,24); l(0,12,5,12); l(19,12,24,12); break;
    case Icon::Snow:
        for(int i=0;i<6;++i) {
            const float a=i*3.14159265f/3, cx=std::cos(a),cy=std::sin(a);
            l(12,12,12+10*cx,12+10*cy);
            for(float sign:{-1.f,1.f}) l(12+6*cx,12+6*cy,12+5*cx+3*cy*sign,12+5*cy-3*cx*sign);
        } break;
    case Icon::Spark:
        l(12,1,15,9); l(15,9,23,12); l(23,12,15,15); l(15,15,12,23);
        l(12,23,9,15); l(9,15,1,12); l(1,12,9,9); l(9,9,12,1); break;
    case Icon::Check: l(5,12,10,17); l(10,17,20,6); break;
    case Icon::Moon:
        circ(12,12,8); l(14,4,12,9); l(12,9,15,14); l(15,14,20,15); break;
    case Icon::Sun:
        circ(12,12,4); for(int i=0;i<8;++i) {float a=i*3.14159265f/4; l(12+7*std::cos(a),12+7*std::sin(a),12+10*std::cos(a),12+10*std::sin(a));} break;
    case Icon::Refresh:
        circ(12,12,8); l(19,3,20,9); l(20,9,14,8); break;
    case Icon::Help: circ(12,12,9); l(9,8,12,6); l(12,6,15,8); l(15,8,15,11); l(15,11,12,13); circ(12,17,.8f,true); break;
    default: break;
    }
}
void Canvas::pill(float x,float y,const char* label,ImVec4 color,Icon name) {
    const float w=textWidth(label,13)+20+(name==Icon::None?0:18);
    rect({x,y,w,25},Mix(p.background,color,.09f),5);
    border({x,y,w,25},Mix(p.background,color,.22f),5);
    if(name!=Icon::None) icon(name,x+8,y+5,14,color,1.3f);
    text(x+10+(name==Icon::None?0:18),y+5,label,13,color);
}
float Canvas::animate(ImGuiID id,bool active,float speed) {
    auto* storage=ImGui::GetStateStorage();
    float a=storage->GetFloat(id,0);
    a+=(float(active)-a)*(motion?1-std::exp(-ImGui::GetIO().DeltaTime*speed):1);
    storage->SetFloat(id,a); return a;
}
bool Canvas::button(const char* id,const char* label,Rect r,Icon name,ButtonKind kind) {
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(at(r.x,r.y));
    ImGui::PushStyleColor(ImGuiCol_Button,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor,{0,0,0,0});
    const bool clicked=ImGui::Button("##hit",{r.w*scale,r.h*scale});
    ImGui::PopStyleColor(4);
    const bool hovered=ImGui::IsItemHovered(), focused=ImGui::IsItemFocused();
    const float hover=animate(ImGui::GetID("hover"),hovered);
    const float active=ImGui::IsItemActive()?1.f:0.f;
    ImVec4 bg=kind==ButtonKind::Primary?Mix(p.accent,p.text,hover*.17f-active*.1f):
        Mix(p.raised,p.accent,hover*.11f+active*.04f);
    if(kind==ButtonKind::Ghost) bg=Mix(p.background,p.raised,hover);
    if(kind!=ButtonKind::Ghost) rect(r,bg,5);
    else if(hover>.01f) { auto layer=p.raised;layer.w=hover;rect(r,layer,5); }
    if(kind==ButtonKind::Secondary) border(r,Mix(p.border,p.accent,hover*.3f),5);
    if(focused&&ImGui::GetIO().NavVisible) border({r.x-3,r.y-3,r.w+6,r.h+6},p.accent,7,1.5f);
    const ImVec4 fg=kind==ButtonKind::Primary?p.ink:p.text;
    const float tw=textWidth(label,15,fonts.semibold);
    const float group=tw+(name!=Icon::None?28:0);
    const float left=r.x+(r.w-group)*.5f;
    text(left,r.y+(r.h-18)*.5f,label,15,fg,fonts.semibold);
    if(name!=Icon::None) icon(name,left+tw+10,r.y+(r.h-18)*.5f,18,fg);
    if(hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopID(); return clicked;
}
bool Canvas::iconButton(const char* id,Icon name,Rect r,const char* tip) {
    const bool hit=button(id,"",r,Icon::None,ButtonKind::Ghost);
    icon(name,r.x+(r.w-18)*.5f,r.y+(r.h-18)*.5f,18,p.muted);
    tooltip(tip); return hit;
}
bool Canvas::toggle(const char* id,bool& value,float x,float y) {
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(at(x,y));
    ImGui::PushStyleColor(ImGuiCol_Button,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor,{0,0,0,0});
    const bool changed=ImGui::Button("##toggle",{42*scale,24*scale});
    ImGui::PopStyleColor(4);
    if(changed) value=!value;
    const float a=animate(ImGui::GetID("value"),value,18);
    rect({x,y,42,24},Mix(p.border,p.accent,a),12);
    circle(x+12+a*18,y+12,8,Mix(p.text,p.ink,a));
    if(ImGui::IsItemFocused()&&ImGui::GetIO().NavVisible) border({x-3,y-3,48,30},p.accent,15,1.5f);
    if(ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopID(); return changed;
}
bool Canvas::input(const char* id,const char* hint,char* buffer,size_t cap,Rect r,Icon name,bool password) {
    rect(r,p.raised,5);
    icon(name,r.x+15,r.y+15,18,p.muted);
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(at(r.x+42,r.y+1));
    ImGui::SetNextItemWidth((r.w-54)*scale);
    ImGui::PushStyleColor(ImGuiCol_FrameBg,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor,{0,0,0,0});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{3*scale,14*scale});
    const auto flags=ImGuiInputTextFlags_EnterReturnsTrue | (password?ImGuiInputTextFlags_Password:0);
    const bool enter=ImGui::InputTextWithHint("##value",hint,buffer,cap,flags);
    const bool focused=ImGui::IsItemActive()||ImGui::IsItemFocused();
    ImGui::PopStyleVar(); ImGui::PopStyleColor(4);
    border(r,focused?p.accent:p.border,5,focused?1.4f:1);
    ImGui::PopID(); return enter;
}
void Canvas::tooltip(const char* value) {
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
        ImGui::BeginTooltip(); ImGui::TextUnformatted(value); ImGui::EndTooltip();
    }
}
}
