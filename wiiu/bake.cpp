#include "car.hpp"
#include "track_posters.hpp"
#include <algorithm>
#include <cstdio>
#include <cmath>

#include <fstream>
#include <cstring>
#include <map>
#include <set>

// Store GX2 vertex streams and indices in native PowerPC byte order.
enum class Layer { Solid, Body, Glass, Reflective, Lamp };

// Bake the WebGL sky's three noise octaves into a stereographic hemisphere.
// The Wii U samples this table using the reflected view vector.
static float skyNoise(glm::vec2 p)
{
    auto hash=[](glm::vec2 cell) {
        return glm::fract(std::sin(glm::dot(cell,glm::vec2(127.1f,311.7f)))*43758.5453f);
    };
    auto cell=glm::floor(p),f=glm::fract(p);
    auto blend=f*f*(3.f-2.f*f);
    return glm::mix(glm::mix(hash(cell),hash(cell+glm::vec2(1,0)),blend.x),
                    glm::mix(hash(cell+glm::vec2(0,1)),hash(cell+glm::vec2(1)),blend.x),blend.y);
}

namespace skyBake { glm::vec3 regular(glm::vec3 ray,bool night); }

void bakeSky()
{
    std::ofstream file("build/wiiu/sky.inc");
    file.exceptions(std::ios::badbit | std::ios::failbit);
    for(int y=0;y<128;++y) for(int x=0;x<128;++x) {
        glm::vec2 q=glm::vec2(x,y)/63.5f-1.f;
        float d=glm::dot(q,q);
        float height=std::max(0.f,(1.f-d)/(1.f+d));
        auto sky=skyBake::regular({2*q.x/(1+d),height,2*q.y/(1+d)},false);
        file<<"{"<<int(255*sky.r)<<","<<int(255*sky.g)<<","<<int(255*sky.b)<<"},\n";
    }
}


struct MeshWriter {
    std::ofstream file{"build/wiiu/meshes.bin",std::ios::binary};
    std::vector<float> vertices;
    std::vector<uint32_t> indices;
    std::vector<glm::vec3> silhouette;
    std::array<unsigned,int(CarPart::Diesel)+1> ends{};

    // Retain support points from the whole body, including its glazing.
    void outline()
    {
        std::set<std::array<float,3>> points;
        for(int i=0;i<32;++i) {
            float angle=i*6.2831853f/32;
            for(int j=-4;j<=6;++j) {
                glm::vec3 axis{std::cos(angle),j*.35f,std::sin(angle)};
                auto p=*std::max_element(silhouette.begin(),silhouette.end(),[&](auto a,auto b){
                    return glm::dot(a,axis)<glm::dot(b,axis);
                });
                points.insert({p.x,p.y,p.z});
            }
        }
        printf(",{");
        for(auto p:points) printf("{%.6ff,%.6ff,%.6ff},",p[0],p[1],p[2]);
        printf("}");
        silhouette.clear();
    }

    void add(const std::vector<MeshPart>& parts, glm::mat4 transform, glm::vec3 paint, Layer layer=Layer::Solid)
    {
        // Keep the vertex stream shared. Each optional component gets its
        // own contiguous index interval so toggles need no mesh rebuild.
        for(unsigned group=0;group<(layer==Layer::Solid?1u:ends.size());++group) {
            addGroup(parts,transform,paint,layer,CarPart(group));
            if(layer!=Layer::Solid) ends[group]=unsigned(indices.size());
        }
    }

