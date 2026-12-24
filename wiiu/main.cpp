#include "chase_camera.hpp"
#include "lap_timer.hpp"
#include "track_flags.hpp"
#include "tire_simulation.hpp"
#include "camp.hpp"
#include "mmorp_zone.hpp"
#include "local_session.hpp"
#include "local_ui.hpp"
#include <gx2/draw.h>
#include <gx2/registers.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <whb/gfx.h>
#include <coreinit/time.h>
#include <padscore/kpad.h>
#include <vpad/input.h>
#include <whb/proc.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

struct MeshRange {
    unsigned offset, vertices, indices;
    std::array<unsigned,int(CarPart::Diesel)+1> ends{};
};
struct Vehicle {
    CarModel model;
    float radius, ground, halfWidth;
    std::array<glm::vec3,4> hubs;
    std::vector<CarAsset::Exhaust> outlets,dieselOutlets;
    unsigned sprite[32*48];
    MeshRange body, glass, reflective, lamps;
    std::array<glm::vec3,4> centers;
    glm::vec3 paint;
    std::vector<glm::vec3> outline;
    MeshRange wheel, caliper;
};
const Vehicle cars[] = {
#include "cars.inc"
};

struct Buttons {
    unsigned held = 0, pressed = 0;
    float axis = 0;
    glm::vec2 look{0.f};
    float vertical=0;
    bool tap=false;
};
struct InputFrame {
    Buttons primary, secondary;
    bool gamepadConnected, proConnected;

    Buttons solo() const {
        Buttons input=primary;
        input.held|=secondary.held;
        input.pressed|=secondary.pressed;
        if(std::abs(secondary.axis)>std::abs(input.axis)) input.axis=secondary.axis;
        if(std::abs(secondary.vertical)>std::abs(input.vertical)) input.vertical=secondary.vertical;
        if(glm::length(secondary.look)>glm::length(input.look)) input.look=secondary.look;
        return input;
    }
};

// A frame without a fresh controller report must not release a held brake.
// Expire stale reports on disconnect and never replay a button edge.
struct PadSample {
    Buttons state;
    OSTime last=0;

    void poll(OSTime now)
    {
        state.pressed=0;
        state.tap=false;
        if (now-last>static_cast<OSTime>(OSMillisecondsToTicks(100))) state={};
    }
};

InputFrame readControls()
{
    static PadSample gamepad, controller;
    const auto now=OSGetTime();
    gamepad.poll(now);
    controller.poll(now);
    static bool touching=false;
    VPADStatus pad{};
    VPADReadError error{};
    if (VPADRead(VPAD_CHAN_0, &pad, 1, &error) > 0) {
        gamepad={{pad.hold,pad.trigger,pad.leftStick.x,{pad.rightStick.x,pad.rightStick.y},pad.leftStick.y},now};
        gamepad.state.tap=pad.tpNormal.touched && !touching;
        touching=pad.tpNormal.touched;
    } else if (error!=VPAD_READ_NO_SAMPLES && error!=VPAD_READ_BUSY) {
        gamepad={};
        touching=false;
    }
    const auto online=[&](const PadSample& sample) {
        return sample.last!=0 && now-sample.last<=OSTime(OSMillisecondsToTicks(100));
    };
    KPADStatus remote{};
    if (KPADRead(WPAD_CHAN_0, &remote, 1)>0) {
        controller={};
        if (remote.extensionType != WPAD_EXT_PRO_CONTROLLER) return {gamepad.state,{},online(gamepad),false};
        const auto& pro=remote.pro;
        controller.last=now;
        auto& result=controller.state;
        result.axis=pro.leftStick.x;
        result.vertical=pro.leftStick.y;
        result.look={pro.rightStick.x,pro.rightStick.y};
        for (auto [from,to] : {std::pair{WPAD_PRO_BUTTON_ZR,VPAD_BUTTON_ZR},
            {WPAD_PRO_BUTTON_STICK_L,VPAD_BUTTON_STICK_L}, {WPAD_PRO_BUTTON_STICK_R,VPAD_BUTTON_STICK_R},
            {WPAD_PRO_BUTTON_UP,VPAD_BUTTON_UP}, {WPAD_PRO_BUTTON_DOWN,VPAD_BUTTON_DOWN},
            {WPAD_PRO_BUTTON_L,VPAD_BUTTON_L}, {WPAD_PRO_BUTTON_R,VPAD_BUTTON_R}, {WPAD_PRO_BUTTON_ZL,VPAD_BUTTON_ZL}, {WPAD_PRO_BUTTON_B,VPAD_BUTTON_B},
            {WPAD_PRO_BUTTON_A,VPAD_BUTTON_A}, {WPAD_PRO_BUTTON_X,VPAD_BUTTON_X},
            {WPAD_PRO_BUTTON_Y,VPAD_BUTTON_Y}, {WPAD_PRO_BUTTON_PLUS,VPAD_BUTTON_PLUS},
            {WPAD_PRO_BUTTON_MINUS,VPAD_BUTTON_MINUS}, {WPAD_PRO_BUTTON_LEFT,VPAD_BUTTON_LEFT},
            {WPAD_PRO_BUTTON_RIGHT,VPAD_BUTTON_RIGHT}}) {
            if (pro.hold & from) result.held |= to;
            if (pro.trigger & from) result.pressed |= to;
        }
    }
    return {gamepad.state,controller.state,online(gamepad),online(controller)};
}

