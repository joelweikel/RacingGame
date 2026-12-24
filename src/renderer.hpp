#pragma once

#include <memory>

#include "chase_camera.hpp"
#include "lighting.hpp"
#include "scenery_quality.hpp"
#include "tire_effects.hpp"
#include "vehicle_lights.hpp"
#include "local_session.hpp"
#include "track_posters.hpp"

#include "graphics.hpp"

#ifdef RACING_DXR
class PathTracer;
#endif

class Renderer;
struct SceneView {
    Course course = Course::TestGrid;
    bool menu = false;
    bool showCar = true;
    bool garage = false;
    bool titleDrift = false;
    float time = 0.0f;
    double campSeconds = 0.0;
    float menuColor = 1.0f;
    glm::vec3 ripple{0.0f, 0.0f, -1.0f};
    const CampWorld* camp = nullptr;
    const std::array<std::vector<MeshPart>, 3>* zoneCharacters = nullptr;
    int splitDriver = -1;
    int outputY = 0;
    const LocalSession* localSession = nullptr;
    const CarAsset* secondAsset = nullptr;
    const Renderer* secondRenderer = nullptr;
    TireEffects* secondEffects = nullptr;
    int dragSignal = 0;
};

class Renderer {
public:
    Renderer(const CarAsset& asset, const std::filesystem::path& assets);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void setGraphics(const GraphicsSettings& graphics);
#ifdef RACING_DXR
    bool pathTracingActive() const { return pathTracingActive_; }
#endif
    void render(const CarAsset& asset, const CarState& car, const ChaseCamera& camera,
                TireEffects& effects, int width, int height, bool night = false, const SceneView& scene = {});

private:
    class CampRender;

    class MeshBuffer {
    public:
        explicit MeshBuffer(const MeshPart& part);
        ~MeshBuffer();

        MeshBuffer(const MeshBuffer&) = delete;
        MeshBuffer& operator=(const MeshBuffer&) = delete;
        MeshBuffer(MeshBuffer&& other) noexcept;

        void streamVertices(const MeshPart& mesh);
        void draw() const;
        void drawInstances(GLuint buffer, GLsizei count) const;
        const Surface& surface() const { return surface_; }
        bool mirrorAcrossBody() const { return mirrorAcrossBody_; }
        CarPart carPart() const { return carPart_; }
        GLuint texture() const { return texture_; }
        float alphaCutoff() const { return alphaCutoff_; }
        float alphaFactor() const { return alphaFactor_; }
#ifdef RACING_DXR
        const std::shared_ptr<const MeshPart>& pathMesh() const { return pathMesh_; }
#endif

    private:
        GLuint vertexArray_ = 0;
        GLuint vertexBuffer_ = 0;
        GLuint indexBuffer_ = 0;
        GLuint texture_ = 0;
        GLsizei indexCount_ = 0;
        Surface surface_;
        bool mirrorAcrossBody_ = false;
        CarPart carPart_ = CarPart::Always;
        float alphaCutoff_ = -1.0f;
        float alphaFactor_ = 1.0f;
#ifdef RACING_DXR
        std::shared_ptr<const MeshPart> pathMesh_;
#endif
    };

    void draw(const MeshBuffer& mesh, const glm::mat4& model, bool night, bool braking,
              GLuint instances = 0, GLsizei count = 0, const glm::vec3* paint = nullptr) const;
    GLuint bakeReflectionEnvironment(bool night, bool zone, float range);

    std::vector<MeshBuffer> body_;
    std::vector<MeshBuffer> wheel_;
    std::vector<MeshBuffer> caliper_;
    std::unique_ptr<MeshBuffer> zoneRoad_;
    std::array<std::vector<MeshBuffer>, 3> zoneCharacters_;
    std::filesystem::path assetDirectory_, slimWalkAsset_;
    std::array<std::vector<MeshBuffer>, slimWalkFrameCount> slimWalk_;
    MeshBuffer ground_;
    std::vector<MeshBuffer> ovalMeshes_, flagMeshes_;
    Course flagCourse_ = Course::TestGrid;
    std::vector<MeshBuffer> posterMeshes_;
    std::array<float,dragway::posters.size()> posterAspects_{};
    GLint poster_ = -1;
    bool sharedStrip_ = false;
    GLint sharedStripUniform_ = -1;
    std::array<std::vector<MeshBuffer>,6> dragMeshes_;
    std::unique_ptr<CampRender> camp_;
    GraphicsSettings graphics_;
#ifdef RACING_DXR
    std::array<std::shared_ptr<PathTracer>,2> pathTracers_;
    bool pathTracingActive_ = false;
#endif
    SceneryQuality quality_;
    std::unique_ptr<SunShadow> shadow_;
    PostProcess post_;
    GLuint program_ = 0;
    GLuint skyProgram_ = 0;
    GLuint skyArray_ = 0;
    GLuint whiteTexture_ = 0;
    std::array<GLuint, 3> reflectionEnvironments_{};
    GLint model_ = -1;
    GLint instanced_ = -1;
    GLint textured_ = -1;
    GLint detailedTrack_ = -1, trackProp_ = -1;
    GLint alphaMask_ = -1, ghostFade_ = -1;
    GLint viewProjection_ = -1;
    GLint color_ = -1;
    GLint receivesVehicleLights_ = -1;
    GLint sceneReflections_ = -1;
    GLint reflectionLogRange_ = -1;
    GLint environmentRange_ = -1;
    GLint paint_ = -1;
    VehicleLightUniforms vehicleLights_;
    CampLightUniforms campLights_;
    GLint groundHeight_ = -1;
    GLint surface_ = -1;
    GLint clearcoatRoughness_ = -1;
    GLint thinLens_ = -1;
    GLint refractionIndex_ = -1;
    GLint foliageTransmission_ = -1;
    GLint emissive_ = -1;
    GLint lensTint_ = -1;
    GLint eye_ = -1;
    GLint groundPass_ = -1;
    GLint campGround_ = -1;
    GLint course_ = -1;
    GLint ovalDimensions_ = -1;
    GLint autobahnOrigin_ = -1;
    GLint menuLight_ = -1;
    GLint night_ = -1;
    GLint sunDirection_ = -1;
    ShadowSampling shadows_;
    GLint skyClipToWorld_ = -1;
    GLint skyNight_ = -1;
    GLint skyCamp_ = -1;
    GLint skySunDirection_ = -1;
    GLint menuSky_ = -1;
    GLint menuTime_ = -1;
    GLint menuColor_ = -1;
    GLint zoneTime_ = -1;
    GLint zoneRoadLength_ = -1;
    GLint skyZone_ = -1;
};
