#pragma once

#include "course.hpp"
#include <array>
#include <string_view>

// Both renderers consume the same metre-scale geometry. Group zero is static,
// groups 1..5 are the lit faces of the three ambers, green and red lamps.
namespace dragway {
using V = glm::vec3;
constexpr unsigned ink = 0x12212c, steel = 0x526371, concrete = 0xc7c3b6;
constexpr unsigned cream = 0xfff3d5, orange = 0xff4d15, aqua = 0x00bcb8, glass = 0x25586c;

inline V flagPole(int i,float side) { return {2.f+8.f*i,0,side*11.25f}; }

// Five-column lettering for the gantries, distance signs and wall panels.
inline std::array<int,7> glyph(char c) {
    switch (c) {
    case 'A': return {14,17,17,31,17,17,17};
    case 'D': return {30,17,17,17,17,17,30};
    case 'E': return {31,16,16,30,16,16,31};
    case 'F': return {31,16,16,30,16,16,16};
    case 'G': return {15,16,16,23,17,17,15};
    case 'H': return {17,17,17,31,17,17,17};
    case 'I': return {31,4,4,4,4,4,31};
    case 'C': return {15,16,16,16,16,16,15};
    case 'K': return {17,18,20,24,20,18,17};
    case 'L': return {16,16,16,16,16,16,31};
    case 'O': return {14,17,17,17,17,17,14};
    case 'U': return {17,17,17,17,17,17,14};
    case 'M': return {17,27,21,21,17,17,17};
    case 'N': return {17,25,25,21,19,19,17};
    case 'R': return {30,17,17,30,20,18,17};
    case 'S': return {15,16,16,14,1,1,30};
    case 'T': return {31,4,4,4,4,4,4};
    case 'W': return {17,17,17,21,21,21,10};
    case 'Y': return {17,17,10,4,4,4,4};
    case '0': return {14,17,19,21,25,17,14};
    case '1': return {4,12,4,4,4,4,14};
    case '2': return {14,17,1,6,8,16,31};
    case '3': return {30,1,1,14,1,1,30};
    case '4': return {2,6,10,18,31,2,2};
    case '6': return {14,16,16,30,17,17,14};
    case '8': return {14,17,17,14,17,17,14};
    case '9': return {14,17,17,15,1,1,14};
    default: return {};
    }
}

template<class Face>
void lettering(Face face,V center,V right,float s,std::string_view text,unsigned color) {
    const V Y(0,1,0);
    V start=center-right*((float(text.size())*6-1)*s*.5f)-Y*(3.5f*s);
    for (char c:text) {
        int row=7;
        for (int bits:glyph(c)) {
            --row;
            for (int i=0;i<5;++i) if (bits & (16>>i)) {
                int j=i;
                while (i<4 && (bits & (8>>i))) ++i;
                face(start+right*((j+row*.16f)*s)+Y*(row*s),right*((i-j+1)*s), (Y+.16f*right)*s,color);
            }
        }
        start+=right*(6*s);
    }
}

template<class Emit>
void build(Emit emit,bool shared=false) {
    const V X(1,0,0), Y(0,1,0), Z(0,0,1);
    const auto face = [&](V p,V u,V v,unsigned color) {
        emit(p,p+u,p+u+v,p+v,color,0);
    };
    const auto box = [&](V p,V size,unsigned color) {
        V x=X*size.x,y=Y*size.y,z=Z*size.z;
        p-=size*.5f;
        face(p,z,y,color); face(p+x,y,z,color);
        face(p,x,z,color); face(p+y,z,x,color);
        face(p,y,x,color); face(p+z,x,y,color);
    };
    const auto label = [&](V center,V right,float s,std::string_view text,unsigned color) {
        lettering(face,center,right,s,text,color);
    };
    const auto checks = [&](V p,V right,float size,int cols,int rows) {
        for (int i=0;i<cols;++i) for (int j=0;j<rows;++j)
            face(p+right*(size*i)+Y*(size*j),right*size,Y*size,(i+j)%2?ink:cream);
    };
    // Painted steel timing bridges. The two lanes have a common finish beam.
    for (bool finish:{false,true}) {
        float x=finish?dragFinish:13.5f;
        for (float side:{-1.f,1.f}) {
            float z=side*9.65f;
            box({x,3.45f,z},{1,6.9f,.72f},ink);
            box({x-.51f,3.45f,z},{.04f,6.9f,.37f},orange);
            for (int i=0;i<3;++i)
                face({x-.54f,1.4f+i*.58f,z-.36f},Z*.72f,Y*.27f,cream);
        }
        box({x,6.32f,0},{1,2.24f,20.4f},ink);
        box({x,7.49f,0},{1.08f,.16f,20.6f},orange);
        box({x,5.17f,0},{1.08f,.11f,20.6f},aqua);
        for (float side:{-1.f,1.f}) {
            checks({x-.52f,5.32f,side*8.55f-1.25f},Z,.5f,5,4);
            for (int i=0;i<3;++i)
                face({x-.53f,5.58f,side*6.15f+i*.39f-.66f},Z*.24f,Y*1.48f+Z*.57f,i==0?aqua:orange);
        }
        if (finish) label({x-.53f,6.32f,0},Z,.207f,"FINISH",cream);
        else {
            label({x-.53f,6.68f,0},Z,.149f,"ORANGE AUTOS",cream);
            label({x-.53f,5.72f,0},Z,.088f,"TEST TRACK",aqua);
        }
    }
    // Move the lights onto the shoulders for full-width local racing.
    for (float side:{-1.f,1.f}) {
        const float x=shared?8.5f:4.8f, z=shared?side*8.63f:0.f;
        if (shared || side<0) {
            box({x,.12f,z},{1.28f,.24f,shared?.67f:1.12f},ink);
            box({x,1.84f,z},{.22f,3.6f,.22f},steel);
            box({x,2.41f,z},{.36f,2.9f,shared?.67f:1.12f},ink);
        }
        const float column=shared?z:side*.266f;
        for (float h:{3.52f,3.72f}) box({x-.21f,h,column},{.1f,.09f,.33f},cream);
        for (int i=0;i<5;++i) {
            V p{x-.2f,3.18f-.48f*i,column};
            for (int j=0;j<16;++j) {
                const auto rim = [&](int k){float t=k*.39269908f;return V(0,std::sin(t),std::cos(t));};
                V a=rim(j),b=rim(j+1);
                emit(p+a*.223f,p+b*.223f,p+b*.17f,p+a*.17f,steel,0);
                emit(p,p+.167f*a,p+.167f*b,p,0x271e19,0);
                V q=p-.018f*X;
                emit(q,q+.167f*a,q+.167f*b,q,i<3?0xffa000:i==3?0x16ff62:0xff1800,i+1);
            }
        }
    }
    for (float side:{-1.f,1.f}) {
        const V right=-side*X;
        box({387,.54f,side*9.42f},{854,1.08f,.62f},concrete);
        box({387,1.09f,side*9.42f},{854,.08f,.68f},orange);
        for (int i=-2;i<51;++i) {
            float x=i*8.f;
            V p{x,.57f,side*9.095f};
            face(p-right*3.96f-Y*.42f,right*7.92f,Y*.84f,i%3==0?orange:ink);
            if (i<12 || i>45) label(p-Z*(side*.02f),right,.083f,i%2?"TEST TRACK":"ORANGE AUTOS",cream);
            else for (int j=0;j<4;++j) face(p-Z*(side*.02f)+right*(j*.55f-1.f)-Y*.34f,
                right*.36f,Y*.68f+right*.38f,j==3?aqua:cream);
        }
        for (float x:{18.288f,100.584f,201.168f,304.8f,dragFinish}) {
            if (x<20 && side>0) continue; // The near bridge upright masks this board.
            const char* distance=x<20?"60":x<110?"330":x<210?"660":x<310?"1000":"1320";
            box({x,1.56f,10.6f*side},{.15f,3.12f,.15f},steel);
            box({x,2.8f,10.6f*side},{.21f,1.17f,3.05f},ink);
            label({x-.12f,2.8f,10.6f*side},Z,.106f,distance,cream);
        }
        // Track lights, paired fixtures and cantilevered arms.
        for (int i=0;i<19;++i) {
            float x=6.f+34*i,z=10.7f*side;
            box({x,5.45f,z},{.16f,10.9f,.16f},steel);
            box({x,10.86f,z-side*1.05f},{.21f,.18f,2.3f},ink);
            box({x,10.72f,z-side*2},{1.6f,.28f,.86f},ink);
            box({x,10.56f,z-side*2},{1.48f,.07f,.76f},cream);
        }
        // Grandstands with banks of seats, access aisles and a floating roof.
        for (int block=0;block<4;++block) {
            float x=(side>0?23.f:5.f)+block*18.f;
            for (int j=0;j<10;++j) {
                float h=.68f+.5f*j,z=side*(13.f+j*.91f);
                box({x,h*.5f,z},{17.98f,h,.92f},concrete);
                for (int bay:{-1,1})
                    box({x+4.5f*bay,h+.21f,z},{7.92f,.43f,.68f},j%5<2?orange:j%5==2?cream:glass);
            }
            for(float dz:{13.f,22.f}) box({x-8.6f,4.67f,side*dz},{.2f,9.34f,.2f},ink);
            box({x,9.34f,17.f*side},{18,.32f,11},cream);
            box({x,9.36f,11.46f*side},{18,.74f,.18f},block%2?orange:ink);
            box({x,8.95f,11.46f*side},{18,.12f,.19f},aqua);
            for (int beam=0;beam<5;++beam)
                box({x-8.6f+3.6f*beam,9.01f,17.f*side},{.15f,.35f,10.9f},steel);
            box({x,8.81f,side*13.f},{17.99f,.21f,.18f},ink);
        }
        // Flags and orange cones in the braking zone.
        for (int i=0;i<10;++i) {
            V p=flagPole(i,side);
            box(p+Y*3.3f,{.065f,6.6f,.065f},steel);
        }
        for(int i=0;i<19;++i) {
            V p(414.f+21*i,0,side*7.85f);
            box(p+.05f*Y,{.68f,.1f,.68f},ink);
            for(int k=0;k<8;++k) {
                auto cone=[&](int j,float h){float t=j*.78539816f;return p+Y*h+V(std::cos(t),0,std::sin(t))*(.29f-.32f*h);};
                for (float h:{.1f,.33f,.56f})
                    emit(cone(k,h),cone(k+1,h),cone(k+1,h+.23f),cone(k,h+.23f),h==.33f?cream:orange,0);
            }
        }
    }
    // Glazed starter's tower with external mullions and an overhanging deck.
    box({2,3.6f,16},{14,7.2f,8},cream);
    for (int level=0;level<2;++level) {
        float y=4.3f+level*3.2f;
        box({2,y,16},{14.5f,2.7f,8.7f},glass);
        box({2,y+1.46f,16},{15.8f,.45f,9.8f},level?orange:ink);
        for(int j=0;j<=7;++j) box({-5.f+j*2,y,11.6f},{.12f,2.78f,.13f},ink);
        for(int j=0;j<=4;++j) box({-5.3f,y,12.f+j*2},{.13f,2.78f,.14f},ink);
    }
    box({2,10,16},{13,1.66f,.28f},ink);
    label({2,10,15.83f},-X,.16f,"ORANGE AUTOS",cream);
    box({812,.8f,0},{2,1.6f,19},ink);
    checks({810.97f,.08f,-9},Z,.72f,25,2);

    // Wind-eroded sandstone buttes. Each ring changes silhouette and strata.
    for (int i=0;i<42;++i) {
        float x=(i/2)*66.f-218, z=(i%2?1.f:-1.f)*(150+66*std::sin(i*4.32f));
        if (std::abs(z)<112) z=std::copysign(112.f,z);
        if (i>=36) {x=930+40*std::cos(float(i));z=(i-39)*64.f;}
        float h=38+22*std::sin(i*6.98f)+16*std::cos(i*3.5f);
        if (i==12 || i==17) h=87;
        constexpr float levels[]={-.08f,.28f,.43f,.48f,.82f,.89f,.97f,1};
        constexpr float radii[]={1.5f,1,.72f,.65f,.57f,.5f,.51f,.44f};
        constexpr unsigned colors[]={0xb97b50,0xbd6740,0x954b34,0xc87749,0xe59860,0x934330,0xd57e4d};
        auto point=[&](int j,int k) {
            float a=(j%16)*.39269908f;
            float r=radii[k]*(1+.12f*std::sin(5*a+i)+.08f*std::sin(9*a+k*.26f));
            return V(x+78*r*std::cos(a),h*levels[k]*(1+.06f*std::cos(3*a)),z+50*r*std::sin(a));
        };
        for(int j=0;j<16;++j) {
            for(int k=0;k<7;++k) emit(point(j,k),point(j,k+1),point(j+1,k+1),point(j+1,k),colors[k],0);
            emit(point(j,7),V(x,h,z),point(j+1,7),point(j,7),0xcf814c,0);
        }
    }
}
} // namespace dragway
