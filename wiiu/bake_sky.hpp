#pragma once
#include <random>

// Host-side equivalent of the GL volume sampler and zone_clouds.hpp.
// Only the integrated radiance travels to the console.
namespace skyBake {
using V=glm::vec3;
using glm::mix;
using glm::smoothstep;
float field(V p)
{
    static const auto noise=[]{
        std::array<float,32768> a;
        std::mt19937 rng(613u);
        for(auto& v:a) v=(rng()>>24)/255.f;
        return a;
    }();
    p=p*32.f-.5f;
    auto i=glm::ivec3(glm::floor(p));
    auto f=glm::fract(p);
    auto row=[&](int y,int z) {
        int k=((z&31)*32+(y&31))*32;
        return mix(noise[k+(i.x&31)],noise[k+((i.x+1)&31)],f.x);
    };
    auto slice=[&](int z){return mix(row(i.y,z),row(i.y+1,z),f.y);};
    return mix(slice(i.z),slice(i.z+1),f.z);
}

V zoneSky(V ray)
{
    V glow(0);
    float trans=1,last=0;
    for(int i=1;i<=56 && trans>.015f;++i) {
        float u=i/56.f,next=490*u*(.30f+.70f*u);
        V p=V(0,5,0)+ray*((last+next)*.5f);
        V q=p-V(68,0,79);
        float radius=std::hypot(q.x,q.z),angle=.43f*std::sin(q.y*.015f+radius*.009f);
        float c=std::cos(angle),s=std::sin(angle);
        q=V(c*q.x+s*q.z,q.y,-s*q.x+c*q.z);
        V space=q*V(1,1.42f,1)*.00069f;
        auto mediumAt=[](V x){return field(x*2.17f+V(.17f,.46f,.30f));};
        float a=field(space),b=mediumAt(space),fine=field(space*4.26f+V(.71f,.17f,.44f));
        float shape=.54f*a+.30f*b+.16f*fine;
        float trough=1-smoothstep(7.f,24.f,std::abs(p.y+27-24*(a-.5f)));
        float canopy=1-smoothstep(8.f,33.f,std::abs(p.y-51+36*(b-.5f)));
        float outer=smoothstep(110.f,217.f,radius)*(1-smoothstep(12.f,89.f,std::abs(p.y-18)));
        float cloud=smoothstep(.46f,.66f,shape)*(.24f*trough+.17f*canopy+.13f*outer);
        float mist=(.00038f+.0021f*smoothstep(.23f,.76f,b))*std::exp(-std::abs(p.y+6-32*(a-.5f))*.049f);
        float t=.5f+.5f*std::sin(.023f*q.x+.012f*q.z+.031f*p.y+a*2.3f+.6f);
        V blue(.04f,.17f,.54f);
        V color=mix(blue,V(.25f,.048f,.67f),smoothstep(.13f,.49f,t));
        color=mix(color,V(.025f,.63f,.46f),smoothstep(.54f,.81f,t));
        color=mix(color,V(.49f,.85f,.11f),smoothstep(.87f,.997f,t)*smoothstep(.34f,.63f,b));
        V ahead=space+V(.010f,.014f,.007f);
        float light=glm::clamp(.26f+5*(.54f*(a-field(ahead))+.30f*(b-mediumAt(ahead))),.07f,1.13f);
        float cavity=std::exp(-glm::length((p-V(176,49,104))*V(.012f,.019f,.013f)));
        color=color*light+cavity*cavity*V(.42f,.50f,.34f);
        V fog=mix(mix(V(.48f,.081f,.31f),blue,smoothstep(.13f,.51f,t)),V(.055f,.43f,.31f),smoothstep(.55f,.93f,t));
        float density=cloud+mist,vis=std::exp(-density*(next-last));
        glow+=trans*(1-vis)*(color*cloud+fog*mist)/std::max(.00001f,density);
        trans*=vis;
        last=next;
    }
    float light=std::pow(std::max(0.f,glm::dot(ray,glm::normalize(V(1,.32f,.53f)))),12.f);
    V sky=mix(V(.006f,.003f,.021f),V(.024f,.019f,.089f),std::exp(-3.4f*std::abs(ray.y+.11f)));
    return glm::sqrt(glow+trans*(sky+V(.05f,.2f,.15f)*light));
}

V regular(V ray,bool night)
{
    float h=std::max(ray.y,0.f);
    auto p=glm::vec2(ray.x,ray.z)*glm::vec2(1.8f,1.2f)/(h+.13f);
    // Rotate successive octaves so grazing angles don't expose a square grid.
    glm::mat2 spin(.8f,.6f,-.6f,.8f);
    p=spin*p+.58f*glm::vec2(skyNoise(p*1.3f),skyNoise(p*1.14f+3.2f));
    float noise=skyNoise(p)*.52f+skyNoise(spin*p*2.1f)*.27f+
                skyNoise(spin*spin*p*4.3f)*.15f+skyNoise(p*8.7f)*.06f;
    float cover=smoothstep(.45f,.70f,noise)*smoothstep(.01f,.11f,h);
    V sky=mix(V(.58f,.69f,.74f),V(.047f,.19f,.43f),std::pow(h,.45f));
    V cloud=mix(V(.56f,.65f,.76f),V(1,.99f,.96f),smoothstep(.49f,.68f,noise));
    if(night) {
        sky=mix(V(.025f,.042f,.09f),V(.001f,.003f,.014f),std::pow(h,.38f));
        cloud*=V(.054f,.077f,.12f);
    }
    return glm::sqrt(mix(sky,cloud,.86f*cover));
}
}

void bakeDomes(MeshWriter& m)
{
    using namespace skyBake;
    FILE* ranges=std::fopen("build/wiiu/domes.inc","w");
    if(!ranges) throw std::runtime_error("Cannot write sky ranges");
    for(int mode=0;mode<3;++mode) {
        constexpr int w=224,h=112;
        for(int j=0;j<=h;++j) for(int i=0;i<=w;++i) {
            float yaw=(i%w)*6.2831853f/w,lat=(float(j)/h-.5f)*3.14159265f;
            V d(std::cos(lat)*std::cos(yaw),std::sin(lat),std::cos(lat)*std::sin(yaw));
            V rgb=mode==2 ? zoneSky(d) : regular(d,mode==1);
            m.vertices.insert(m.vertices.end(),{d.x,d.y,d.z,1,rgb.r,rgb.g,rgb.b,1});
            if(i && j) {
                unsigned k=j*(w+1)+i;
                m.indices.insert(m.indices.end(),{k-w-2,k-w-1,k,k-w-2,k,k-1});
            }
        }
        m.finish(ranges,"");
        std::fputs(",\n",ranges);
    }
    std::fclose(ranges);
}
