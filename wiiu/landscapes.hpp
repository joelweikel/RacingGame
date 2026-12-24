#pragma once
#include <map>
#include <cmath>
#include "../src/track_posters.hpp"

struct Landscapes {
    using V=glm::vec3;
    std::array<Geometry,6> dragMeshes;

    struct Print { float aspect; MeshRange mesh; };
    static constexpr Print prints[]={
#include "posters.inc"
    };
    static_assert(std::size(prints)==dragway::posters.size());
    bool sharedStrip=false;
    void buildDrag()
    {
        auto& road=dragMeshes[0];
        auto strip=[&](float lo,float hi,float y,unsigned color,float x=-45,float end=820) {
            road.quad({x,y,lo},{x,y,hi},{end,y,hi},{end,y,lo},color);
        };
        strip(-800,800,-.04f,0xc98255,-600,1500);
        strip(-9.6f,9.6f,0,0x363941);
        for(float s:{-1.f,1.f}) {
            strip(s*7.8f,s*8.f,.012f,0xfff3dc);
            strip(s*8.f,s*9.3f,.012f,dragway::orange);
            if(!sharedStrip) strip(s*.12f,s*.24f,.012f,0xffc039);
            for(float tire:{3.2f,4.8f})strip(s*(tire-.25f),s*(tire+.25f),.01f,0x24252b,-45,100);
        }
        strip(-8,8,.024f,dragway::cream,-.12f,.12f);
        for(int i=-24;i<24;++i) for(int j=-2;j<2;++j)
            strip(i*.34f,(i+1)*.34f,.03f,(i+j)%2?dragway::cream:dragway::ink,
                  dragFinish+j*.34f,dragFinish+(j+1)*.34f);
        dragway::build([&](V a,V b,V c,V d,unsigned rgb,int group) {
            auto n=glm::normalize(glm::cross(b-a,c-a));
            const float light=.64f+.36f*std::abs(glm::dot(n,V(-.55f,.70f,-.45f)));
            dragMeshes[group].quad(a,b,c,d,rgb,group?1.f:light*(night?.46f:1.f));
        },sharedStrip);
        std::array<float,dragway::posters.size()> aspects{};
        for(unsigned i=0;i<aspects.size();++i) aspects[i]=prints[i].aspect;
        dragway::frames(road,aspects);
        for(auto& mesh:dragMeshes)mesh.upload();
    }
    static V zoneFog(V rgb,V delta,float height)
    {
        float d2=glm::dot(delta,delta);
        float layer=std::min(1.f,std::abs(height-6.f)*.047f);
        float amount=d2/(d2+10000.f-7200.f*layer);
        V haze=glm::mix(V(.36f,.19f,.57f),V(.19f,.55f,.54f),
                        glm::smoothstep(-95.f,110.f,delta.x+.42f*delta.z));
        return glm::mix(rgb,haze,amount);
    }
    static float campHaze(V delta)
    {
        float d2=glm::dot(delta,delta);
        float low=std::clamp(.84f-delta.y*.018f,.36f,1.f);
        return d2/(d2+glm::mix(4800.f,1350.f,low));
    }
    static V campMist(bool night)
    {
        return night ? V(.115f,.18f,.255f) : V(.74f,.83f,.85f);
    }

    struct Walker {
        static constexpr MeshRange poses[]={
#include "slim.inc"
        };
        static_assert(std::size(poses)==slimWalkFrameCount);
        Geometry skin,shadow;
        glm::mat4 model{1};
        bool visible=false;