float stick(float value)
{
    return stickAmount(value)-stickAmount(-value);
}

// Match the physical GLFW/XInput layout. Wii U B is south and Y is west.
constexpr DriveInput drivingButtons(unsigned held)
{
    DriveInput input;
    bool gas=held & VPAD_BUTTON_ZR, reverse=held & VPAD_BUTTON_ZL;
    input.throttle=gas ? 1.f : reverse ? -1.f : 0.f;
    input.serviceBrake=held & VPAD_BUTTON_Y;
    input.handbrake=held & VPAD_BUTTON_B;
    input.clutch=held & VPAD_BUTTON_STICK_L;
    input.launch=gas && reverse;
    return input;
}

static_assert(drivingButtons(VPAD_BUTTON_B).handbrake && !drivingButtons(VPAD_BUTTON_B).serviceBrake);
static_assert(drivingButtons(VPAD_BUTTON_Y).serviceBrake && !drivingButtons(VPAD_BUTTON_Y).handbrake);


struct MapChoice { Course course; const char* name; };
constexpr MapChoice maps[] = {
    {Course::DustlineOval,"Dustline Oval"}, {Course::DerelictCamp,"Derelict Camp"},
    {Course::Autobahn,"Autobahn"}, {Course::MmorpZone,"MMORP Zone"},
    {Course::DragStrip,"Orange Autos Test Track"}, {Course::TestGrid,"Test Grid"}
};

#include "garage.hpp"

// Per-car instruments persist across respawns and car switches on this course.
// Fuel and oil are display estimates and never modify the powertrain.
struct Telemetry {
    double fuel=0,miles=0;
    float oil=24;
    void update(CarModel model,const CarState& car,float dt) {
        bool ev=electricOnly(model,car);
        auto& spec=engineSpec(model,car.setup.engine);
        float rpm=std::clamp(car.rpm/spec.torqueCurve.back().rpm,0.f,1.f);
        float power=ev?0.f:std::max(car.engineLoad*rpm,car.turbineSpool*car.turbineSpool);
        float target=ev?24.f:80.f+rpm*15.f+power*35.f;
        oil+=(target-oil)*dt*(target>oil?.026f:.012f);
        if(!ev) fuel=std::max(0.,fuel-dt*(.9+power*(isTurbine(model,car.setup.engine)?220.:85.))/(65*3600));
        if(car.grounded) miles+=glm::length(glm::vec2(car.velocity.x,car.velocity.z))*dt/1609.344;
    }
};

struct Race {
    std::array<Telemetry,carModelCount> instruments{};

