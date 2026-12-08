#include "snow_model.h"
#include "preferences.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

void Require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void Step(winter::World& world,int frames=240) {
    for(int i=0;i<frames;++i) world.update(1.f/120.f,{});
}
int main() {
    try {
        Require(Authenticate("admin","admin"),"Valid demo login is rejected");
        Require(!Authenticate("admin","wrong"),"Invalid password is accepted");
        Require(!Authenticate("Admin","admin"),"Login unexpectedly ignores case");
        Require(!Authenticate("",""),"Empty login is accepted");
        winter::World world;
        world.configure(1140,760,{{0,212,1126,712},{1,250,1000,207}});
        const int falling=world.addBall({600,300},25);
        Step(world);
        Require(world.find(falling)->resting,"A dropped snowball never settles");
        Require(std::abs(world.find(falling)->p.y-687)<.2f,"A snowball penetrates the floor");
        const int ledge=world.addBall({400,80},16);
        Step(world);
        Require(std::abs(world.find(ledge)->p.y-191)<.2f,"A snowball falls through a card");
        world.reset();world.configure(1140,760,{{0,212,1126,712}});
        world.addBall({720,300},35);Step(world);
        world.addBall({720,350},26);Step(world);
        world.addBall({720,350},18);Step(world);
        Require(world.snowman.active(),"Sequentially dropped balls do not stack into a snowman");
        world.reset();world.configure(1140,760,{{0,212,1126,712}});
        world.addBall({900,676},36);world.addBall({900,612},28);world.addBall({900,566},18);
        Step(world);
        Require(world.snowman.active(),"Three stacked snowballs do not create a snowman");
        Require(world.consumeSnowmanEvent(),"Snowman creation event is missing");
        Require(!world.consumeSnowmanEvent(),"Snowman creation event fires repeatedly");
        const auto* head=world.find(world.snowman.ids[2]);
        const auto* mid=world.find(world.snowman.ids[1]);
        Require(std::abs(winter::Length(head->p-mid->p)-(head->radius+mid->radius))<.5f,"The stack is unstable");
        const winter::Vec original=head->p;
        winter::Input pick;pick.mouse=original;pick.pressed=true;pick.held=true;
        world.update(1.f/60,pick);
        Require(world.dragging(),"A snowball cannot be picked up");
        Require(!world.snowman.active(),"Picking up the head leaves an invalid snowman");
        winter::Input move;move.mouse={700,440};move.held=true;
        world.update(1.f/60,move);
        winter::Input cancel;cancel.mouse=move.mouse;cancel.cancel=true;cancel.held=true;
        world.update(1.f/60,cancel);
        Require(!world.dragging(),"Escape does not cancel dragging");
        Require(world.snowman.active(),"Cancel does not restore the stack");
        world.reset();world.configure(1140,760,{{0,212,1126,712}});
        winter::Input collect;collect.mouse={650,705};collect.pressed=true;collect.held=true;
        world.update(1.f/60,collect);collect.pressed=false;
        for(int i=0;i<100;++i) world.update(1.f/60,collect);
        Require(world.balls.size()==1&&world.balls[0].radius>25,"Holding on snow does not grow a snowball");
        world.update(1.f/60,{});
        Require(!world.dragging(),"Releasing does not drop the collected ball");
        const float before=world.shelves[0].height(500);
        winter::Input sweep;sweep.mouse={500,707};sweep.delta={18,0};
        world.update(1.f/60,sweep);
        Require(world.shelves[0].height(500)<before,"Mouse motion does not sweep the snow bank");
        world.configure(980,720,{{0,212,966,672}});Step(world);
        for(const auto& b:world.balls) Require(b.p.x+b.radius<=980&&b.p.y+b.radius<=673,"Resize leaves a snowball out of bounds");
        for(int i=0;i<30;++i) world.addBall({450,400},15);
        Require(world.balls.size()<=12,"Snowball count is not bounded");
        world.reset();
        Require(world.flakes.empty()&&world.balls.empty()&&world.shelves.empty()&&!world.snowman.active(),"Reset leaves winter state behind");
        std::cout<<"PASS: demo authentication, gravity, collision, snowman, drag/cancel, collection, sweep, resize, limits, reset\n";
        return EXIT_SUCCESS;
    } catch(const std::exception& error) {
        std::cerr<<"FAIL: "<<error.what()<<'\n';return EXIT_FAILURE;
    }
}