        void update(const Race& race,V eye)
        {
            visible=false;
            if(race.course()!=Course::DerelictCamp || !race.terrain) return;
            const auto slim=race.terrain->slimEncounter(race.car.position,race.campSeconds);
            if(!slim) return;
            visible=true;
            V side=glm::cross(slim->up,slim->forward);
            model=glm::mat4(glm::mat3(side,slim->up,slim->forward));
            model[3]=glm::vec4(slim->position,1);
            auto frame=size_t(slim->walkSeconds*slimWalkFrameRate)%slimWalkFrameCount;
            auto pose=poses[frame];
            V delta=slim->position+slim->up-eye;
            float haze=campHaze(delta);
            V light=race.night ? V(.46f,.60f,.79f) : V(1);
            V mist=campMist(race.night);
            skin.vertices.resize(pose.vertices);
            std::memcpy(skin.vertices.data(),racingMeshes+pose.offset,pose.vertices*sizeof(RasterVertex));
            for(auto& v:skin.vertices) {
                V rgb=glm::mix(V(v.r,v.g,v.b)*light,mist,haze);
                v.r=rgb.r; v.g=rgb.g; v.b=rgb.b;
            }
            skin.upload();

            shadow.vertices.clear();
            auto ground=[&](V p,float a) {
                float y=race.terrain->surface(p).height+.045f;
                return RasterVertex{p.x,y,p.z,1,.015f,.025f,.045f,a};
            };
            auto center=ground(slim->position,.58f*(1-haze));
            auto rim=[&](int i) {
                float a=i*6.2831853f/16;
                return ground(slim->position+side*(1.25f*std::cos(a))+slim->forward*(1.85f*std::sin(a)),0);
            };
            auto prev=rim(0);
            for(int i=1;i<=16;++i) {
                auto next=rim(i);
                shadow.vertices.insert(shadow.vertices.end(),{center,prev,next});
                prev=next;
            }
            shadow.upload();
        }
    } walker;

    struct Tile {
        glm::dvec2 origin;
        Geometry geometry;
        std::vector<V> lamps;
        size_t roadStart=0,roadEnd=0;
        V low{1.e9f}, high{-1.e9f};

        std::vector<V> daylight;
        V lastFogOrigin{1.e9f};

        void fog(V eye,bool night,bool inZone=false)
        {
            // Interpolate haze across the terrain triangles instead of stacking
            // transparent planes. Cache the original lighting to avoid compounding.
            V motion=eye-lastFogOrigin;
            if(glm::dot(motion,motion)<(inZone?6.25f:2.25f)) return;
            lastFogOrigin=eye;
            if(daylight.empty()) {
                daylight.reserve(geometry.vertices.size());
                for(auto& v:geometry.vertices) daylight.emplace_back(v.r,v.g,v.b);
            }
            V mist=campMist(night);
            for(size_t i=0;i<geometry.vertices.size();++i) {
                auto& v=geometry.vertices[i];
                V delta=V(v.x,v.y,v.z)-eye;
                if(inZone) {
                    V color=zoneFog(daylight[i],delta,v.y);
                    v.r=color.r; v.g=color.g; v.b=color.b;
                    continue;
                }
                V color=glm::mix(daylight[i],mist,campHaze(delta));
                v.r=color.r;
                v.g=color.g;
                v.b=color.b;
            }
            geometry.upload();
        }

        bool visible(const glm::mat4& matrix) const
        {
            // Reject a tile only if all eight corners lie beyond a single clip plane.
            unsigned outside=63;
            for(unsigned i=0;i<8 && outside;++i) {
                auto p=matrix*glm::vec4(i&1?low.x:high.x,i&2?low.y:high.y,i&4?low.z:high.z,1);
                outside &= (p.x < -p.w ? 1u:0u) | (p.x > p.w ? 2u:0u)
                         | (p.y < -p.w ? 4u:0u) | (p.y > p.w ? 8u:0u)
                         | (p.z < -p.w ? 16u:0u) | (p.z > p.w ? 32u:0u);
            }
            return !outside;
        }
    };
    std::map<CampTile,Tile> tiles;
    Course loaded=Course::DustlineOval;
    Geometry grid,nightGrid;
    size_t zonePaint=0;
    Tile zoneTile;
    bool night=false;
    std::vector<V> beacons;
    static constexpr MeshRange characters[]={
#include "zone.inc"
    };
    Geometry figures[3];
    glm::mat4 models[3];
    V previousEye{1.e9f};
    float lastTime=-1;