    Garage garage;
    bool mirror=false;
    bool inMenu() const {return garage.page!=Page::Drive;}
    void selectMap(int next)
    {
        mapIndex=next;
        uint32_t seed=uint32_t(OSGetTime());
        for(auto& t:instruments){
            seed=1664525u*seed+1013904223u;
            t=Telemetry{};
            t.fuel=(25+(seed>>8)%76)*.01;
        }
        campSeconds=0;
        night=course()==Course::MmorpZone || course()==Course::DerelictCamp || course()==Course::Autobahn;
    }
    int mapIndex = 0;
    Course course() const { return maps[mapIndex].course; }
    bool ovalView() const { return overhead && course()==Course::DustlineOval; }
    std::optional<CampWorld> terrain;
    ZoneRecovery recovery;
    ChaseCamera camera;
    float seconds=0,accelerationG=0;
    double campSeconds=0;
    DriveInput driveInput;
    bool rearView=false, night=false;
    bool localRequested=false;
    bool duelSetup=false, duelMap=false;
    localUi::Devices devices{false,{false,false}};
    bool bothConnected() const {return devices.online[0] && devices.online[1];}
    std::array<int,2> lastX{},lastY{};
    LocalGarage localGarage;
    DragRace drag;
    int dragSignal() const { return local.active?local.signal():drag.signal(); }
    LocalSession local;
    CarAsset asset2;
    std::array<DriveInput,2> localInputs{};

