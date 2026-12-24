#pragma once

// Evaluate the WebGL environment approximation once per shared vertex. The
// stock GX2 shader interpolates the resulting opaque colours on both screens.
struct CarLighting {
    using V=glm::vec3;
    using P=glm::vec2;
    Geometry finish,shadow,lamps;
    Geometry nightBody;
    int tinted=-1;
    int lampState=-1;

    void updateLamps(const Race& race,int index,const CarState& vehicle)
    {
        auto range=cars[index].lamps;
        int state=index*4+2*race.night+vehicle.brakeLights;
        if(state==lampState) return;
        lampState=state;
        if(race.night && tinted!=index) {
            tinted=index;
            auto bodyRange=cars[tinted].body;
            nightBody.vertices.resize(bodyRange.vertices);
            std::memcpy(nightBody.vertices.data(),racingMeshes+bodyRange.offset,bodyRange.vertices*sizeof(RasterVertex));
            for(auto& v:nightBody.vertices) {
                v.r*=.46f; v.g*=.55f; v.b*=.69f;
            }
            nightBody.upload();
        }
        lamps.vertices.resize(range.vertices);
        if(!range.vertices) return;
        std::memcpy(lamps.vertices.data(),racingMeshes+range.offset,range.vertices*sizeof(RasterVertex));
        for(auto& v:lamps.vertices) {
            V rgb(v.r,v.g,v.b);
            switch(LightControl(int(v.a))) {
            case LightControl::Headlamp: rgb=race.night?V(1,.99f,.95f):V(1,.96f,.88f); break;
            case LightControl::Night: if(race.night) rgb=V(.96f,.055f,.025f); break;
            case LightControl::Brake: if(vehicle.brakeLights) rgb=V(1,.28f,.12f); break;
            default: break;
            }
            v.r=rgb.r; v.g=rgb.g; v.b=rgb.b; v.a=1;
        }
        lamps.upload();
    }
    glm::mat4 base{1},body{1};
    std::vector<P> points,hull;

    static V sky(V reflected)
    {
        static constexpr unsigned char pixels[][3]={
#include "sky.inc"
        };
        auto sample=[](int i) {
            return V(pixels[i][0],pixels[i][1],pixels[i][2])*(1.f/255.f);
        };
        auto uv=P(63.5f)+P(reflected.x,reflected.z)*(63.5f/(1.f+reflected.y));
        int x=std::clamp(int(uv.x),0,126), y=std::clamp(int(uv.y),0,126);
        int k=x+128*y;
        return glm::mix(glm::mix(sample(k),sample(k+1),uv.x-x),
                        glm::mix(sample(k+128),sample(k+129),uv.x-x),uv.y-y);
    }

    static V environment(Course course,V ray,V position)
    {
        if(ray.y>=0.f) return sky(ray);
        V ground{.28f,.32f,.37f};
        float t=std::max(position.y,0.f)/std::max(.02f,-ray.y);
        P hit{position.x+t*ray.x,position.z+t*ray.z};
        if(course==Course::DustlineOval) {
            float dx=std::max(0.f,std::abs(hit.x)-ovalStraightHalfLength);
            float edge=std::abs(glm::length(P(dx,hit.y-ovalTurnRadius))-ovalTurnRadius);
            ground=glm::mix(ground,V(.8f,.57f,.34f),glm::smoothstep(ovalRoadHalfWidth-.3f,ovalRoadHalfWidth+.3f,edge));
        } else if(course==Course::DerelictCamp) {
            ground={.27f,.38f,.26f};
        } else if(course==Course::TestGrid) {
            auto grid=glm::abs(glm::fract(hit/5.f+.5f)-.5f);
            ground+=V(.27f)*(1-glm::smoothstep(.005f,.04f,std::min(grid.x,grid.y)))*(1-glm::smoothstep(3.f,12.f,t));
        } else if(course==Course::MmorpZone) {
            ground={.28f,.24f,.46f};
        }
        return glm::mix(V(.76f,.83f,.86f),ground,glm::smoothstep(0.f,.17f,-ray.y));
    }

    void reflectCar(const Race& race,int index,const CarState& state,const glm::mat4& bodyMatrix,V eye,V sun)
    {
        auto& car=cars[index];
        auto& range=car.reflective;
        const auto* src=racingMeshes+range.offset;
        auto rotation=glm::mat3(bodyMatrix);
        V localEye=glm::transpose(rotation)*(eye-V(bodyMatrix[3]));
        auto rgb=state.setup.paint;
        V basePaint=rgb.r<0 ? car.paint : V(rgb)/255.f;
        V paint=race.night ? basePaint*V(.53f,.61f,.78f) : basePaint;
        finish.vertices.resize(range.vertices);
        for(unsigned i=0;i<range.vertices;++i) {
            RasterVertex v;
            std::memcpy(&v,src+i*sizeof(v),sizeof(v));
            V p{v.x,v.y,v.z},n{v.r,v.g,v.b};
            V view=glm::normalize(localEye-p);
            V reflected=rotation*glm::reflect(-view,n);
            float f=1.f-std::min(1.f,std::abs(glm::dot(n,view)));
            float fresnel=f*f*f*f*f;
            V env=environment(race.course(),reflected,rotation*p+V(bodyMatrix[3]));
            if(race.course()==Course::MmorpZone) {
                float t=glm::smoothstep(-.65f,.85f,reflected.x+.4f*reflected.z);
                env=env*glm::mix(V(.72f,.36f,.87f),V(.28f,1,.84f),t);
            } else if(race.night) env*=V(.225f,.32f,.48f);
            float highlight=std::max(0.f,glm::dot(reflected,sun));
            for(int j=0;j<6;++j) highlight*=highlight;
            if(race.night) highlight*=.36f;
            env+=V(1.f,.88f,.73f)*highlight;
            V color;
            if(v.a>.5f) {
                // Opaque cabin glass with a dark tint and bright grazing reflections.
                color=glm::mix(V(.025f,.055f,.085f),env,.42f+.55f*fresnel);
            } else {
                float diffuse=.52f+.48f*std::max(0.f,glm::dot(rotation*n,sun));
                color=glm::mix(paint*diffuse,env,.17f+.65f*fresnel)+V(.44f,.39f,.32f)*highlight;
            }
            finish.vertices[i]={p.x,p.y,p.z,1,color.r,color.g,color.b,1};
        }
        finish.upload();
    }