    void addGroup(const std::vector<MeshPart>& parts,glm::mat4 transform,glm::vec3 paint,Layer layer,CarPart group)
    {
        for (auto& part : parts) {
            if(layer==Layer::Solid ? !CarSetup{}.shows(part.carPart) : part.carPart!=group) continue;
            const auto& surface=part.surface;
            Layer material=surface.lightControl!=LightControl::Always ? Layer::Lamp :
                           surface.window || surface.paint ? Layer::Reflective :
                           surface.thinLens || surface.opacity<.999f ? Layer::Glass : Layer::Body;
            if (layer!=Layer::Solid && material!=layer) continue;
            for (int side=0; side<=int(part.mirrorAcrossBody); ++side) {
                auto matrix=transform;
                if (side) matrix[2] *= -1.f;
                auto normal=glm::transpose(glm::inverse(glm::mat3(matrix)));
                std::map<std::array<float,8>,uint32_t> unique;
                std::vector<uint32_t> remap;
                remap.reserve(part.vertices.size());
                for (auto& v : part.vertices) {
                    auto p=matrix*glm::vec4(v.position,1);
                    if(layer!=Layer::Solid && CarSetup{}.shows(group)) silhouette.emplace_back(p);
                    auto n=glm::normalize(normal*v.normal);
                    if(layer==Layer::Reflective) {
                        // The dynamic stream uses the colour slots for normals and material ID.
                        std::array<float,8> key{p.x,p.y,p.z,1.f,n.x,n.y,n.z,surface.window?1.f:0.f};
                        auto [it,fresh]=unique.emplace(key,uint32_t(vertices.size()/8));
                        if(fresh) vertices.insert(vertices.end(),key.begin(),key.end());
                        remap.push_back(it->second);
                        continue;
                    }
                    remap.push_back(uint32_t(vertices.size()/8));
                    auto rgb=surface.paint ? paint : glm::sqrt(glm::max(surface.color,glm::vec3(0)));
                    float alpha=1.f;
                    if (layer==Layer::Glass) {
                        alpha=std::clamp(surface.opacity,.12f,.85f);
                    }
                    float sun=glm::max(0.f,glm::dot(n,glm::vec3(-.42f,.8f,-.42f)));
                    rgb *= .43f+.22f*n.y+.54f*sun;
                    float shine=std::pow(glm::max(0.f,glm::dot(n,glm::vec3(-.77f,.59f,-.24f))),16.f);
                    rgb+=glm::vec3(.85f,.93f,1.f)*shine*(surface.paint?.52f:.22f);
                    if(layer==Layer::Lamp) alpha=float(surface.lightControl);
                    rgb=glm::clamp(rgb+glm::vec3(.035f),0.f,1.f);
                    vertices.insert(vertices.end(),{p.x,p.y,p.z,1.f,rgb.r,rgb.g,rgb.b,alpha});
                }
                for(auto i:part.indices) indices.push_back(remap[i]);
            }
        }
    }

    void word(uint32_t n)
    {
        for(int shift:{24,16,8,0}) file.put(char(n>>shift));
    }

    void finish(FILE* output=stdout, const char* separator=",")
    {
        while (file.tellp()%256) file.put(0);
        fprintf(output,"%s{%u,%u,%u",separator,unsigned(file.tellp()),unsigned(vertices.size()/8),unsigned(indices.size()));
        if(ends.back()) {
            fprintf(output,",{");
            for(auto n:ends) fprintf(output,"%u,",n);
            fprintf(output,"}");
        }
        fprintf(output,"}");
        ends.fill(0);
        for(float f:vertices) {
            uint32_t bits;
            std::memcpy(&bits,&f,4);
            word(bits);
        }
        for(auto i:indices) word(i);
        vertices.clear();
        indices.clear();
    }
};