    void updateZone(V eye,float seconds)
    {
        V movement=eye-previousEye;
        bool refresh=glm::dot(movement,movement)>1 || std::abs(seconds-lastTime)>.18f;
        if(refresh) {previousEye=eye; lastTime=seconds;}
        zoneTile.fog(eye,true,true);
        constexpr V anchors[]={{102,19,-14},{204,31,126},{-104,24,119}};
        constexpr float scales[]={27,25,18};
        for(int i=0;i<3;++i) {
            float t=seconds*(.16f+.035f*i)+i*2.f;
            V drift{8*std::sin(t),4.5f*std::sin(t*1.33f),9*std::cos(t)};
            auto m=glm::translate(glm::mat4(1),anchors[i]+drift);
            m=glm::rotate(m,-1.75f+.54f*std::sin(t*.76f),V(0,1,0));
            models[i]=glm::scale(glm::rotate(m,.28f*std::cos(t),V(0,0,1)),V(scales[i]));
            if(!refresh) continue;
            auto& g=figures[i];
            auto range=characters[i];
            g.vertices.resize(range.vertices);
            std::memcpy(g.vertices.data(),racingMeshes+range.offset,range.vertices*sizeof(RasterVertex));
            for(auto& v:g.vertices) {
                V p=models[i]*glm::vec4(v.x,v.y,v.z,1);
                V rgb=zoneFog(V(v.r,v.g,v.b)*V(.79f,.86f,1.f),p-eye,p.y);
                v.r=rgb.r; v.g=rgb.g; v.b=rgb.b;
            }
            g.upload();
        }
    }

    // Only run when streaming a new tile. Store warm streetlight pools and
    // ground contact darkening in the same vertex stream as the terrain.
    static void bakeTerrain(Geometry& g,const CampChunk& chunk,bool night)
    {
        // A 2 m grid bounds the work even on dense forest tiles.
        constexpr int width=81;
        std::vector<glm::vec2> field(width*width,glm::vec2(0));
        float z0=g.vertices.empty()?0:g.vertices.front().z;
        for(auto& v:g.vertices) z0=std::min(z0,v.z);
        auto cell=[&](float x,float z) {
            return glm::ivec2(glm::round(glm::vec2(x,z-z0)*.5f))+8;
        };
        for(auto& prop:chunk.props) {
            bool lamp=prop.kind==CampProp::Streetlight;
            if(lamp && !night) continue;
            auto p=prop.center;
            if(lamp) p+=V(std::sin(prop.rotation),0,std::cos(prop.rotation))*campStreetlightArm;
            float r=lamp?13.f:std::max(2.5f,prop.size.x*.9f);
            auto at=cell(p.x,p.z);
            int n=int(r*.5f)+1;
            for(int j=std::max(0,at.y-n);j<=std::min(width-1,at.y+n);++j)
                for(int i=std::max(0,at.x-n);i<=std::min(width-1,at.x+n);++i) {
                    float x=(i-8)*2-p.x,z=(j-8)*2+z0-p.z;
                    float w=std::max(0.f,1-(x*x+z*z)/(r*r));
                    auto& sample=field[j*width+i];
                    if(lamp) sample.x+=w*w;
                    else sample.y=std::max(sample.y,w);
                }
        }
        for(auto& v:g.vertices) {
            auto ij=glm::clamp(cell(v.x,v.z),glm::ivec2(0),glm::ivec2(width-1));
            auto light=field[ij.y*width+ij.x];
            V rgb=V(v.r,v.g,v.b)*(1-.37f*light.y);
            if(night) rgb=rgb*V(.23f,.31f,.49f)+light.x*V(.41f,.305f,.16f);
            v.r=rgb.r; v.g=rgb.g; v.b=rgb.b;
        }
    }

    static void mesh(Geometry& g,const MeshPart& part,unsigned rgb)
    {
        V base=V(rgb>>16,(rgb>>8)&255,rgb&255)/255.f;
        for(auto i:part.indices) {
            const auto& v=part.vertices[i];
            V color=base*(.6f+.4f*glm::dot(v.normal,V(-.35f,.85f,.38f)));
            auto p=v.position;
            g.vertices.push_back({p.x,p.y,p.z,1,color.r,color.g,color.b,1});
        }
    }

