#pragma once

struct Optics {
    using V=glm::vec3;
    Geometry glows,flare,mist;
    V right,up;
    static void halo(Geometry& g,V center,V x,V y,V color,float intensity,int sides=16)
    {
        auto mid=Atmosphere::vertex(center,color,intensity);
        auto last=Atmosphere::vertex(center+x,color,0);
        for(int i=1;i<=sides;++i) {
            float a=6.2831853f*i/sides;
            auto next=Atmosphere::vertex(center+std::cos(a)*x+std::sin(a)*y,color,0);
            g.vertices.insert(g.vertices.end(),{mid,last,next});
            last=next;
        }
    }

    void bloom(V p,V color,float radius,float power)
    {
        halo(glows,p,right*radius,up*radius,color,.24f*power);
        halo(glows,p,right*(radius*.48f),up*(radius*.35f),color,.47f*power);
        halo(glows,p,right*(radius*1.2f),up*(radius*.055f),color,.33f*power);
    }

    void jet(const Race& race,const glm::mat4& body,V eye)
    {
        const auto& car=race.car;
        if(!isTurbine(race.asset.model,car.setup.engine) || electricOnly(race.asset.model,car)) return;
        float spool=car.turbineSpool,phase=car.turbinePulsePhase;
        float diamonds=(1-car.turbineCoupling)*glm::smoothstep(.52f,.86f,spool);
        float length=car.turbinePlumeLength()*(1+.025f*std::sin(phase*2)+.02f*std::sin(phase*3));
        float radius=.12f+.045f*spool+.095f*diamonds;
        V tint=glm::mix(V(1,.28f,.055f),V(.075f,.32f,1),glm::smoothstep(.05f,.78f,spool));
        for(auto& local:race.asset.gasolineExhaust) {
            auto nozzle=transformExhaust(local,body);
            V axis=nozzle.direction;
            V side=glm::normalize(glm::cross(axis,std::abs(axis.y)<.9f?V(0,1,0):V(1,0,0)));
            V vertical=glm::cross(axis,side);
            // Limit additive overlap when the centered camera looks down the jet.
            float across=glm::length(glm::cross(axis,glm::normalize(eye-nozzle.position)));
            float power=(.43f+1.32f*spool)*(race.night?1.2f:1.f);
            float gain=power*(1+across*length/(2*radius));
            bloom(nozzle.position+axis*.055f,tint,radius*2.4f,power*.5f);
            constexpr int samples=48;
            for(int i=0;i<samples;++i) {
                float t=(i+.5f)/samples;
                V center=nozzle.position+axis*(t*length)+radius*(.09f*t)*
                    (side*std::sin(t*28-phase*2)+vertical*std::cos(t*24-phase));
                float width=radius*glm::mix(.58f,.88f,glm::smoothstep(0.f,.22f,t))*
                            (1-.98f*glm::smoothstep(.18f,1.f,t));
                float fade=1-glm::smoothstep(.53f,1.f,t);
                float alpha=fade*gain*(.9f+.1f*std::sin(t*70-phase*3))/samples;
                halo(glows,center,right*width,up*width,tint,alpha,10);
                float cell=1-std::abs(glm::fract(t*6)*2-1);
                float heat=diamonds*cell*(1-glm::smoothstep(.66f,.98f,t));
                float core=width*(.24f+.44f*heat);
                halo(glows,center,right*core,up*core,V(.44f,.87f,1),alpha*spool*(.35f+4*heat),8);
            }
        }
    }

    // A short tessellated strip follows road camber without a shadow map.
    void spill(const Race& race,const CarLighting& car,V lamp,bool front,float power)
    {
        V color=front ? V(.94f,.9f,.74f) : V(1,.03f,.008f);
        float length=front?24.f:3.3f;
        RasterVertex last[5];
        int rows=front?12:4;
        for(int i=0;i<=rows;++i) {
            float t=float(i)/rows;
            float radius=front ? .46f+3.25f*t : .37f+1.1f*t;
            float strength=power*std::min(1.f,t*6)*(1-t)*(front ? 1.f : 1-t);
            RasterVertex row[5];
            for(int j=0;j<5;++j) {
                float s=(j-2)*.5f;
                V p=car.base*glm::vec4(lamp.x+(front?1:-1)*length*t,race.asset.groundHeight,lamp.z+s*radius,1);
                float a=strength*(1-s*s);
                if(race.terrain) p.y=race.terrain->surface(p).height;
                else if(race.course()==Course::MmorpZone) {
                    auto hit=zoneSurface(p);
                    if(!hit.supported) a=0;
                    else p.y=hit.height;
                }
                p.y+=.065f;
                row[j]=Atmosphere::vertex(p,color,a);
                if(i && j) Atmosphere::strip(glows,last[j-1],last[j],row[j],row[j-1]);
            }
            std::copy_n(row,5,last);
        }
    }

    static float sunVisibility(const Race& race,V eye,V sun)
    {
        if(race.course()==Course::DustlineOval) {
            float t=(lapGates(Course::DustlineOval).front().center.x-eye.x)/sun.x;
            V hit=eye+t*sun;
            if(t>0 && std::abs(hit.z)<7.3f && hit.y>4.4f && hit.y<6.f) return 0;
            // Approximate the sandstone bands by their summit and base radii.
            for(int i=0;i<71;++i) {
                float a=6.2831853f*i/71;
                V center=V(std::cos(a),0,std::sin(a))*float(138+i*23%67)+V(0,0,ovalTurnRadius);
                float distance=glm::dot(center-eye,sun)/(1-sun.y*sun.y);
                if(distance<0) continue;
                V p=eye+distance*sun;
                float h=13+i*17%34,r=13+i*7%19;
                if(p.y<h && std::hypot(p.x-center.x,p.z-center.z)<r*(p.y>.48f*h?.72f:1.08f)) return 0;
            }
        }
        if(race.terrain) {
            for(float d=4;d<120;d*=1.4f) {
                V p=eye+d*sun;
                if(race.terrain->surface(p).height>p.y) return 0;
            }
        }
        return race.course()==Course::DerelictCamp?.25f:1.f;
    }

