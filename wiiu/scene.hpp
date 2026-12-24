#pragma once

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstring>

extern "C" const unsigned char racingMeshes[];

struct RasterVertex { float x,y,z,w,r,g,b,a; };
static_assert(sizeof(RasterVertex)==32);

void setMatrix(const glm::mat4& m)
{
    GX2SetVertexUniformReg(0,16,glm::value_ptr(m));
}

void drawMesh(const MeshRange& mesh, const glm::mat4& m,const RasterVertex* dynamic=nullptr,const CarSetup* setup=nullptr)
{
    if (!mesh.indices) return;
    const auto data = racingMeshes+mesh.offset;
    unsigned bytes = mesh.vertices*sizeof(RasterVertex);
    setMatrix(m);
    GX2SetAttribBuffer(0,bytes,sizeof(RasterVertex),dynamic ? static_cast<const void*>(dynamic) : data);
    if(!setup) {
        GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES,mesh.indices,GX2_INDEX_TYPE_U32,data+bytes,0,1);
        return;
    }
    unsigned first=0;
    for(unsigned i=0;i<mesh.ends.size();++i) {
        unsigned end=mesh.ends[i];
        if(end>first && setup->shows(CarPart(i)))
            GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES,end-first,GX2_INDEX_TYPE_U32,data+bytes+first*4,0,1);
        first=end;
    }
}

struct Geometry {
    using V = glm::vec3;
    std::vector<RasterVertex> vertices;

    void quad(V a,V b,V c,V d,unsigned rgb,float shade=1.f)
    {
        V color=V(rgb>>16,(rgb>>8)&255,rgb&255)*(shade/255.f);
        for(auto p:{a,b,c,a,c,d})
            vertices.push_back({p.x,p.y,p.z,1,color.r,color.g,color.b,1});
    }

    void box(V lo,V hi,unsigned rgb)
    {
        V x{hi.x-lo.x,0,0}, y{0,hi.y-lo.y,0}, z{0,0,hi.z-lo.z};
        quad(lo,lo+y,lo+y+z,lo+z,rgb);
        quad(hi,hi-y,hi-y-z,hi-z,rgb,.68f);
        quad(lo,lo+x,lo+x+y,lo+y,rgb,.8f);
        quad(hi,hi-x,hi-x-y,hi-y,rgb,.61f);
        quad(lo+y,lo+y+x,hi,lo+y+z,rgb,1.15f);
        quad(lo,lo+z,lo+x+z,lo+x,rgb,.4f);
    }

    void upload()
    {
        if (vertices.empty()) return;
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,vertices.data(),vertices.size()*sizeof(RasterVertex));
    }

    void draw(const glm::mat4& matrix) const { drawRange(matrix,0,vertices.size()); }

    void drawRange(const glm::mat4& matrix,size_t first,size_t end) const
    {
        if (end<=first) return;
        setMatrix(matrix);
        GX2SetAttribBuffer(0,vertices.size()*sizeof(RasterVertex),sizeof(RasterVertex),vertices.data());
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES,end-first,first,1);
    }
};

#include "landscapes.hpp"
#include "atmosphere.hpp"
#include "car_lighting.hpp"
#include "optics.hpp"
#include "showroom.hpp"

struct Scene {
    Landscapes landscapes;
    Showroom showroom;
    Atmosphere atmosphere;
    glm::mat4 view{1};
    float fov=55.f;
    using V = glm::vec3;
    Geometry world,nightWorld,stars;
    size_t ovalRoadEnd=0;
    float viewFar=480.f;
    Optics optics;
    glm::mat4 skyView{1};
    CarLighting lighting,secondLighting;
    static constexpr float r=ovalTurnRadius, l=ovalStraightHalfLength, w=ovalRoadHalfWidth;
    static constexpr float pi=3.14159265f;
    static constexpr V up{0,1,0};

    // Sample the same two straights and semicircles used by the lap gates.
    static V road(float s,float offset,float y)
    {
        if (s<=2*l) return {s-l,y,offset};
        s-=2*l;
        if (s<=pi*r) return {l+(r-offset)*std::sin(s/r),y,r-(r-offset)*std::cos(s/r)};
        s-=pi*r;
        if (s<=2*l) return {l-s,y,2*r-offset};
        s-=2*l;
        return {-l-(r-offset)*std::sin(s/r),y,r+(r-offset)*std::cos(s/r)};
    }