    void controls(const InputFrame& frame,float elapsed)
    {
        devices={false,{frame.gamepadConnected,frame.proConnected}};
        const auto input=garage.localMode?frame.primary:frame.solo();
        const auto& second=frame.secondary;
        if(duelSetup) {
            garage.clock+=elapsed;
            for(int i=0;i<2;++i) {
                const auto& pad=i ? second : input;
                int hx=int(bool(pad.held&VPAD_BUTTON_RIGHT))-bool(pad.held&VPAD_BUTTON_LEFT);
                int hy=int(bool(pad.held&VPAD_BUTTON_DOWN))-bool(pad.held&VPAD_BUTTON_UP);
                if(!hx) hx=(pad.axis>.58f)-(pad.axis<-.58f);
                if(!hy) hy=(pad.vertical<-.58f)-(pad.vertical>.58f);
                const int dx=hx!=lastX[i]?hx:0,dy=hy!=lastY[i]?hy:0;
                lastX[i]=hx; lastY[i]=hy;
                if(localGarage.update(i,dx,dy,pad.pressed&VPAD_BUTTON_A,pad.pressed&VPAD_BUTTON_B,elapsed,hx)) {
                    duelSetup=false;
                    garage.localMode=false;
                    reset(garage.selected);
                    garage.open(Page::Main,3);
                    return;
                }
            }
            updatePreview();
            if(bothConnected() && localGarage.complete()) { duelSetup=false; duelMap=true; }
            return;
        }
        if(duelMap) {
            if((input.pressed|second.pressed)&VPAD_BUTTON_B) {
                duelMap=false; duelSetup=true;
                for(auto& p:localGarage.players) { p.ready=false; p.row=0; }
            } else if(bothConnected() && (input.pressed&VPAD_BUTTON_A)) {
                localRequested=true;
                for(int m=0;m<int(std::size(maps));++m)
                    if(maps[m].course==Course::DragStrip) selectMap(m);
                garage.open(Page::Drive);
                reset(carIndex(localGarage.players[0].model));
                duelMap=false;
                local.reset(localGarage.setups());
                car=local.players[0];
                localInputs={};
                driveInput={};
            }
            return;
        }
        if(inMenu()) {
            garage.update(input,elapsed);
            if(!inMenu()) {
                localRequested=false;
                if(garage.localMode) {
                    std::vector<CarModel> available;
                    for(const auto& v:cars) available.push_back(v.model);
                    localGarage.begin(available);
                    configureAsset(asset2,carIndex(localGarage.players[1].model));
                    updatePreview();
                    duelSetup=true;
                    garage.open(Page::Main,3);
                    return;
                }
                selectMap(garage.course);
                reset(garage.selected);
            } else {
                if(index!=garage.selected) reset(garage.selected);
                car.setup=garage.setup();
            }
            return;
        }
        if(input.tap && !paused) mirror=!mirror;
        if (input.pressed & VPAD_BUTTON_PLUS) paused=!paused;
        if(paused && (input.pressed & VPAD_BUTTON_X)) {
            localRequested=false;
            local.end();
            garage.localMode=false;
            garage.selected=index;
            garage.course=mapIndex;
            garage.open(Page::Main);
            paused=overhead=rearView=false;
            driveInput={};
            selectMap(0);
            reset(index);
            return;
        }
        if (input.pressed & VPAD_BUTTON_RIGHT) overhead=!overhead;
        int delta=bool(input.pressed & VPAD_BUTTON_DOWN)-bool(input.pressed & VPAD_BUTTON_UP);
        if (delta && !localRequested) {
            constexpr int count=std::size(maps);
            selectMap((mapIndex+delta+count)%count);
            reset(index);
        }
        if (input.pressed & VPAD_BUTTON_A) {
            const bool resetLocal=local.active;
            reset(index);
            if(resetLocal) {
                local.reset(localGarage.setups());
                car=local.players[0];
            }
        }
        if (!local.active && (input.pressed & VPAD_BUTTON_X)) reset((index+1)%carModelCount);
        if(paused && (input.pressed & VPAD_BUTTON_MINUS) && course()!=Course::MmorpZone) night=!night;
        for(int i=0;i<(local.active?2:1);++i) {
            const auto& pad=i?second:input;
            auto& state=local.active?local.players[i]:car;
            if(course()==Course::DragStrip && (local.active?local.lanes[i]:drag).done()) continue;
            const auto model=i?asset2.model:asset.model;
            if(pad.pressed&VPAD_BUTTON_STICK_R) cycleDriveMode(model,state);
            if(!paused && !isTurbine(model,state.setup.engine) && !electricOnly(model,state)) {
                if(pad.pressed&VPAD_BUTTON_MINUS) state.automatic=!state.automatic;
                int shift=bool(pad.pressed&VPAD_BUTTON_R)-bool(pad.pressed&VPAD_BUTTON_L);
                if(shift) shiftGear(state,shift);
            }
            auto& controls=i?localInputs[1]:driveInput;
            controls=drivingButtons(pad.held);
            controls.steering=-stick(pad.axis);
        }
        rearView=input.held & VPAD_BUTTON_LEFT;
        // VPAD and KPAD report up as positive. GLFW reports down as positive.
        if (!paused) camera.updateStick({stick(input.look.x),-stick(input.look.y)},elapsed);
    }

    int index = 0;
    bool paused = false, overhead = false;
    CarState car;
    CarAsset asset;
    LapTimer timer;
    TireSimulation effects{1536,.72f};

    void reset(int selection)
    {
        if (index != selection) timer = LapTimer{};
        index = selection;
        configureAsset(asset,index);
        effects.clear();
        car = CarState{};
        car.setup=garage.setups[index];
        terrain.reset();
        if (course()==Course::DerelictCamp || course()==Course::Autobahn) {
            terrain.emplace(4617u,course());
            car.position=terrain->spawn();
            car.heading=terrain->spawnHeading();
            placeOnCampSurface(car,asset,*terrain);
        } else if (course()==Course::MmorpZone) {
            placeOnZoneRoad(car,asset,-9.f);
        } else if (course()==Course::DragStrip) {
            drag.reset(car);
        }
        recovery.reset(car.position);
        local.end();
        seconds=accelerationG=0;
        camera={};
        timer.startSession(course());
    }

    void configureAsset(CarAsset& target,int selection)
    {
        const auto& v=cars[selection];
        target.model=v.model; target.wheelRadius=v.radius; target.wheelHalfWidth=v.halfWidth;
        target.groundHeight=v.ground; target.hubs=v.hubs;
        target.gasolineExhaust=v.outlets; target.dieselExhaust=v.dieselOutlets;
    }

