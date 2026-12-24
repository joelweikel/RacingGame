#pragma once
#include "course.hpp"

namespace dustline {
using V = glm::vec3;
constexpr float r=ovalTurnRadius, l=ovalStraightHalfLength, pi=3.14159265f;
constexpr int count=240;
constexpr float step=(4*l+2*pi*r)/count, start=12.f;
constexpr float outer=-9.f, inner=10.f;
constexpr V up{0,1,0};

// Sample the same two straights and semicircles used by the lap gates.
inline V road(float s,float offset,float y)
{
    if (s<=2*l) return {s-l,y,offset};
    s-=2*l;
    if (s<=pi*r) return {l+(r-offset)*std::sin(s/r),y,r-(r-offset)*std::cos(s/r)};
    s-=pi*r;
    if (s<=2*l) return {l-s,y,2*r-offset};
    s-=2*l;
    return {-l-(r-offset)*std::sin(s/r),y,r+(r-offset)*std::cos(s/r)};
}

inline bool opening(int i,float edge) {
    const int section=(i+count)%(count/2);
    return edge<0 && ((section>=6 && section<16) || (section>=48 && section<58));
}

template<class World>
void barrier(World& world,int i,float edge) {
    if (opening(i,edge)) return;
    const float a=i*step,b=(i+1)*step;
    auto wall=[&](float low,float high,unsigned color) {
        world.quad(road(a,edge,low),road(b,edge,low),road(b,edge,high),road(a,edge,high),color);
    };
    wall(-.06f,.78f,i%12<6?0x243347:0xd75026);
    wall(.78f,.87f,0xffe2b5);
    if(i%8==0) {
        auto p=road(a,edge,0);
        world.box(p-V(.07f,0,.07f),p+V(.07f,2.95f,.07f),0x323747);
    }
    for (int neighbor : {i-1,i+1}) {
        if (!opening(neighbor,edge)) continue;
        const V p=road(neighbor<i?a:b,edge,0);
        world.box(p-V(.14f,0,.14f),p+V(.14f,1.65f,.14f),0x008e99);
        for(float h : {.45f,1.12f})
            world.box(p+V(-.15f,h,-.15f),p+V(.15f,h+.19f,.15f),0xfff5cc);
    }
}

template<class World>
void gantry(World& world) {
    for(float side:{-7.f,7.f}) {
        world.box({start,-.1f,side-.21f},{start+.65f,5.6f,side+.21f},0x192536);
        world.box({start-.1f,0,side-.32f},{start+.75f,1.4f,side+.32f},0xff5727);
    }
    world.box({start,4.45f,-7.3f},{start+.65f,5.95f,7.3f},0x152337);
    world.box({start-.03f,4.45f,-7.3f},{start,4.56f,7.3f},0xff642d);
    for(int i=0;i<5;++i)
        world.box({start-.04f,4.12f,i*.42f-1},{start+.2f,4.39f,i*.42f-.74f},0x52ffb2);
}

template<class World>
void mesas(World& world) {
    // Layered sandstone cliffs surrounding the track.
    for(int i=0;i<71;++i) {
        float angle=2*pi*i/71;
        V center=V(std::cos(angle),0,std::sin(angle))*float(234+i*23%67)+V(0,0,r);
        float height=12+i*17%39+(i%11==3?17:0), radius=16+i*7%17;
        for(int j=0;j<8;++j) {
            auto rim=[&](int k,float y,float width){
                float a=k*pi/4;
                return center+V(std::cos(a)*radius*width,height*y,std::sin(a)*radius*width);
            };
            auto band=[&](float y,float y2,float width,float width2,unsigned color){
                world.quad(rim(j,y,width),rim(j+1,y,width),rim(j+1,y2,width2),rim(j,y2,width2),
                           color,.86f+.15f*std::cos(j*pi/4));
            };
            band(-.05f,.48f,1.55f,.78f,0xd98d61);
            band(.48f,.83f,.78f,.72f,0xba6c52);
            band(.83f,.92f,.72f,.69f,0xe49766);
            band(.92f,1,.69f,.68f,0xb56750);
        }
    }
}
} // namespace dustline