    void build()
    {
        landscapes.build();
        showroom.build();
        // Reuse the same star field for both displays.
        for(int i=1;i<=920;++i) {
            float a=i*2.39996323f,h=i/921.f,r=std::sqrt(1-h*h);
            V p=V(std::sin(a)*r,h,std::cos(a)*r)*180.f;
            V x=glm::normalize(glm::cross(p,up))*(.10f+.04f*(i%5));
            V y=glm::cross(p,x)/180.f;
            stars.quad(p-x,p+y,p+x,p-y,0xe0ebff,.38f+.07f*(i%9));
        }
        stars.upload();
        world.quad({-320,-.04f,-320},{320,-.04f,-320},{320,-.04f,320},{-320,-.04f,320},0xe4ad72);
        constexpr int count=240;
        constexpr float step=(4*l+2*pi*r)/count;
        for(int i=0;i<count;++i) {
            float a=i*step,b=(i+1)*step;
            auto lane=[&](float left,float right,float y,unsigned color){
                world.quad(road(a,left,y),road(b,left,y),road(b,right,y),road(a,right,y),color);
            };
            lane(-w,w,0,0x444957);
            if(i%4<2) lane(-.063f,.063f,.008f,0xddd6bf);
            for(float sign:{-1.f,1.f}) {
                lane(sign*(w-.23f),sign*(w-.08f),.009f,0xfff2d9);
                lane(sign*w,sign*(w+.85f),.012f,i%2?0xf75529:0xffeed2);
                lane(sign*(w+.85f),sign*(w+2),-.014f,0xc38856);
                float edge=sign<0?-9.f:10.f;
                auto wall=[&](float low,float high,unsigned color) {
                    world.quad(road(a,edge,low),road(b,edge,low),road(b,edge,high),road(a,edge,high),color);
                };
                wall(-.06f,.78f,i%12<6?0x243347:0xd75026);
                wall(.78f,.87f,0xffe2b5);
                if(i%8==0) {
                    auto p=road(a,edge,0);
                    world.box(p-V(.07f,0,.07f),p+V(.07f,2.95f,.07f),0x323747);
                    world.quad(p+up*2.1f,road(a+2,edge,2.38f),road(a+2,edge,2.55f),p+up*2.9f,
                               i%16?0xff5928:0x116581);
                }
            }
        }
        float start=lapGates(Course::DustlineOval).front().center.x;
        for(int i=0;i<2;++i) for(int j=0;j<20;++j) {
            float x=start+.56f*i,z=(j-10)*.56f;
            world.quad({x,.02f,z},{x+.56f,.02f,z},{x+.56f,.02f,z+.56f},{x,.02f,z+.56f},
                       (i+j)%2?0x171e29:0xfff9ec);
        }
        ovalRoadEnd=world.vertices.size();
        for(float side:{-7.f,7.f}) {
            world.box({start,-.1f,side-.21f},{start+.65f,5.6f,side+.21f},0x192536);
            world.box({start-.1f,0,side-.32f},{start+.75f,1.4f,side+.32f},0xff5727);
        }
        world.box({start,4.45f,-7.3f},{start+.65f,5.95f,7.3f},0x152337);
        world.box({start-.03f,4.45f,-7.3f},{start,4.56f,7.3f},0xff642d);
        for(int i=0;i<5;++i)
            world.box({start-.04f,4.12f,i*.42f-1},{start+.2f,4.39f,i*.42f-.74f},0x52ffb2);
        const char* name="DUSTLINE";
        float pen=-2.25f;
        for(;*name;++name) {
            auto& g=fonts[0][*name-32];
            for(int y=0;y<24;++y) for(int x=0;x<g.width;++x) if(g.rows[y]&(1ull<<x)) {
                V p{start-.06f,5.81f-y*.057f,pen+x*.057f},h{0,-.058f,0},d{0,0,.058f};
                world.quad(p,p+h,p+h+d,p+d,0xfff6da);
            }
            pen+=(g.width+1)*.057f;
        }
        // Layered sandstone cliffs surrounding the track.
        for(int i=0;i<71;++i) {
            float angle=2*pi*i/71;
            V center=V(std::cos(angle),0,std::sin(angle))*float(138+i*23%67)+V(0,0,r);
            float height=13+i*17%34, radius=13+i*7%19;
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
        // Bake the gantry shadow and the pools along the track into separate
        // day/night streams. Changing time of day only switches buffers.
        nightWorld=world;
        for(size_t i=0;i<world.vertices.size();++i) {
            auto& v=world.vertices[i];
            auto& n=nightWorld.vertices[i];
            V rgb(v.r,v.g,v.b);
            float x=std::max(0.f,std::abs(v.x)-l);
            float edge=std::abs(std::hypot(x,v.z-r)-r);
            float pool=std::max(0.f,1-std::abs(std::remainder(v.x+v.z,23.f))*.085f);
            V lit=rgb*V(.21f,.29f,.46f);
            if(edge<11) lit+=rgb*V(.59f,.45f,.26f)*pool*pool;
            if(v.y>4 && (v.g>.88f || v.r>.96f)) lit=rgb;
            n.r=lit.r; n.g=lit.g; n.b=lit.b;
            if(v.y<.05f && std::abs(v.z)<8 && v.x<start-16 && v.x>start-25) {
                v.r*=.67f; v.g*=.7f; v.b*=.8f;
            }
        }
        nightWorld.upload();
        world.upload();
    }

    void update(const Race& race)
    {
        viewFar=480.f;
        if(race.duelSetup || race.duelMap) {
            fov=32.5f;
            const V target(0,.64f,0), eye=target+V(-11.9f,2.45f,0);
            view=glm::lookAt(eye,target,up);
            lighting.update(race,eye);
            secondLighting.update(race,eye,true);
            atmosphere.update(race,view);
            return;
        }
        if(race.inMenu()) {
            auto& g=race.garage;
            fov=42;
            V target(0,.67f,0);
            float distance=7.25f+3.9f*glm::smoothstep(.28f,1.15f,g.pitch);
            V eye=target+distance*(forward(g.yaw)*(-std::cos(g.pitch))+up*std::sin(g.pitch));
            view=glm::lookAt(eye,target,up);
            lighting.update(race,eye);
            atmosphere.update(race,view);
            return;
        }
        if(race.ovalView()) {
            const V center{0,0,ovalTurnRadius};
            view=glm::lookAt(center+up*60.f,center,V(0,0,-1));
            atmosphere.update(race,view);
            return;
        }
        if(race.local.active) {
            const auto frame=localCameraFrame(race.local,1.85f);
            viewFar=std::max(1250.f,frame.distance*2.f+100.f);
            const V orbit=forward(0);
            constexpr float pitch=.32f;
            V eye=frame.target-orbit*(frame.distance*std::cos(pitch))+up*(frame.distance*std::sin(pitch));
            view=glm::lookAt(eye,frame.target,up);
            fov=frame.fov;
            skyView=glm::scale(glm::mat4(glm::mat3(view)),V(180));
            landscapes.update(race,frame.target,glm::perspective(glm::radians(fov),1.85f,.28f,viewFar)*view);
            lighting.update(race,eye);
            secondLighting.update(race,eye,true);
            atmosphere.update(race,view);
            optics.update(race,lighting,landscapes,eye,view,fov);
            return;
        }
        auto& car=race.car;
        ChaseCamera camera=race.camera;
        const bool drag=race.course()==Course::DragStrip;
        if(drag) {
            viewFar=1250.f;
            camera.pitch=std::max(-.29f,camera.pitch-.136f);
        }
        camera.offsetForJet=false;
        if (race.rearView) {
            camera.yaw=pi;
            camera.pitch=0;
        }
        const auto pose=chaseView(camera,car,race.asset.model,race.terrain ? &*race.terrain : nullptr,
                                  race.course()==Course::MmorpZone);
        auto eye=pose.eye;
        view=glm::lookAt(eye,pose.target+up*(drag?.51f:0.f),up);
        if (race.overhead) {
            auto dir=forward(car.heading+camera.yaw);
            eye=car.position+up*34.f;
            view=glm::lookAt(eye,car.position+dir*6.f,dir);
        }
        lighting.update(race,eye);
        fov=race.overhead ? 55.f : pose.fov;
        skyView=glm::scale(glm::mat4(glm::mat3(view)),V(180));
        // Use a conservative frustum for both TV and GamePad.
        landscapes.update(race,race.overhead ? car.position : eye,glm::perspective(glm::radians(fov),1.85f,.28f,viewFar)*view);
        atmosphere.update(race,view);
        optics.update(race,lighting,landscapes,eye,view,fov);
    }

    void draw(const Race& race,float aspect) const
    {
        auto& car=race.car;
        auto& asset=race.asset;
        auto& v=cars[race.index];
        auto projection=glm::perspective(glm::radians(fov),aspect,.28f,viewFar);
        if(race.duelSetup || race.duelMap) {
            projection[2][1]=-.44f;
        } else if(race.inMenu()) {
            projection[2][0]=-.36f;
            projection[2][1]=-.09f;
        }
        auto vp=projection*view;
        static constexpr MeshRange domes[]={
#include "domes.inc"
        };
        bool zone=race.course()==Course::MmorpZone;
        if(!race.inMenu()) drawMesh(domes[zone?2:int(race.night)],projection*skyView);
        if(race.night && !zone) stars.draw(projection*glm::mat4(glm::mat3(view)));
        GX2SetDepthOnlyControl(TRUE,TRUE,GX2_COMPARE_FUNC_LESS);
        auto scenery=[&](const glm::mat4& matrix,bool blur=false) {
            if(race.course()==Course::DustlineOval) {
                auto& oval=race.night?nightWorld:world;
                if(blur) oval.drawRange(matrix,6,ovalRoadEnd);
                else oval.draw(matrix);
            } else landscapes.draw(race,matrix,blur);
        };
        if(race.inMenu()) showroom.room.draw(vp);
        else scenery(vp);
        // Accumulate two shutter samples around the vanishing point. Keep
        // the original depth for the car, particles and light sprites.
        float speed=race.camera.speedEffect;
        if(speed>.04f && !race.overhead && !race.paused) {
            GX2SetDepthOnlyControl(TRUE,FALSE,GX2_COMPARE_FUNC_LEQUAL);
            GX2SetColorControl(GX2_LOGIC_OP_COPY,1,FALSE,TRUE);
            GX2SetBlendControl(GX2_RENDER_TARGET_0,GX2_BLEND_MODE_CONSTANT_ALPHA,GX2_BLEND_MODE_INV_CONSTANT_ALPHA,
                               GX2_BLEND_COMBINE_MODE_ADD,FALSE,GX2_BLEND_MODE_ONE,
                               GX2_BLEND_MODE_ZERO,GX2_BLEND_COMBINE_MODE_ADD);
            GX2SetBlendConstantColor(0,0,0,.23f*std::min(1.f,speed*3));
            for(float sample:{.018f,.009f}) {
                float zoom=1-sample*speed;
                scenery(glm::scale(glm::mat4(1),V(zoom,zoom,1))*vp,true);
            }
            GX2SetColorControl(GX2_LOGIC_OP_COPY,0,FALSE,TRUE);
            GX2SetDepthOnlyControl(TRUE,TRUE,GX2_COMPARE_FUNC_LESS);
        }
        auto vehicleDraw=[&](const Vehicle& vehicle,const CarAsset& spec,const CarState& state,const CarLighting& lights) {
            const auto body=vp*lights.body;
            drawMesh(vehicle.body,body,race.night?lights.nightBody.vertices.data():nullptr,&state.setup);
            drawMesh(vehicle.lamps,body,lights.lamps.vertices.data(),&state.setup);
            drawMesh(vehicle.reflective,body,lights.finish.vertices.data(),&state.setup);
            for(int i=0;i<4;++i) {
                auto p=spec.hubs[i];
                p.y=spec.groundHeight+spec.wheelRadius+state.wheels[i].groundTravel;
                auto hub=glm::translate(lights.base,p);
                if(i<2) hub=glm::rotate(hub,frontWheelSteering(spec,i,state.steering),up);
                auto wheel=glm::rotate(hub,state.wheels[i].angle,V(0,0,1));
                if(i%2) wheel=glm::rotate(wheel,pi,up);
                drawMesh(vehicle.wheel,vp*wheel);
                if(i%2) hub=glm::scale(hub,V(1,1,-1));
                drawMesh(vehicle.caliper,vp*hub);
            }
        };
        vehicleDraw(v,asset,car,lighting);
        const auto* other=race.local.active?&cars[race.carIndex(race.asset2.model)]:nullptr;
        if(other) vehicleDraw(*other,race.asset2,race.local.players[1],secondLighting);
        GX2SetDepthOnlyControl(TRUE,FALSE,GX2_COMPARE_FUNC_LESS);
        const auto& walker=landscapes.walker;
        atmosphere.draw(vp,vp*lighting.body,v.glass,&lighting.shadow,&car.setup,
                        other?&secondLighting.shadow:(!race.inMenu() && walker.visible ? &walker.shadow : nullptr));
        if(other) {
            GX2SetColorControl(GX2_LOGIC_OP_COPY,1,FALSE,TRUE);
            drawMesh(other->glass,vp*secondLighting.body,nullptr,&race.local.players[1].setup);
            GX2SetColorControl(GX2_LOGIC_OP_COPY,0,FALSE,TRUE);
        }
        if(!race.inMenu()) optics.draw(vp,aspect);
        GX2SetDepthOnlyControl(FALSE,FALSE,GX2_COMPARE_FUNC_ALWAYS);
    }
};
