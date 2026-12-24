#pragma once
#include "drag_strip.hpp"
#include <algorithm>

namespace dragway {
inline constexpr std::array posters{"poster-A4.png","poster-Club.png","poster-dax.png",
                                    "poster-MMORP3.png","poster-President.png"};

// The board origin is its bottom centre. Local X runs left to right as seen
// on approach, Y points up and Z faces the oncoming cars.
template<class Visit>
void boards(Visit visit) {
    constexpr std::array stations{102.f,170.f,238.f,306.f,374.f};
    static_assert(stations.size()==posters.size());
    for (std::size_t i=0;i<posters.size();++i) {
        const float side=i%2?1.f:-1.f;
        const V right(-side*.5f,0,.8660254f),up(0,1,0);
        const V origin(stations[i],2.4f,side*16.4f);
        glm::mat4 pose(1.f);
        pose[0]=glm::vec4(right,0);
        pose[1]=glm::vec4(up,0);
        pose[2]=glm::vec4(glm::cross(right,up),0);
        pose[3]=glm::vec4(origin,1);
        visit(i,pose);
    }
}

inline glm::vec2 posterSize(float aspect) {
    const float height=std::min(7.2f,15.f/aspect);
    return {height*aspect,height};
}

template<class World>
void frames(World& world,const std::array<float,posters.size()>& aspects) {
    boards([&](unsigned index,const glm::mat4& pose) {
        const auto size=posterSize(aspects[index]);
        const V x=pose[0],y=pose[1],n=pose[2],p=pose[3];
        const V lower=p-x*(size.x*.5f+.18f)-y*.18f-n*.045f;
        const V across=x*(size.x+.36f),high=y*(size.y+.36f),back=-n*.28f;
        world.quad(lower,lower+across,lower+across+high,lower+high,ink);
        world.quad(lower+back,lower+back+high,lower+back+high+across,lower+back+across,steel);
        for(float side:{0.f,1.f}) {
            const V edge=lower+side*across;
            world.quad(edge,edge+high,edge+high+back,edge+back,ink);
            const V rail=lower+side*high;
            world.quad(rail,rail+across,rail+across+back,rail+back,orange);
            const V post=p+(side-.5f)*size.x*.65f*x-n*.53f;
            world.box(post-V(.15f,p.y,.15f),post+V(.15f,size.y-.1f,.15f),steel);
        }
        const V trim=lower+n*.022f;
        world.quad(trim,trim+across,trim+across+y*.12f,trim+y*.12f,orange);
    });
}
} // namespace dragway