// GX2 uses vertex colour for track geometry. Bake each print once and
// draw its indexed grid at the corresponding roadside location.
void bakePosters(MeshWriter& mesh)
{
    FILE* out=std::fopen("build/wiiu/posters.inc","w");
    if (!out) throw std::runtime_error("Cannot write poster ranges");
    for (auto name : dragway::posters) {
        const auto image=loadTrackPoster(std::filesystem::path("assets")/name);
        const float aspect=float(image->width)/image->height;
        const auto size=dragway::posterSize(aspect);
        constexpr int cols=160;
        const int rows=std::lround(cols/aspect);
        for (int y=0;y<rows;++y) for (int x=0;x<cols;++x) {
            glm::vec3 rgb(0);
            int samples=0;
            for(int j=y*image->height/rows;j<(y+1)*image->height/rows;++j)
                for(int i=x*image->width/cols;i<(x+1)*image->width/cols;++i) {
                    const auto* p=&image->rgba[(j*image->width+i)*4];
                    rgb+=glm::mix(glm::vec3(255),glm::vec3(p[0],p[1],p[2]),p[3]/255.f);
                    ++samples;
                }
            rgb/=255.f*samples;
            mesh.vertices.insert(mesh.vertices.end(),{size.x*(x/float(cols-1)-.5f),
                size.y*(1-y/float(rows-1)),0.f,1.f,rgb.r,rgb.g,rgb.b,1.f});
            if(x && y) {
                const unsigned k=y*cols+x;
                mesh.indices.insert(mesh.indices.end(),{k-cols-1,k-1,k,k-cols-1,k,k-cols});
            }
        }
        std::fprintf(out,"{%.8ff,",aspect);
        mesh.finish(out,"");
        std::fputs("},\n",out);
    }
    if(std::fclose(out)) throw std::runtime_error("Cannot save poster ranges");
}

#include "bake_sky.hpp"

