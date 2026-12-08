#include "snow_model.h"
#include <algorithm>
#include <cmath>

namespace winter {
float Length(Vec v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float Shelf::height(float x) const {
    const float t = std::clamp((x-left)/std::max(1.f, right-left), 0.f, 1.f);
    return depth[static_cast<size_t>(t * static_cast<float>(depth.size()-1))];
}
World::World() {
    flakes.reserve(280); particles.reserve(512); balls.reserve(12); shelves.reserve(5);
}
float World::random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng_); }
void World::respawn(Flake& f, bool anywhere) {
    f.p = {random(4, width-4), anywhere ? random(60, height-50) : random(-25, 45)};
    f.radius = random(.85f, 2.7f);
    f.v = {random(-10, 10), random(22, 52) * (.55f + f.radius * .32f)};
    f.alpha = random(.3f, .85f); f.phase = random(0, 6.283f);
}
void World::configure(float w, float h, const std::vector<ShelfSpec>& specs) {
    width = w; height = h;
    for (const auto& spec : specs) {
        auto it = std::find_if(shelves.begin(), shelves.end(), [&](const Shelf& s) { return s.id == spec.id; });
        if (it == shelves.end()) {
            Shelf s; s.id = spec.id;
            for (size_t i = 0; i < s.depth.size(); ++i)
                s.depth[i] = spec.id == 0 ? random(5.f, 9.f) : random(1.2f, 3.2f);
            shelves.push_back(s);
            it = shelves.end()-1;
        }
        it->left = spec.left; it->right = spec.right; it->y = spec.y;
    }
    shelves.erase(std::remove_if(shelves.begin(), shelves.end(), [&](const Shelf& s) {
        return std::none_of(specs.begin(), specs.end(), [&](const ShelfSpec& a) { return a.id == s.id; });
    }), shelves.end());
    for (auto& b : balls) {
        b.p.x = std::clamp(b.p.x, b.radius + 8, width - b.radius - 8);
        b.p.y = std::min(b.p.y, height - 48 - b.radius);
    }
}
void World::reset() {
    flakes.clear(); shelves.clear(); particles.clear(); balls.clear(); snowman = {};
    heldId_ = -1; gathering_ = false; snowmanEvent_ = false; holdAge_ = 0;
}
int World::addBall(Vec p, float r) {
    if (balls.size() >= 12) return -1;
    const int id = nextId_++;
    balls.push_back({id, p, {}, std::clamp(r, 8.f, 42.f), false});
    return id;
}
const Ball* World::find(int id) const {
    for (const auto& b : balls) if (b.id == id) return &b;
    return nullptr;
}
void World::burst(Vec p, int count, bool gold) {
    for (int i = 0; i < count && particles.size() < 512; ++i) {
        const float a = random(-3.14159f, 0.f), speed = random(28, 150), life = random(.5f, 1.35f);
        particles.push_back({p, {std::cos(a)*speed, std::sin(a)*speed}, life, life, random(1.1f, 2.9f), gold});
    }
}
bool World::consumeSnowmanEvent() { const bool result = snowmanEvent_; snowmanEvent_ = false; return result; }
void World::update(float dt, const Input& input, float density) {
    dt = std::clamp(dt, 0.f, 1.f/30.f);
    time += dt;
    const size_t target = static_cast<size_t>(std::clamp(80.f + density * 170.f, 80.f, 250.f));
    while (flakes.size() < target) { Flake f; respawn(f, true); flakes.push_back(f); }
    if (flakes.size() > target) flakes.resize(target);
    for (auto& f : flakes) {
        const Vec before = f.p;
        f.p.x += (f.v.x + std::sin(time*.65f+f.phase)*12.f)*dt;
        f.p.y += f.v.y*dt;
        if (f.p.x < -6) f.p.x = width + 4;
        if (f.p.x > width + 6) f.p.x = -4;
        bool landed = false;
        for (auto& s : shelves) {
            if (f.p.x < s.left+3 || f.p.x > s.right-3) continue;
            const float crest = s.y-s.height(f.p.x);
            if (before.y+f.radius <= crest+3 && f.p.y+f.radius >= crest) {
                const int n = static_cast<int>((f.p.x-s.left)/(s.right-s.left)*static_cast<float>(s.depth.size()-1));
                for (int j = -3; j <= 3; ++j) {
                    const int idx = n+j;
                    if (idx >= 0 && idx < static_cast<int>(s.depth.size()))
                        s.depth[static_cast<size_t>(idx)] = std::min(19.f, s.depth[static_cast<size_t>(idx)]+.42f*(1.f-std::abs(j)*.22f));
                }
                landed = true; break;
            }
        }
        if (landed || f.p.y > height) respawn(f, false);
    }
    const float speed = Length(input.delta)/std::max(.001f, dt);
    // Hovering sweeps the ridge without stealing input from ordinary interface controls.
    if (!input.blocked && heldId_ == -1 && speed > 65) {
        for (auto& s : shelves) {
            if (input.mouse.x < s.left || input.mouse.x > s.right ||
                std::abs(input.mouse.y-(s.y-s.height(input.mouse.x))) > 24) continue;
            for (size_t i = 0; i < s.depth.size(); ++i) {
                const float x = s.left+(s.right-s.left)*static_cast<float>(i)/static_cast<float>(s.depth.size()-1);
                const float near = std::max(0.f, 1.f-std::abs(x-input.mouse.x)/30.f);
                if (near <= 0) continue;
                const float removed = std::min(s.depth[i], near*dt*75.f);
                s.depth[i] -= removed;
                if (removed > .25f && particles.size() < 490) {
                    const float life = random(.3f,.75f);
                    particles.push_back({{x,s.y-s.depth[i]}, {std::clamp(input.delta.x/dt*.2f,-160.f,160.f),random(-85,-25)},
                                         life,life,random(1,2.4f),false});
                }
            }
        }
    }
    if (input.pressed && !input.blocked && heldId_ == -1) {
        for (auto it = balls.rbegin(); it != balls.rend(); ++it) {
            if (Length(it->p-input.mouse) <= it->radius+8) {
                heldId_ = it->id; originalPosition_ = it->p; holdOffset_ = it->p-input.mouse;
                gathering_ = false; holdAge_ = 0; break;
            }
        }
        if (heldId_ == -1 && balls.size() < 12) {
            bool onSnow = false;
            for (const auto& s : shelves) {
                if (input.mouse.x > s.left && input.mouse.x < s.right &&
                    std::abs(input.mouse.y-s.y) < 38) { onSnow = true; break; }
            }
            if (onSnow) {
                heldId_ = addBall(input.mouse,8);
                originalPosition_ = input.mouse; holdOffset_ = {}; gathering_ = true; holdAge_ = 0;
            }
        }
    }
    if (heldId_ != -1) {
        for (auto& b : balls) if (b.id == heldId_) {
            if (input.cancel) {
                b.p = originalPosition_; b.velocity = {}; heldId_ = -1; gathering_ = false;
            } else if (input.held) {
                b.p = input.mouse+holdOffset_;
                b.p.x = std::clamp(b.p.x,b.radius+8,width-b.radius-8);
                b.p.y = std::clamp(b.p.y,65.f+b.radius,height-47.f-b.radius);
                b.velocity = {}; b.resting = false; holdAge_ += dt;
                if (gathering_) {
                    b.radius = std::min(37.f,b.radius+dt*12.f);
                    for (auto& s : shelves) for (size_t i=0; i<s.depth.size(); ++i) {
                        const float x = s.left+(s.right-s.left)*static_cast<float>(i)/static_cast<float>(s.depth.size()-1);
                        if (std::abs(x-b.p.x)<40 && std::abs(s.y-b.p.y)<65)
                            s.depth[i] = std::max(0.f,s.depth[i]-dt*9.f);
                    }
                }
            } else {
                b.velocity = {std::clamp(input.delta.x/std::max(dt,.001f)*.25f,-250.f,250.f),0};
                heldId_ = -1; gathering_ = false;
            }
            break;
        }
    }
    updateBalls(dt);
    detectSnowman();
    if (input.rightPressed && snowman.active()) {
        const auto* head = find(snowman.ids[2]);
        if (head && Length(input.mouse-head->p)<head->radius+45) {
            snowman.celebration = 2.4f; burst(head->p,45,true);
        }
    }
    snowman.celebration = std::max(0.f,snowman.celebration-dt);
    for (auto& p : particles) { p.life -= dt; p.v.y += 150.f*dt; p.p = p.p+p.v*dt; }
    particles.erase(std::remove_if(particles.begin(),particles.end(),[](const Particle& p){return p.life<=0;}),particles.end());
    // Gentle local redistribution creates continuous soft banks rather than spikes.
    for (auto& s : shelves) {
        auto smoothed = s.depth;
        for (size_t i=1; i+1<s.depth.size(); ++i)
            smoothed[i] += (s.depth[i-1]+s.depth[i+1]-2*s.depth[i])*std::min(.2f,dt*2.f);
        s.depth = smoothed;
    }
}
void World::updateBalls(float dt) {
    // Bottom first so upper bodies use this frame's support position.
    std::sort(balls.begin(),balls.end(),[](const Ball& a,const Ball& b){return a.p.y>b.p.y;});
    for (auto& b : balls) {
        if (b.id==heldId_) continue;
        const float oldBottom = b.p.y+b.radius;
        b.velocity.y += 460.f*dt;
        b.p = b.p+b.velocity*dt;
        b.resting = false;
        b.velocity.x *= std::pow(.14f,dt);
        const float floor = height-48;
        float support = floor;
        for (const auto& s : shelves)
            if (b.p.x>s.left+b.radius*.3f && b.p.x<s.right-b.radius*.3f &&
                oldBottom<=s.y+5 && s.y<support) support=s.y;
        if (b.p.y+b.radius>=support && b.velocity.y>=0) {
            b.p.y = support-b.radius; b.velocity.y=0; b.velocity.x*=.65f; b.resting=true;
        }
        for (const auto& other : balls) {
            if (other.id==b.id || other.id==heldId_ || other.p.y<=b.p.y) continue;
            const float dx = std::abs(b.p.x-other.p.x), sum=b.radius+other.radius;
            if (dx>std::min(b.radius,other.radius)*.72f) continue;
            const float top=other.p.y-std::sqrt(std::max(0.f,sum*sum-dx*dx));
            if (b.p.y>=top-2 && b.p.y<other.p.y && b.velocity.y>=0) {
                b.p.y=top; b.velocity.y=0; b.velocity.x=0;
                b.resting=other.resting;
                // Snap aligned drops gently to an exact, stable stack.
                b.p.x += (other.p.x-b.p.x)*std::min(1.f,dt*14.f);
            }
        }
        if (b.p.x<b.radius+8 || b.p.x>width-b.radius-8) {
            b.p.x=std::clamp(b.p.x,b.radius+8,width-b.radius-8); b.velocity.x*=-.25f;
        }
    }
}
void World::detectSnowman() {
    std::array<int,3> found{{-1,-1,-1}};
    for (const auto& base : balls) {
        if (!base.resting || base.id==heldId_) continue;
        for (const auto& mid : balls) {
            if (mid.id==base.id || mid.id==heldId_ || !mid.resting || mid.p.y>=base.p.y) continue;
            if (std::abs(mid.p.x-base.p.x)>12 ||
                std::abs(Length(mid.p-base.p)-(mid.radius+base.radius))>4) continue;
            for (const auto& head : balls) {
                if (head.id==base.id || head.id==mid.id || head.id==heldId_ || !head.resting || head.p.y>=mid.p.y) continue;
                if (std::abs(head.p.x-mid.p.x)<12 &&
                    std::abs(Length(head.p-mid.p)-(head.radius+mid.radius))<4) {
                    found={{base.id,mid.id,head.id}}; break;
                }
            }
            if (found[0]!=-1) break;
        }
        if (found[0]!=-1) break;
    }
    if (found[0]!=-1 && snowman.ids!=found) {
        snowman.ids=found; snowman.celebration=3; snowmanEvent_=true;
        if (const auto* head=find(found[2])) burst(head->p,60,true);
    } else if (found[0]==-1) snowman.ids=found;
}
}