    // Form a convex silhouette in the car's ground plane. The two projections
    // make a short contact shadow and a softer cast shadow pointing away from the sun.
    void project(const Race& race,int index,const CarState& car,const CarAsset& asset,V sun,float opacity,float softness)
    {
        auto frame=glm::mat3(base);
        auto localSun=glm::transpose(frame)*sun;
        P slope=P(localSun.x,localSun.z)/std::max(localSun.y,.64f);
        points.clear();
        auto add=[&](V p) {
            points.push_back(P(p.x,p.z)-slope*std::max(0.f,p.y-asset.groundHeight));
        };
        auto relative=glm::inverse(base)*body;
        for(auto p:cars[index].outline) add(V(relative*glm::vec4(p,1)));
        for(int i=0;i<4;++i) {
            V hub=asset.hubs[i];
            hub.y=asset.groundHeight+asset.wheelRadius+car.wheels[i].groundTravel;
            float steer=i<2 ? frontWheelSteering(asset,i,car.steering) : 0.f;
            V front=forward(steer),side=glm::cross(front,V(0,1,0));
            for(int k=0;k<8;++k) {
                float a=k*.78539816f;
                V rim=hub+asset.wheelRadius*(front*std::cos(a)+V(0,std::sin(a),0));
                add(rim+asset.wheelHalfWidth*side);
                add(rim-asset.wheelHalfWidth*side);
            }
        }
        std::sort(points.begin(),points.end(),[](P a,P b){return a.x==b.x ? a.y<b.y : a.x<b.x;});
        hull.clear();
        auto append=[&](P p,size_t first) {
            while(hull.size()>=first+2) {
                P a=hull.back()-hull[hull.size()-2],b=p-hull.back();
                if(a.x*b.y>a.y*b.x) break;
                hull.pop_back();
            }
            hull.push_back(p);
        };
        for(P p:points) append(p,0);
        auto split=hull.size()-1;
        for(auto it=points.rbegin()+1;it!=points.rend();++it) append(*it,split);
        if(hull.size()<4) return;
        P center{0};
        for(size_t i=1;i<hull.size();++i) center+=hull[i];
        center/=float(hull.size()-1);
        auto vertex=[&](P p,float alpha) {
            V world=car.position+frame*V(p.x,0,p.y);
            if(race.terrain) world.y=race.terrain->surface(world).height;
            if(race.course()==Course::MmorpZone) {
                auto surface=zoneSurface(world);
                if(surface.supported) world.y=surface.height;
                else alpha=0;
            }
            world.y+=.052f;
            return RasterVertex{world.x,world.y,world.z,1,.035f,.043f,.07f,alpha};
        };
        auto core=vertex(center,opacity);
        RasterVertex inner{},outer{};
        for(size_t i=0;i<hull.size();++i) {
            P p=hull[i],delta=glm::normalize(p-center)*softness;
            auto a=vertex(p-delta,opacity),b=vertex(p+delta,0);
            if(i) shadow.vertices.insert(shadow.vertices.end(),{core,inner,a,inner,outer,b,inner,b,a});
            inner=a;
            outer=b;
        }
    }

    static V lightDirection(const Race& race)
    {
        if(race.course()==Course::MmorpZone) return glm::normalize(V(1,.32f,.53f));
        if(race.night) return glm::normalize(V(.91f,.30f,.22f));
        return glm::normalize(race.course()==Course::DerelictCamp ? V(.83f,.40f,.27f) : V(.981f,.235f,.15f));
    }

    void update(const Race& race,V eye,bool second=false)
    {
        const auto& asset=second?race.asset2:race.asset;
        const auto& car=second?race.local.players[1]:race.car;
        const int index=second?race.carIndex(asset.model):race.index;
        bool sloped=race.terrain.has_value() || race.course()==Course::MmorpZone;
        base=vehicleTransform(asset,car,sloped);
        if(!sloped) base=glm::translate(base,V(0,-asset.groundHeight,0));
        body=bodyTransform(asset,car,base);
        updateLamps(race,index,car);
        auto sun=lightDirection(race);
        reflectCar(race,index,car,body,eye,sun);
        shadow.vertices.clear();
        if(car.grounded) {
            project(race,index,car,asset,sun,.46f,.12f);
            project(race,index,car,asset,glm::mat3(base)[1],.43f,.19f);
            shadow.upload();
        }
    }
};
