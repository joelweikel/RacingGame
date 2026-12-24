#pragma once

// Dynamic geometry is generated once per simulation frame and reused by both displays.
struct Atmosphere {
    using V=glm::vec3;
    using Kind=TireSimulation::ParticleKind;
    using Puff=TireSimulation::Smoke;
    Geometry tracks, distant, nearby;
    std::vector<const Puff*> sorted;

    static RasterVertex vertex(V p,V color,float alpha)
    {
        return {p.x,p.y,p.z,1,color.r,color.g,color.b,alpha};
    }

    static void strip(Geometry& batch,RasterVertex a,RasterVertex b,RasterVertex c,RasterVertex d)
    {
        batch.vertices.insert(batch.vertices.end(),{a,b,c,a,c,d});
    }

    void skidMarks(const Race& race)
    {
        auto& marks=race.effects.marks();
        // Lift above the Wii U road stripes. Flat-map physics uses the GLB ground
        // height, whereas the GX2 renderer puts the road at world Y = 0.
        const bool flat=!race.terrain && race.course()!=Course::MmorpZone;
        V lift{0,flat ? .022f-race.asset.groundHeight : .025f,0};
        constexpr V rubber{.04f,.045f,.06f};
        int fade=std::max(0,static_cast<int>(marks.size())-1440);
        int index=0;
        for(auto& mark:marks) {
            float opacity=1.f-std::max(0,fade-index++)/96.f;
            V a=mark.start+lift,b=mark.end+lift;
            if(glm::dot(a-race.car.position,a-race.car.position)>120.f*120.f) continue;
            strip(tracks,vertex(a-mark.startSide,rubber,mark.startOpacity*opacity),
                         vertex(a+mark.startSide,rubber,mark.startOpacity*opacity),
                         vertex(b+mark.endSide,rubber,mark.endOpacity*opacity),
                         vertex(b-mark.endSide,rubber,mark.endOpacity*opacity));
        }
    }

    void smoke(const Race& race,const glm::mat4& view)
    {
        V right{view[0][0],view[1][0],view[2][0]};
        V up{view[0][1],view[1][1],view[2][1]};
        V back{view[0][2],view[1][2],view[2][2]};
        V lift{0,!race.terrain && race.course()!=Course::MmorpZone ? -race.asset.groundHeight : 0.f,0};
        sorted.clear();
        for(auto& puff:race.effects.particles()) {
            if(puff.kind==Kind::JetVapor || puff.kind==Kind::TireSmoke || puff.kind==Kind::DirtDust ||
               puff.kind==Kind::GravelDust || puff.kind==Kind::SandDust)
                sorted.push_back(&puff);
        }
        std::sort(sorted.begin(),sorted.end(),[&](auto a,auto b){
            return glm::dot(a->position,back)<glm::dot(b->position,back);
        });
        for(auto* p:sorted) {
            V center=p->position+lift;
            float age=p->time/p->lifetime;
            bool vapor=p->kind==Kind::JetVapor;
            float radius=p->radius+age*(vapor?.63f:1.24f);
            float alpha=p->strength*(1-age)*(1-age)*std::min(1.f,p->time*18.f);
            V tint{.87f,.9f,.94f};
            if(vapor) {tint={.56f,.69f,.9f}; alpha*=.48f;}
            if(p->kind==Kind::SandDust) tint={.98f,.73f,.47f};
            if(p->kind==Kind::DirtDust) tint={.72f,.58f,.42f};
            if(p->kind==Kind::GravelDust) tint={.73f,.69f,.61f};
            auto& batch=glm::dot(center-race.car.position,back)<0 ? distant : nearby;
            auto core=vertex(center,tint,alpha);
            // Feather each camera-facing puff out to zero at its irregular rim.
            auto rim=[&](int i){
                float a=p->angle+age*.7f+i*.62831853f;
                float size=radius*(i%2?.9f:1.08f);
                return vertex(center+size*(right*std::cos(a)+up*std::sin(a)),tint,0);
            };
            auto last=rim(0);
            for(int i=1;i<=10;++i) {
                auto next=rim(i);
                batch.vertices.insert(batch.vertices.end(),{core,last,next});
                last=next;
            }
        }
    }

    void update(const Race& race,const glm::mat4& view)
    {
        for(auto g:{&tracks,&distant,&nearby}) g->vertices.clear();
        skidMarks(race);
        smoke(race,view);
        for(auto g:{&tracks,&distant,&nearby}) g->upload();
    }

    void draw(const glm::mat4& vp,const glm::mat4& body,const MeshRange& glass,const Geometry* shadow=nullptr,const CarSetup* setup=nullptr,
              const Geometry* campShadow=nullptr) const
    {
        GX2SetColorControl(GX2_LOGIC_OP_COPY,1,FALSE,TRUE);
        GX2SetBlendControl(GX2_RENDER_TARGET_0,GX2_BLEND_MODE_SRC_ALPHA,GX2_BLEND_MODE_INV_SRC_ALPHA,
                           GX2_BLEND_COMBINE_MODE_ADD,TRUE,GX2_BLEND_MODE_ONE,
                           GX2_BLEND_MODE_INV_SRC_ALPHA,GX2_BLEND_COMBINE_MODE_ADD);
        tracks.draw(vp);
        if(shadow) shadow->draw(vp);
        if(campShadow) campShadow->draw(vp);
        distant.draw(vp);
        drawMesh(glass,body,nullptr,setup);
        nearby.draw(vp);
        GX2SetColorControl(GX2_LOGIC_OP_COPY,0,FALSE,TRUE);
    }
};