    int carIndex(CarModel model) const {
        for(int i=0;i<int(std::size(cars));++i) if(cars[i].model==model) return i;
        return 0;
    }

    void updatePreview() {
        index=carIndex(localGarage.players[0].model);
        if(asset.model!=localGarage.players[0].model) configureAsset(asset,index);
        if(asset2.model!=localGarage.players[1].model)
            configureAsset(asset2,carIndex(localGarage.players[1].model));
        for(auto& player:localGarage.players) {
            const auto& ranges=cars[carIndex(player.model)].body.ends;
            auto hasPart=[&](CarPart part) {
                unsigned end=ranges[int(part)], begin=int(part)?ranges[int(part)-1]:0;
                return end>begin;
            };
            player.parts={hasPart(CarPart::HoodIntake),hasPart(CarPart::Wing),hasPart(CarPart::Splitter)};
            player.diesel=hasPart(CarPart::Diesel);
            if(!player.diesel && player.setup.engine==EngineChoice::Diesel)
                player.setup.engine=engineChoices(player.model).front();
        }
        localUi::preview(local,localGarage,garage.clock);
        car=local.players[0];
    }

    void step(float dt)
    {
        seconds+=dt;
        if(course()==Course::DerelictCamp) campSeconds+=dt;
        if(local.active) {
            if(!bothConnected()) return;
            localInputs[0]=driveInput;
            local.step(localInputs,{&asset,&asset2},dt);
            car=local.players[0];
            return;
        }
        auto before = car.position;
        if (recovery.canDrive()) {
            auto* camp=terrain ? &*terrain : nullptr;
            auto velocity=car.velocity;
            if(course()==Course::DragStrip) drag.step(car,asset,driveInput,dt);
            else drive(car,asset,driveInput,dt,camp,course());
            instruments[index].update(asset.model,car,dt);
            float g=glm::dot(car.velocity-velocity,forward(car.heading))/(dt*9.81f);
            accelerationG+=std::min(1.f,dt*8)*(g-accelerationG);
            effects.update(asset,car,dt,camp,course());
        }
        if (timer.times()) timer.update(before,car.position,dt);
        if (terrain) {
            auto shift=terrain->rebase(car.position);
            if (shift!=glm::vec3(0)) effects.shiftOrigin(shift);
        } else if (course()==Course::MmorpZone) {
            if (recovery.update(car,asset,dt)) {
                effects.clear();
                camera={};
            }
            if (recovery.falling()) timer.recovered();
        } else if (course()==Course::DustlineOval &&
                  glm::length(glm::vec2(car.position.x,car.position.z-ovalTurnRadius))>174.f) {
            reset(index);
        } else if (course()==Course::TestGrid) {
            auto unwrapped=car.position;
            for (int i:{0,2}) car.position[i]=std::remainder(car.position[i],200.f);
            if (unwrapped!=car.position) effects.shiftOrigin(unwrapped-car.position);
        }
    }
};

struct Glyph { int width; uint64_t rows[46]; };
const Glyph fonts[3][96] = {
#include "font.inc"
};

alignas(64) const unsigned char shaderData[] = {
#include "shader.inc"
};
WHBGfxShaderGroup shader{};

bool initShader()
{
    return WHBGfxLoadGFDShaderGroup(&shader, 0, shaderData)
        && WHBGfxInitShaderAttribute(&shader, "aPosition", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32)
        && WHBGfxInitShaderAttribute(&shader, "aColor", 0, 16, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32)
        && WHBGfxInitFetchShader(&shader);
}

#include "scene.hpp"
#include "ui.hpp"
#include "menu_draw.hpp"
#include "instruments.hpp"
struct Display {
    int cx, cy, scale;
    std::vector<RasterVertex> track, overlay;

