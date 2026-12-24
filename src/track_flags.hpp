#pragma once
#include "dustline.hpp"
#include "drag_strip.hpp"

// Each strip shares its leading edge with the previous one. Displacement grows
// from zero at the pole, with a slower gust superimposed on the travelling wave.
template<class Emit>
void trackFlags(Course course,float time,Emit emit) {
    using V=glm::vec3;
    const V up(0,1,0);
    // A single world-space wind direction, independent of the road tangent.
    const V wind=glm::normalize(V(1,0,.44f));
    const auto cloth=[&](V base,V span,float height,float taper,unsigned color,bool stripe) {
        const auto normal=glm::normalize(glm::cross(span,up));
        const float phase=base.x*.24f+base.z*.13f;
        const float gust=.78f+.22f*std::sin(time*2.2f+phase);
        V last=base;
        float lastHeight=height;
        for(int j=1;j<=10;++j) {
            const float t=j*.1f;
            const float wave=7.6f*t-6.8f*time+phase;
            const float bend=.21f*std::sin(wave)+.065f*std::sin(1.8f*wave+phase);
            const V edge=base+span*t+normal*(bend*t*gust)+up*(.082f*t*std::sin(wave+.8f));
            const float h=height+t*taper;
            const auto panel=[&](float low,float high,unsigned rgb) {
                emit(last+up*(low*lastHeight),edge+up*(low*h),edge+up*(high*h),last+up*(high*lastHeight),rgb);
            };
            if(stripe) {
                panel(0,.165f,color);
                panel(.165f,.257f,dragway::cream);
                panel(.257f,1,color);
            } else panel(0,1,color);
            last=edge;
            lastHeight=h;
        }
    };
    if(course==Course::DustlineOval) {
        for(int i=0;i<dustline::count;i+=8) for(float side:{dustline::outer,dustline::inner}) {
            if(dustline::opening(i,side)) continue;
            const float s=i*dustline::step;
            const auto base=dustline::road(s,side,2.1f);
            cloth(base,wind*2.f+up*.28f,.8f,-.63f,i%16?0xff5928:0x116581,false);
        }
    } else if(course==Course::DragStrip) {
        for(float side:{-1.f,1.f}) for(int i=0;i<10;++i)
            cloth(dragway::flagPole(i,side)+up*3.64f,wind*1.44f,2.96f,0,i%2?dragway::aqua:dragway::orange,true);
    }
}