    static void prop(Geometry& g,const CampPlacement& p)
    {
        auto c=p.center,s=p.size*.5f;
        auto foot=c-V(0,s.y,0);
        if (p.kind==CampProp::Tree) {
            float trunk=s.x*.15f;
            g.box(foot-V(trunk,.25f,trunk),c+V(trunk,0,trunk),0x604438);
            for(int i=0;i<6;++i) {
                auto edge=[&](int j){
                    float a=p.rotation+j*1.047198f;
                    return c+V(std::sin(a)*s.x*.72f,-s.y*.38f,std::cos(a)*s.z*.72f);
                };
                auto tip=c+V(0,s.y,0);
                g.quad(edge(i),edge(i+1),tip,tip,p.treeVariant%2?0x276053:0x437548,.78f+.075f*i);
            }
        } else if (p.kind==CampProp::Streetlight) {
            g.box(foot-V(.08f,0,.08f),c+V(.08f,s.y,.08f),0x495364);
            auto top=c+V(0,s.y,0);
            auto lamp=top+V(std::sin(p.rotation),0,std::cos(p.rotation))*campStreetlightArm;
            g.box(glm::min(top,lamp)-V(.07f),glm::max(top,lamp)+V(.07f),0x596471);
            g.box(lamp-V(.25f,.15f,.4f),lamp+V(.25f,.02f,.4f),0xffe9a7);
        } else {
            unsigned color=p.kind==CampProp::Canvas?0xbd5a37:p.kind==CampProp::Sign?0xfbba45:0x875638;
            g.box(c-s,c+s,color);
            if(p.kind==CampProp::Shelter)
                g.box(c-V(s.x+.02f,s.y,.48f),c+V(s.x+.02f,.7f,.48f),0x372f31);
        }
    }

    static void highway(Geometry& g,const CampChunk& chunk)
    {
        // The desktop shader paints the asphalt over the terrain. Follow its
        // vertex rows so the road stays flush with the physical surface.
        for(int row=0;row<32;++row) {
            auto point=[&](int j,float offset,float lift) {
                float local=4.f*j;
                double x=chunk.origin.x+local;
                double z=autobahnCenter(x)+offset*std::hypot(1.,autobahnSlope(x));
                return V(local,chunk.surfaces[0].vertices[j*33+16].position.y+lift,z-chunk.origin.y);
            };
            auto band=[&](float a,float b,float h,unsigned color) {
                g.quad(point(row,a,h),point(row,b,h),point(row+1,b,h),point(row+1,a,h),color);
            };
            band(-autobahnGuardrailOffset,autobahnGuardrailOffset,.014f,0x424956);
            for(float side:{-1.f,1.f}) {
                float edge=side*(autobahnMedianHalfWidth+2*autobahnLaneWidth);
                band(edge-.09f,edge+.09f,.032f,0xfff6df);
                band(side*.78f,side*.93f,.032f,0xf4c463);
                float mid=side*(autobahnMedianHalfWidth+autobahnLaneWidth);
                if(row%2==0) band(mid-.085f,mid+.085f,.032f,0xfff6df);
            }
        }
        for(auto& part:chunk.structures) mesh(g,part,0xc9ccd0);
    }