    // Batch horizontal runs into triangles. The static road only uploads once.
    void span(std::vector<RasterVertex>& batch, int x, int end, int y, unsigned color)
    {
        float left = float(x)/cx-1, right = float(end)/cx-1;
        float top = 1-float(y)/cy, bottom = 1-float(y+1)/cy;
        float r = (color>>24)/255.f, g = ((color>>16)&255)/255.f, b = ((color>>8)&255)/255.f;
        RasterVertex tl{left,top,0,1,r,g,b,1}, tr{right,top,0,1,r,g,b,1};
        RasterVertex bl{left,bottom,0,1,r,g,b,1}, br{right,bottom,0,1,r,g,b,1};
        batch.insert(batch.end(), {tl,bl,tr,tr,bl,br});
    }

    void init(const GX2Surface& image)
    {
        cx = image.width/2;
        cy = image.height/2;
        scale = std::min(cx/84,cy/46);

        overlay.reserve(20000);
        for (int y=-34*scale; y<=34*scale; ++y) {
            unsigned run = 0;
            int start = 0;
            for (int x=-80*scale; x<=80*scale; ++x) {
                float dx = std::max(0.f,std::abs(x)/float(scale)-ovalStraightHalfLength);
                float dist = std::abs(std::sqrt(dx*dx+float(y*y)/(scale*scale))-ovalTurnRadius);
                unsigned color = 0x343e5000;
                if (dist>ovalRoadHalfWidth+1) color = 0;
                else if (dist>ovalRoadHalfWidth) color = ((x+y)/12)&1 ? 0xff623800 : 0xffeed200;
                else if (dist>ovalRoadHalfWidth-.25f) color = 0xf5ddb700;
                else if (y<0 && x>=12*scale && x<14*scale)
                    color = ((x/scale+y/scale)&1) ? 0xffffff00 : 0x131a2600;
                else if (dist<.16f && ((x+y)/18)&1) color = 0xa0acba00;
                if (color != run) {
                    if (run) span(track, cx+start, cx+x, cy+y, run);
                    run = color;
                    start = x;
                }
            }
        }
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,track.data(),track.size()*sizeof(RasterVertex));
    }

    void mapOverlay(const Race& race)
    {

        auto& car = race.car;
        int x = cx+std::lround(scale*car.position.x), y = cy+std::lround(scale*(car.position.z-ovalTurnRadius));
        float c=std::cos(car.heading), s=std::sin(car.heading);
        auto paint=car.setup.paint.r<0?cars[race.index].paint:glm::vec3(car.setup.paint)/255.f;
        for (int j=-26;j<=26;++j) for (int i=-26;i<=26;++i) {
            int u=int(24+i*c-j*s), v=int(16+i*s+j*c);
            if (u<0 || u>=48 || v<0 || v>=32) continue;
            unsigned pixel = cars[race.index].sprite[v*48+u];
            if(unsigned shade=pixel&255) {
                auto rgb=glm::uvec3(paint*float(shade)+14.f);
                pixel=(rgb.r<<24)|(rgb.g<<16)|(rgb.b<<8);
            }
            if (pixel) span(overlay,x+i,x+i+1,y+j,pixel|255);
        }
    }

    void draw(const Race& race,const Scene& scene,bool pad=false)
    {
        bool dash=pad && !race.inMenu() && !race.paused && !race.mirror;
        bool map=race.ovalView() && !dash;
        overlay.clear();
        UiDraw ui(overlay);
        if(dash && race.local.active && race.local.winner()>=0) {
            localUi::results(ui,race.localGarage,race.local,race.devices);
        } else if(dash) {
            Cluster(ui,race).draw();
            if(race.local.active) {
                centerText(ui,"ORANGE AUTOS TEST TRACK    /    PLAYER 1",640,24,23,snow,bold);
            } else if(race.course()==Course::DragStrip) dragOverlay(ui,race.drag,22);
        }
        else if(race.duelSetup) {
            localUi::garage(ui,race.localGarage,race.devices);
        } else if(race.duelMap) {
            ui.rounded({286,391,708,218},18,navy);
            centerText(ui,"MULTIPLAYER    /    CHOOSE A MAP",640,416,23,ice);
            centerText(ui,"Orange Autos Test Track",640,458,55,snow,bold);
            centerText(ui,race.bothConnected()?"A   Start race       B   Back to garage":"Reconnect controller",640,544,24,snow);
        } else if(race.inMenu()) menuOverlay(ui,race.garage);
        else if(race.local.active && !race.paused) {
            localUi::race(ui,race.localGarage,race.local,race.devices,
                          {"ZR + ZL","ZR + ZL"},{"ZL","ZL"});
        } else {
            if(map) mapOverlay(race);
            drivingOverlay(ui,race);
        }
        WHBGfxClearColor(22/255.f,37/255.f,53/255.f,1.f);
        GX2SetDepthOnlyControl(FALSE,FALSE,GX2_COMPARE_FUNC_ALWAYS);
        GX2SetFetchShader(&shader.fetchShader);
        GX2SetVertexShader(shader.vertexShader);
        GX2SetPixelShader(shader.pixelShader);
        if (!map && !dash) scene.draw(race,float(cx)/cy);
        setMatrix(glm::mat4(1));
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,overlay.data(),overlay.size()*sizeof(RasterVertex));
        for (auto batch : {&track,&overlay}) {
            if (!map && batch==&track) continue;
            if(batch==&overlay) {
                GX2SetColorControl(GX2_LOGIC_OP_COPY,1,FALSE,TRUE);
                GX2SetBlendControl(GX2_RENDER_TARGET_0,GX2_BLEND_MODE_SRC_ALPHA,GX2_BLEND_MODE_INV_SRC_ALPHA,
                    GX2_BLEND_COMBINE_MODE_ADD,FALSE,GX2_BLEND_MODE_ONE,GX2_BLEND_MODE_ZERO,GX2_BLEND_COMBINE_MODE_ADD);
            }
            GX2SetAttribBuffer(0,batch->size()*sizeof(RasterVertex),sizeof(RasterVertex),batch->data());
            GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES,batch->size(),0,1);
            if (batch==&track) {
                float x=float(cx)/scale, y=float(cy)/scale;
                auto vp=glm::ortho(-x,x,-y,y,.1f,100.f)*scene.view;
                scene.atmosphere.draw(vp,glm::mat4(1),{});
                setMatrix(glm::mat4(1));
            }
        }
        GX2SetColorControl(GX2_LOGIC_OP_COPY,0,FALSE,TRUE);
    }
};

