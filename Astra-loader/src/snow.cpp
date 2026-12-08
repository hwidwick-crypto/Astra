#include "ui.h"
#include "snow_model.h"
#include <cmath>
#include <algorithm>

void DrawWinter(ui::Canvas& c,const winter::World& world) {
    // Fairy lights are a small seasonal detail; their line stays out of the controls.
    const float left=32,right=world.width-32;
    for(int i=0;i<42;++i) {
        const float t=i/42.f,t2=(i+1)/42.f;
        c.line(left+(right-left)*t,56+19*std::sin(t*3.14159f),
               left+(right-left)*t2,56+19*std::sin(t2*3.14159f),ui::Rgba(71,66,84),.8f);
    }
    for(int i=0;i<17;++i) {
        const float t=(i+.5f)/17.f;
        const float x=left+(right-left)*t,y=56+19*std::sin(t*3.14159f);
        auto color=i%3==0?ui::Rgba(244,207,147):i%3==1?c.p.accent:ui::Rgba(219,225,242);
        const float alpha=.58f+.33f*std::sin((c.motion?world.time:0)*1.7f+i*1.9f);
        c.line(x,y,x,y+5,ui::Rgba(86,79,99),.8f);
        color.w=.07f*alpha;c.circle(x,y+7,9,color);
        color.w=alpha;c.circle(x,y+7,2.5f,color);
    }
    c.d->PushClipRect(c.at(0,58),c.at(world.width,world.height-45),true);
    for(const auto& f:world.flakes) {
        const auto color=ui::Rgba(228,236,255,f.alpha*.72f);
        if(f.radius>2.4f) c.icon(ui::Icon::Snow,f.p.x-3.5f,f.p.y-3.5f,7,color,.65f);
        else c.circle(f.p.x,f.p.y,f.radius*.75f,color);
    }
    for(const auto& shelf:world.shelves) {
        c.d->PathClear();
        c.d->PathLineTo(c.at(shelf.left,shelf.y+1));
        for(size_t i=0;i<shelf.depth.size();++i) {
            const float t=static_cast<float>(i)/static_cast<float>(shelf.depth.size()-1);
            const float taper=std::min(1.f,std::min(t,1-t)*15);
            c.d->PathLineTo(c.at(shelf.left+(shelf.right-shelf.left)*t,shelf.y-shelf.depth[i]*taper));
        }
        c.d->PathLineTo(c.at(shelf.right,shelf.y+2));
        c.d->PathFillConcave(c.col(ui::Rgba(220,231,250,.94f)));
        // Fine highlights and sparse icicles preserve the readable card silhouette.
        for(size_t i=2;i+2<shelf.depth.size();++i) {
            const float t=static_cast<float>(i)/static_cast<float>(shelf.depth.size()-1);
            const float x=shelf.left+(shelf.right-shelf.left)*t;
            const float top=shelf.y-shelf.depth[i];
            if(i%3==0 && shelf.depth[i]>2) c.circle(x,top+1,.65f,ui::Rgba(255,255,255,.7f));
            if(i%19==0 && shelf.depth[i]>5 && shelf.id!=0) {
                c.d->AddTriangleFilled(c.at(x-1.2f,shelf.y),c.at(x+1.2f,shelf.y),
                    c.at(x,shelf.y+6),c.col(ui::Rgba(220,231,250,.75f)));
            }
        }
    }
    for(const auto& ball:world.balls) {
        const float x=ball.p.x,y=ball.p.y,r=ball.radius;
        c.circle(x+2,y+3,r+1,ui::Rgba(0,0,0,.2f));
        c.circle(x,y,r,ui::Rgba(183,203,230));
        c.circle(x-r*.045f,y-r*.08f,r*.95f,ui::Rgba(210,225,245));
        c.circle(x-r*.10f,y-r*.16f,r*.78f,ui::Rgba(226,237,252));
        c.circle(x-r*.18f,y-r*.28f,r*.43f,ui::Rgba(241,247,255,.7f));
        for(int i=0;i<11;++i) {
            const float a=i*2.399f+ball.id;
            const float rr=r*(.3f+(i%3)*.16f);
            c.circle(x+std::cos(a)*rr,y+std::sin(a)*rr,.7f,ui::Rgba(151,176,210,.25f));
        }
        if(ball.id==world.heldId()) {
            c.circle(x,y,r+5,ui::Mix(c.p.accent,ui::Rgba(255,255,255),.3f),false,1);
            c.text(x-25,y+r+12,"release",13,c.p.muted);
        }
    }
    if(world.snowman.active()) {
        const auto* body=world.find(world.snowman.ids[1]);
        const auto* head=world.find(world.snowman.ids[2]);
        const auto* base=world.find(world.snowman.ids[0]);
        if(body&&head&&base) {
            const auto coal=ui::Rgba(44,45,64);
            const auto wood=ui::Rgba(150,116,100);
            const float wave=world.snowman.celebration>0&&c.motion?std::sin(world.time*9)*8:0;
            c.line(body->p.x-body->radius*.85f,body->p.y-6,body->p.x-body->radius-27,body->p.y-25,wood,2);
            c.line(body->p.x-body->radius-27,body->p.y-25,body->p.x-body->radius-31,body->p.y-39,wood,1.5f);
            c.line(body->p.x-body->radius-27,body->p.y-25,body->p.x-body->radius-39,body->p.y-27,wood,1.5f);
            c.line(body->p.x+body->radius*.85f,body->p.y-6,body->p.x+body->radius+26,body->p.y-25-wave,wood,2);
            c.line(body->p.x+body->radius+26,body->p.y-25-wave,body->p.x+body->radius+29,body->p.y-39-wave,wood,1.5f);
            c.line(body->p.x+body->radius+26,body->p.y-25-wave,body->p.x+body->radius+39,body->p.y-28-wave,wood,1.5f);
            for(int i=0;i<3;++i) c.circle(body->p.x,body->p.y-8+i*9,2.3f,coal);
            c.circle(base->p.x,base->p.y-9,2.6f,coal);c.circle(base->p.x,base->p.y+6,2.6f,coal);
            const float hx=head->p.x,hy=head->p.y,hr=head->radius;
            const float scarfY=hy+hr-1;
            c.rect({hx-hr*.9f,scarfY-3,hr*1.8f,7},ui::Rgba(166,139,247),3);
            c.rect({hx+hr*.22f,scarfY+2,7,20},ui::Rgba(146,116,224),2);
            c.line(hx+hr*.22f,scarfY+17,hx+hr*.22f+7,scarfY+17,ui::Rgba(204,190,255),1.2f);
            const bool blink=std::fmod(world.time,5.4f)<.16f;
            for(float side:{-1.f,1.f}) {
                if(blink) c.line(hx+side*hr*.31f-2,hy-hr*.14f,hx+side*hr*.31f+2,hy-hr*.14f,coal,1.3f);
                else {c.circle(hx+side*hr*.31f,hy-hr*.14f,2,coal);c.circle(hx+side*hr*.31f-.5f,hy-hr*.14f-.5f,.6f,ui::Rgba(255,255,255));}
            }
            c.d->AddTriangleFilled(c.at(hx,hy+1),c.at(hx+hr*.9f,hy+4),c.at(hx,hy+6),c.col(ui::Rgba(245,151,83)));
            for(int i=0;i<5;++i) {
                const float a=.45f+i*.56f;
                c.circle(hx+std::cos(a)*hr*.39f,hy+std::sin(a)*hr*.42f+3,.9f,coal);
            }
            const float hatY=hy-hr+2;
            c.rect({hx-hr*.66f,hatY-hr*.8f,hr*1.32f,hr*.94f},ui::Rgba(45,37,68),3);
            c.rect({hx-hr*.66f,hatY-1,hr*1.32f,4},c.p.accent,0);
            c.rect({hx-hr,hatY+3,hr*2,4},ui::Rgba(52,43,78),2);
            if(world.snowman.celebration>0) {
                c.text(hx-34,hatY-hr*.8f-22,"hey, friend.",13,c.p.text);
            }
        }
    }
    for(const auto& particle:world.particles) {
        const float alpha=std::clamp(particle.life/particle.total,0.f,1.f);
        auto color=particle.gold?c.p.accent:ui::Rgba(233,242,255);color.w=alpha;
        if(particle.gold) c.icon(ui::Icon::Spark,particle.p.x,particle.p.y,particle.radius*2,color,.9f);
        else c.circle(particle.p.x,particle.p.y,particle.radius,color);
    }
    c.d->PopClipRect();
}