    void update(const Race& race,V eye,const glm::mat4& clip)
    {
        if(loaded!=race.course() || night!=race.night || sharedStrip!=race.local.active) {
            sharedStrip=race.local.active;
            night=race.night;
            tiles.clear();
            dragMeshes={};
            loaded=race.course();
            if(loaded==Course::DragStrip) buildDrag();
        }
        walker.update(race,eye);
        if(loaded==Course::MmorpZone) updateZone(eye,race.seconds);
        if(!race.terrain) return;
        auto& terrain=*race.terrain;
        auto center=terrain.tileAt(race.car.position);
        for(auto it=tiles.begin();it!=tiles.end();) {
            if(std::abs(it->first[0]-center[0])>2 || std::abs(it->first[1]-center[1])>1)
                it=tiles.erase(it);
            else ++it;
        }
        for(int x=-2;x<=2;++x) for(int z=-1;z<=1;++z) {
            CampTile key{center[0]+x,center[1]+z};
            auto [it,fresh]=tiles.try_emplace(key);
            if(!fresh) continue;
            auto chunk=terrain.buildChunk(key,key[1]==0 || std::abs(x)<=1 ? 1 : 4);
            auto& tile=it->second;
            tile.origin=chunk.origin;
            auto& g=tile.geometry;
            size_t count=chunk.props.size()*72;
            for(auto& part:chunk.surfaces) count+=part.indices.size();
            for(auto& part:chunk.structures) count+=part.indices.size();
            g.vertices.reserve(count+1400);
            constexpr unsigned colors[]={0x84a45e,0x4b515e,0xb29471,0xffdf86};
            mesh(g,chunk.surfaces[0],colors[0]);
            tile.roadStart=g.vertices.size();
            for(int i=1;i<4;++i) mesh(g,chunk.surfaces[i],colors[i]);
            if(loaded==Course::Autobahn && !key[1]) highway(g,chunk);
            tile.roadEnd=g.vertices.size();
            bakeTerrain(g,chunk,night);
            for(auto& p:chunk.props) if(p.kind==CampProp::Streetlight) {
                tile.lamps.push_back(p.center+V(std::sin(p.rotation)*campStreetlightArm,
                    p.size.y*.5f-.16f,std::cos(p.rotation)*campStreetlightArm));
            }
            size_t start=g.vertices.size();
            for(auto& p:chunk.props) prop(g,p);
            if(night) for(size_t i=start;i<g.vertices.size();++i) {
                auto& v=g.vertices[i];
                if(v.r>.9f && v.g>.82f) continue;
                v.r*=.28f; v.g*=.36f; v.b*=.54f;
            }
            for(auto& v:g.vertices) {
                V p{v.x,v.y,v.z};
                tile.low=glm::min(tile.low,p);
                tile.high=glm::max(tile.high,p);
            }
            g.upload();
        }
        if(loaded==Course::DerelictCamp) {
            for(auto& entry:tiles) {
                auto& tile=entry.second;
                auto origin=terrain.localOrigin(tile.origin);
                if(tile.visible(glm::translate(clip,origin))) tile.fog(eye-origin,night);
            }
        }
    }

