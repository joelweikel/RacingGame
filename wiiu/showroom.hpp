#pragma once

// Static lighting, floor rings and recessed wall panels for the garage camera.
struct Showroom {
    using V=glm::vec3;
    Geometry room;
    void build()
    {
        constexpr int segments=96;
        for(int i=0;i<segments;++i) {
            auto p=[](int k,float radius,float height) {
                float a=k*6.2831853f/segments;
                return V(radius*std::cos(a),height,radius*std::sin(a));
            };
            auto band=[&](float r,float y,float r2,float y2,unsigned rgb,float shade=1.f) {
                room.quad(p(i,r,y),p(i+1,r,y),p(i+1,r2,y2),p(i,r2,y2),rgb,shade);
            };
            float light=.8f+.15f*std::cos(i*.2617994f);
            band(0,0,2.92f,0,0x647487);
            band(2.92f,0,2.96f,0,0x9fb6c8);
            band(2.96f,0,3.14f,0,0x1b2a39);
            band(3.14f,0,3.16f,0,i%8?0xffad55:0x152639);
            band(3.16f,0,3.28f,-.09f,0x25384a);
            band(3.28f,-.09f,9,-.09f,0x233345,light);
            band(9,-.09f,9,.12f,0x0b1726);
            band(9,.12f,9,.16f,0x65cffa);
            band(9,.16f,9,1.5f,0x1c2d42,light);
            band(9,1.5f,9,1.56f,0x0b1624);
            band(9,1.56f,9,4.4f,i%4?0x344b61:0x293e52,light);
            band(9,4.4f,9,4.6f,i%6?0xcdeaff:0x1a2a3a);
            band(9,4.6f,9,10,0x152638);
            if(i%6==0) band(8.95f,.16f,8.95f,4.4f,0x101e2c);
        }
        room.upload();
    }
};
