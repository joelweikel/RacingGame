#pragma once
#include "hud.hpp"
using P=glm::vec2;
using C=glm::vec4;
constexpr float tau=6.2831853f;
constexpr C snow{.97f,.99f,1,1},blue{.06f,.32f,.78f,1},navy{.027f,.065f,.14f,1},ice{.70f,.85f,1,1};
constexpr UiFont bold=UiFont::Display;
inline P radial(float a){return {std::cos(a),std::sin(a)};}
UiBox UiDraw::viewportBounds() const {return {0,0,1280,720};}
RasterVertex UiDraw::vertex(P p,C c) const {
    p=(p*zoom+offset)/P(640,-360)+P(-1,1);
    return {p.x,p.y,0,1,c.r,c.g,c.b,c.a};
}
void UiDraw::quad(P a,P b,P c,P d,C lo,C hi) {
    auto u=vertex(a,lo),v=vertex(b,lo),w=vertex(c,hi),x=vertex(d,hi);
    vertices.insert(vertices.end(),{u,v,w,u,w,x});
}
void UiDraw::poly(std::initializer_list<P> points,C c) {
    for(size_t i=2;i<points.size();++i){
        auto p=points.begin();
        vertices.insert(vertices.end(),{vertex(*p,c),vertex(p[i-1],c),vertex(p[i],c)});
    }
}
void UiDraw::gradient(UiBox b,C a,C c) {
    P p(b.x,b.y),x(b.w,0),y(0,b.h);
    quad(p,p+x,p+x+y,p+y,a,c);
}
void UiDraw::rect(UiBox b,C c){gradient(b,c,c);}
void UiDraw::roundedGradient(UiBox b,float r,C a,C c,bool horizontal) {
    if(b.w<=0 || b.h<=0) return;
    r=std::min(r,.5f*std::min(b.w,b.h));
    float h=horizontal?b.w:b.h,w=horizontal?b.h:b.w;
    auto pos=[&](float x,float y){return P(b.x,b.y)+(horizontal?P(y,x):P(x,y));};
    float prev=0,left=r;
    auto band=[&](float y,float dx){
        if(y>prev) quad(pos(left,prev),pos(w-left,prev),pos(w-dx,y),pos(dx,y),
                       glm::mix(a,c,prev/h),glm::mix(a,c,y/h));
        prev=y; left=dx;
    };
    int steps=r>100?32:6;
    for(int i=1;i<=steps;++i){auto p=radial(i*tau/(4*steps));band(r*(1-p.x),r*(1-p.y));}
    band(h-r,0);
    for(int i=1;i<=steps;++i){auto p=radial(i*tau/(4*steps));band(h-r+r*p.y,r*(1-p.x));}
}
void UiDraw::rounded(UiBox b,float r,C c){roundedGradient(b,r,c,c);}
void UiDraw::beveled(UiBox b,float r,C a,C c,C top,C bottom){
    roundedGradient(b,r,top,bottom);
    roundedGradient({b.x+1.5f,b.y+1.5f,b.w-3,b.h-3},r-1,a,c);
}
void UiDraw::line(P a,P b,float w,C c){
    P d=b-a;
    if(glm::dot(d,d)<.0001f)return;
    P n=glm::normalize(P(-d.y,d.x))*(w*.5f);
    quad(a+n,a-n,b-n,b+n,c,c);
}
void UiDraw::arcGradient(P center,P r,float start,float end,float w,C a,C b){
    int count=std::max(2,int(std::abs(end-start)*16));
    P prev=radial(start);
    for(int i=1;i<=count;++i){
        float t=float(i)/count;
        auto p=radial(glm::mix(start,end,t));
        auto lo=r-w*.5f,hi=r+w*.5f;
        quad(center+lo*prev,center+hi*prev,center+hi*p,center+lo*p,glm::mix(a,b,float(i-1)/count),glm::mix(a,b,t));
        prev=p;
    }
}
void UiDraw::arc(P p,P r,float a,float b,float w,C c){arcGradient(p,r,a,b,w,c,c);}
void UiDraw::circle(P p,float r,C c){rounded({p.x-r,p.y-r,r*2,r*2},r,c);}
void UiDraw::bloom(UiBox b,C c){
    auto center=vertex(b.center(),c);
    C edge=c;edge.a=0;
    P extent(b.w*.65f+18,b.h*.65f+18);
    auto prev=vertex(b.center()+radial(0)*extent,edge);
    for(int i=1;i<=32;++i){
        auto next=vertex(b.center()+radial(i*tau/32)*extent,edge);
        vertices.insert(vertices.end(),{center,prev,next});
        prev=next;
    }
}

struct FaceGlyph {int advance,first,count;};
struct Strip {short a,b,c,d,y,end;};
#include "type.inc"
static int glyphIndex(unsigned char ch){return ch==0xad?95:ch>=32&&ch<=126?ch-32:31;}
float UiDraw::measure(std::string_view text,float size,UiFont f) const {
    int width=0;
    for(unsigned char c:text) if(c!=0xc3) width+=faces[int(f)][glyphIndex(c)].advance;
    return width*size/192;
}
void UiDraw::text(std::string_view text,P pos,float size,C color,UiFont f) {
    float unit=size/192;
    for(unsigned char c:text) {
        if(c==0xc3) continue;
        auto& glyph=faces[int(f)][glyphIndex(c)];
        for(int i=glyph.first;i<glyph.first+glyph.count;++i){
            auto s=shapes[i];
            quad(pos+P(s.a,s.y)*unit,pos+P(s.b,s.y)*unit,
                 pos+P(s.d,s.end)*unit,pos+P(s.c,s.end)*unit,color,color);
        }
        pos.x+=unit*glyph.advance;
    }
}
inline void centerText(UiDraw& u,std::string_view s,float x,float y,float size,C c,UiFont f=UiFont::Label){
    u.text(s,{x-u.measure(s,size,f)*.5f,y},size,c,f);
}