// Convert the stock GLB meshes to small overhead sprites and export the exact
// hub geometry as C++ literals so the PowerPC build never reads LE buffers.
int main()
{
    bakeSky();
    MeshWriter mesh;
    mesh.file.exceptions(std::ios::failbit | std::ios::badbit);
    const glm::vec3 paints[]={{.12f,.59f,1.f},{1.f,.235f,.035f},{.96f,.84f,.58f},{.45f,.95f,.24f}};
    for (auto model : {CarModel::Gale, CarModel::SlimRider, CarModel::SlimCruiser, CarModel::Maelstrom}) {
        auto car = loadGameCar("assets", model);
        printf("{CarModel(%d), %.9e, %.9e, %.9e, {{", int(model), car.wheelRadius, car.groundHeight, car.wheelHalfWidth);
        for (auto p : car.hubs) printf("{%.9e,%.9e,%.9e},",p.x,p.y,p.z);
        printf("}}, {");
        for (auto e : car.gasolineExhaust) {
            auto p=e.position, d=e.direction;
            printf("{{%.9e,%.9e,%.9e},{%.9e,%.9e,%.9e}},",p.x,p.y,p.z,d.x,d.y,d.z);
        }
        printf("}, {");
        for(auto e:car.dieselExhaust) {
            auto p=e.position,d=e.direction;
            printf("{{%.9e,%.9e,%.9e},{%.9e,%.9e,%.9e}},",p.x,p.y,p.z,d.x,d.y,d.z);
        }
        printf("}, {");
        float depth[32][48]{};
        unsigned pixels[32][48]{};
        for (auto& part : car.body) {
            if (!CarSetup{}.shows(part.carPart)) continue;
            for (int side=0; side<=int(part.mirrorAcrossBody); ++side) {
                auto point = [&](size_t i) {
                    auto p=part.vertices[part.indices[i]].position;
                    return glm::vec3(24+8*p.x,16+(side?-8:8)*p.z,10+p.y);
                };
                for (size_t i=0;i+2<part.indices.size();i+=3) {
                    auto a=point(i), b=point(i+1), c=point(i+2);
                    auto n=glm::cross(b-a,c-a);
                    if (std::abs(n.z)<1e-6f) continue;
                    auto lo=glm::min(a,glm::min(b,c)), hi=glm::max(a,glm::max(b,c));
                    auto color=part.surface.paint ? glm::vec3(1,.18f,.025f) : part.surface.color;
                    float shade=.48f+.52f*std::abs(glm::normalize(n).z);
                    color=glm::sqrt(glm::clamp(color,0.f,1.f))*shade;
                    auto rgb=glm::uvec3(color*235.f+14.f);
                    for(int y=std::max(0,int(lo.y)); y<32 && y<=hi.y; ++y)
                        for(int x=std::max(0,int(lo.x)); x<48 && x<=hi.x; ++x) {
                            auto p=glm::vec3(x+.5f,y+.5f,0)-a;
                            float u=glm::cross(p,c-a).z/n.z, v=glm::cross(b-a,p).z/n.z;
                            if(u<0 || v<0 || u+v>1) continue;
                            float z=a.z+u*(b.z-a.z)+v*(c.z-a.z);
                            if(z<depth[y][x]) continue;
                            depth[y][x]=z;
                            // The unused low byte stores paint coverage for the overhead view.
                            pixels[y][x]=(rgb.r<<24)|(rgb.g<<16)|(rgb.b<<8)|
                                         (part.surface.paint?unsigned(235*shade):0u);
                        }
                }
            }
        }
        for(auto& row:pixels) for(auto pixel:row) printf("0x%xu,",pixel);
        printf("}");
        mesh.add(car.body,glm::mat4(1),paints[int(model)],Layer::Body);
        mesh.finish();
        mesh.add(car.body,glm::mat4(1),paints[int(model)],Layer::Glass);
        mesh.finish();
        mesh.add(car.body,glm::mat4(1),paints[int(model)],Layer::Reflective);
        mesh.finish();
        mesh.add(car.body,glm::mat4(1),paints[int(model)],Layer::Lamp);
        mesh.finish();
        printf(",{{");
        for(auto centers:{car.headlights,car.taillights})
            for(auto p:centers) printf("{%.6ff,%.6ff,%.6ff},",p.x,p.y,p.z);
        printf("}}");
        auto paint=paints[int(model)];
        printf(",{%.4ff,%.4ff,%.4ff}",paint.r,paint.g,paint.b);
        mesh.outline();
        mesh.add(car.wheel,car.wheelTransform,glm::vec3(.45f));
        mesh.add(car.brakeDisc,car.wheelTransform,glm::vec3(.45f));
        mesh.finish();
        mesh.add(car.brakeCaliper,car.wheelTransform,glm::vec3(.9f,.1f,.03f));
        mesh.finish();
        puts("},");
    }
    // All poses in the walking clip share topology. Keep the first index
    // buffer and store only vertex data for subsequent poses.
    const auto walk=loadSlimWalk("assets/slim-walk.glb");
    FILE* slim=std::fopen("build/wiiu/slim.inc","w");
    if(!slim) return 1;
    std::vector<uint32_t> topology;
    size_t vertexFloats=0;
    for(auto& pose:walk) {
        mesh.add(pose,glm::mat4(1),glm::vec3(1));
        if(topology.empty()) {
            topology=mesh.indices;
            vertexFloats=mesh.vertices.size();
            if(topology.empty() || !vertexFloats) throw std::runtime_error("Empty Slim walk pose");
        } else {
            if(mesh.indices!=topology || mesh.vertices.size()!=vertexFloats)
                throw std::runtime_error("Slim walk poses must share topology");
            mesh.indices.clear();
        }
        mesh.finish(slim,"");
        std::fputs(",\n",slim);
    }
    if(std::fclose(slim)) return 1;
    bakeDomes(mesh);
    auto zone=loadZoneCharacters("assets/mmorp-zone.glb");
    FILE* ranges=std::fopen("build/wiiu/zone.inc","w");
    if (!ranges) return 1;
    for (auto& parts:zone) {
        mesh.add(parts,glm::mat4(1),glm::vec3(.4f,.8f,1.f));
        mesh.finish(ranges,"");
        std::fputs(",\n",ranges);
    }
    bakePosters(mesh);
    return std::fclose(ranges)!=0;
}