    void update(const Race& race,const CarLighting& car,const Landscapes& maps,V eye,const glm::mat4& view,float fov)
    {
        for(auto g:{&glows,&flare,&mist}) g->vertices.clear();
        auto axes=glm::transpose(glm::mat3(view));
        right=axes[0]; up=axes[1];
        V dir=-axes[2];
        jet(race,car.body,eye);
        auto& asset=cars[race.index];
        for(int i=0;i<4;++i) {
            bool front=i<2;
            float intensity=front ? (race.night?1.f:.34f) :
                (race.night?.48f:0.f)+(race.car.brakeLights?1.04f:0.f);
            if(!intensity) continue;
            V p=car.body*glm::vec4(asset.centers[i],1);
            float facing=glm::dot(glm::normalize(eye-p),V(car.body[0]))*(front?1:-1);
            if(facing>0) bloom(p,front?V(1,.95f,.83f):V(1,.035f,.008f),.51f,intensity*facing);
            if(!race.car.grounded || (front && !race.night)) continue;
            spill(race,car,asset.centers[i],front,front?.46f:.28f*intensity);
        }
        if(race.course()==Course::MmorpZone) {
            for(size_t i=0;i<maps.beacons.size();++i) {
                V p=maps.beacons[i];
                float d=glm::distance(p,eye);
                if(d<90 && glm::dot(dir,p-eye)>0)
                    bloom(p,i%2?V(1,.09f,.42f):V(.05f,.92f,1),2.25f,
                          (1-d/90)*(.93f+.24f*std::sin(race.seconds*1.45f-i*.5f)));
            }
            // World-space banks give parallax to the baked cloud volume.
            for(int i=0;i<48;++i) {
                float t=race.seconds*.065f+i;
                V p{float(i*79%390-155)+7*std::sin(t),float(i*13%32-14),float(i*97%270-45)+6*std::cos(t)};
                float depth=glm::dot(dir,p-eye);
                if(depth<6 || depth>195) continue;
                V rgb=i%3==0 ? V(.26f,.73f,.71f) : V(.54f,.31f,.86f);
                halo(mist,p,right*46.f,up*(9.f+3*std::cos(t)),rgb,
                     .26f*glm::smoothstep(6.f,30.f,depth)*(1-glm::smoothstep(130.f,195.f,depth)));
            }
        } else {
            if(race.night && race.terrain) for(auto& entry:maps.tiles) {
                V origin=race.terrain->localOrigin(entry.second.origin);
                for(V local:entry.second.lamps) {
                    V p=origin+local;
                    float d=glm::distance(eye,p);
                    if(d<120 && glm::dot(dir,p-eye)>0)
                        bloom(p,V(1,.79f,.44f),2.35f,1-d/120);
                }
            }
            V sun=CarLighting::lightDirection(race);
            V p=eye+sun*365.f;
            float front=glm::dot(sun,dir);
            if(front>.42f) {
                V color=race.night ? V(.69f,.82f,1) : V(1,.8f,.5f);
                float r=race.night?5.4f:6.f;
                halo(glows,p,right*r,up*r,color,4.f,32);
                bloom(p,color,56.f,race.night?.48f:1.18f);
                if(!race.night && front>.76f) {
                    float scale=1/(front*std::tan(glm::radians(fov*.5f)));
                    V ndc{glm::dot(sun,right)*scale,glm::dot(sun,up)*scale,0};
                    float visibility=1-glm::smoothstep(.81f,1.06f,std::max(std::abs(ndc.y),std::abs(ndc.x)*.57f));
                    if(visibility>0) visibility*=sunVisibility(race,eye,sun);
                    auto ghost=[&](float offset,float radius,V tint,float intensity) {
                        halo(flare,ndc*offset,V(radius,0,0),V(0,radius,0),tint,intensity*visibility,8);
                    };
                    ghost(1,.87f,color,.16f);
                    ghost(.52f,.064f,V(.3f,.68f,1),.13f);
                    ghost(-.27f,.12f,V(.37f,.93f,.82f),.11f);
                    ghost(-.72f,.22f,V(1,.43f,.18f),.09f);
                    ghost(-1.05f,.046f,color,.24f);
                }
            }
        }
        for(auto g:{&glows,&flare,&mist}) g->upload();
    }

    void draw(const glm::mat4& vp,float aspect) const
    {
        GX2SetColorControl(GX2_LOGIC_OP_COPY,1,FALSE,TRUE);
        // Atmosphere leaves standard alpha blending active.
        mist.draw(vp);
        GX2SetBlendControl(GX2_RENDER_TARGET_0,GX2_BLEND_MODE_SRC_ALPHA,GX2_BLEND_MODE_ONE,
                           GX2_BLEND_COMBINE_MODE_ADD,FALSE,GX2_BLEND_MODE_ONE,
                           GX2_BLEND_MODE_ZERO,GX2_BLEND_COMBINE_MODE_ADD);
        glows.draw(vp);
        GX2SetDepthOnlyControl(FALSE,FALSE,GX2_COMPARE_FUNC_ALWAYS);
        flare.draw(glm::scale(glm::mat4(1),V(1/aspect,1,1)));
        GX2SetColorControl(GX2_LOGIC_OP_COPY,0,FALSE,TRUE);
    }
};