    void build()
    {
        grid.quad({-600,0,-600},{600,0,-600},{600,0,600},{-600,0,600},0x586473);
        for(int i=-500;i<=500;i+=5) {
            float a=float(i), b=a+(i%25?.055f:.14f);
            unsigned color=i%100==0?0xffac53:i%25?0x7f909f:0xc8dae4;
            grid.quad({a,.009f,-500},{a,.009f,500},{b,.009f,500},{b,.009f,-500},color);
            grid.quad({-500,.012f,a},{500,.012f,a},{500,.012f,b},{-500,.012f,b},color);
        }
        nightGrid=grid;
        for(auto& v:nightGrid.vertices) {
            float intensity=v.y>0?.78f:.27f;
            v.r*=intensity*.66f; v.g*=intensity*.82f; v.b*=intensity;
        }
        nightGrid.upload();
        grid.upload();
        auto deck=buildZoneRoad();
        auto& zone=zoneTile.geometry;
        zone.vertices.reserve(deck.indices.size()*4);
        // Subdivide across the deck to bake side-light falloff into the road.
        // Keep the original side walls and underside.
        for(size_t j=0;j<deck.indices.size();j+=24) {
            for(size_t k=j+6;k<j+24;++k) {
                auto p=deck.vertices[deck.indices[k]].position;
                zone.vertices.push_back({p.x,p.y,p.z,1,.105f,.082f,.20f,1});
            }
        }
        auto point=[&](size_t row,float t){
            return glm::mix(deck.vertices[row].position,deck.vertices[row+1].position,t)+V(0,.04f,0);
        };
        for(size_t i=8;i<deck.vertices.size();i+=8) {
            auto lit=[&](size_t row,float t) {
                V p=point(row,t)-V(0,.04f,0);
                auto n=deck.vertices[row].normal;
                float facing=std::max(0.f,glm::dot(n,glm::normalize(V(1,.32f,.53f))));
                float distance=float((row/8)%24);
                float beacon=std::max(0.f,1-std::min(distance,24-distance)*.32f);
                float width=1-std::min(t,1-t)*2;
                float spill=width*width*(.15f+.23f*beacon*beacon);
                V tint=t<.5f ? V(.06f,.88f,1) : V(1,.12f,.51f);
                V color=V(.135f,.115f,.227f)+V(.105f,.18f,.18f)*facing+tint*spill;
                return RasterVertex{p.x,p.y,p.z,1,color.r,color.g,color.b,1};
            };
            for(int k=0;k<8;++k) {
                float a=k*.125f,b=a+.125f;
                auto u=lit(i-8,a),v=lit(i-8,b),w=lit(i,b),x=lit(i,a);
                zone.vertices.insert(zone.vertices.end(),{u,v,w,u,w,x});
            }
        }
        zonePaint=zone.vertices.size();
        for(size_t i=8;i<deck.vertices.size();i+=8) {
            auto stripe=[&](float a,float b,unsigned color) {
                zone.quad(point(i-8,a),point(i-8,b),point(i,b),point(i,a),color);
            };
            stripe(.005f,.035f,0x3cefff);
            stripe(.965f,.995f,0xff55ad);
            if(i/8%10<5) stripe(.494f,.506f,0xe3cfff);
            if(i==8) stripe(.035f,.965f,0xffeab4);
            if(i/8%24==0) for(float side:{0.f,1.f}) {
                V p=point(i,side);
                beacons.push_back(p+V(0,1.38f,0));
                zone.box(p-V(.09f,.15f,.09f),p+V(.09f,1.45f,.09f),side?0xff55ad:0x3cefff);
            }
        }
        zone.upload();
    }

    void draw(const Race& race,const glm::mat4& vp,bool blur=false) const
    {
        if(race.terrain) {
            for(auto& entry:tiles) {
                auto& tile=entry.second;
                auto m=glm::translate(vp,race.terrain->localOrigin(tile.origin));
                if(!tile.visible(m)) continue;
                if(blur) tile.geometry.drawRange(m,tile.roadStart,tile.roadEnd);
                else tile.geometry.draw(m);
            }
            if(!blur && walker.visible)
                drawMesh(Walker::poses[0],vp*walker.model,walker.skin.vertices.data());
        } else if(race.course()==Course::DragStrip) {
            if(blur)return;
            // The GX2 car transform already brings the wheel contact patches to Y=0.
            dragMeshes[0].draw(vp);
            dragway::boards([&](unsigned index,const glm::mat4& pose) {
                const auto clip=vp*(pose[3]+pose[1]*3.f);
                if(clip.w>0 && std::abs(clip.x)<clip.w+10.f)
                    drawMesh(prints[index].mesh,vp*pose);
            });
            if(race.dragSignal())dragMeshes[race.dragSignal()].draw(vp);
        } else if(race.course()==Course::TestGrid) {
            const auto& surface=race.night?nightGrid:grid;
            if(race.local.active) {
                const V center=(race.local.players[0].position+race.local.players[1].position)*.5f;
                const V offset(std::round(center.x/100.f)*100.f,0.f,std::round(center.z/100.f)*100.f);
                surface.draw(glm::translate(vp,offset));
            } else surface.draw(vp);
        }
        else if(race.course()==Course::MmorpZone) {
            if(blur) {
                zoneTile.geometry.drawRange(vp,zonePaint,zoneTile.geometry.vertices.size());
                return;
            }
            zoneTile.geometry.draw(vp);
            for(int i=0;i<3;++i)
                drawMesh(characters[i],vp*models[i],figures[i].vertices.data());
        }
    }
};