int main()
{
    WHBProcInit();
    KPADInit();
    WPADEnableURCC(TRUE);
    if (!WHBGfxInit()) {
        KPADShutdown();
        WHBProcShutdown();
        return 1;
    }
    Display tv, pad;
    if (initShader()) {
        tv.init(WHBGfxGetTVColourBuffer()->surface);
        pad.init(WHBGfxGetDRCColourBuffer()->surface);
        Scene scene;
        scene.build();
        Race race;
        race.reset(0);
        constexpr float dt = 1.f/120;
        float remaining = 0;
        auto previous = OSGetTime();
        while (WHBProcIsRunning()) {
            auto now = OSGetTime();
            auto inputs = readControls();
            float elapsed=std::min(.1f,OSTicksToMicroseconds(now-previous)*1e-6f);
            race.controls(inputs,elapsed);
            if (!race.paused && !race.inMenu()) remaining+=elapsed;
            previous = now;
            while (remaining>=dt) {
                race.step(dt);
                remaining-=dt;
            }
            if (!race.paused && !race.inMenu()) race.camera.updateSpeed(glm::length(race.car.velocity),elapsed);
            scene.update(race);
            WHBGfxBeginRender();
            WHBGfxBeginRenderTV();
            tv.draw(race,scene);
            WHBGfxFinishRenderTV();
            WHBGfxBeginRenderDRC();
            pad.draw(race,scene,true);
            WHBGfxFinishRenderDRC();
            WHBGfxFinishRender();
            GX2DrawDone();
        }
        WHBGfxFreeShaderGroup(&shader);
    }
    WHBGfxShutdown();
    KPADShutdown();
    WHBProcShutdown();
}
