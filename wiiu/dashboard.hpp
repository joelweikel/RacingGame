#pragma once

// The four clusters share instruments but have independent face layouts.
struct Cluster {
    UiDraw& u;
    const Race& race;
    const CarState& car;
    CarModel model;
    const EngineSpec& engine;
    float throttle,revs;
    static constexpr C black{.017f,.022f,.032f,1},steel{.44f,.5f,.58f,1},
        red{1,.12f,.16f,1},amber{1,.56f,.15f,1},track{.115f,.14f,.19f,1},
        cyan{.12f,.72f,1,1},purple{.68f,.38f,1,1};
    char speed[12],rpm[18],gear[8],pressure[24];
    Cluster(UiDraw& ui,const Race& r):u(ui),race(r),car(r.car),model(r.asset.model),
        engine(engineSpec(model,car.setup.engine)),throttle(std::abs(r.driveInput.throttle)),
        revs(std::clamp(car.rpm/engine.torqueCurve.back().rpm,0.f,1.f)) {
        snprintf(speed,sizeof speed,"%d",int(std::lround(glm::length(car.velocity)*metersPerSecondToMph)));
        snprintf(rpm,sizeof rpm,"%d",int(car.rpm));
        if(car.gear<0) snprintf(gear,sizeof gear,"R");
        else if(isTurbine(model,car.setup.engine) || electricOnly(model,car)) snprintf(gear,sizeof gear,"D");
        else snprintf(gear,sizeof gear,"%d",car.gear);
        if(engine.boostBar>0) snprintf(pressure,sizeof pressure,"%.1f BAR",double(car.boost));
        else snprintf(pressure,sizeof pressure,"%+.2f G",double(race.accelerationG));
    }
    void label(std::string_view s,float x,float y,float size,C c,UiFont font=UiFont::Label){
        centerText(u,s,x,y,size,c,font);
    }
    void glow(P p,float w,float h,C color,float opacity){
        color.a=opacity;
        u.bloom({p.x-w*.5f,p.y-h*.5f,w,h},color);
    }
    void backdrop(C color){
        u.gradient({0,0,1280,720},C(.062f,.08f,.11f,1),black);
        glow({640,325},1100,550,color,.13f);
        for(int s:{-1,1})for(int i=0;i<4;i++){
            float x=640+s*(324+i*25);
            u.line({x,60},{x+s*196,660},1.5f,C(.55f,.66f,.84f,.092f));
        }
    }
    void bar(float x,float y,float w,float h,float fill,C color,int n){
        float step=w/n;
        for(int i=0;i<n;i++){
            bool lit=i<fill*n;
            u.rounded({x+i*step,y,step-3,h},2,lit?color:track);
        }
        if(fill>0)glow({x+w*fill*.5f,y+h*.5f},w*fill,h,color,.28f);
    }
    void status(float x,float y,C c){
        if(race.recovery.falling())label("RECOVER",x,y,27,red,bold);
        else if(race.driveInput.handbrake)label("E-BRAKE",x,y,27,red,bold);
        else if(car.brakeLights)label("BRAKE",x,y,27,red,bold);
        else if(car.launchStaged)label("LAUNCH STAGED",x,y,25,c,bold);
        else if(car.clutchDisengaged)label("CLUTCH OPEN",x,y,25,c,bold);
        else label("Tap to mirror TV",x,y,20,steel);
    }
    void dial(P p,float radius,bool tach,C accent){
        int marks=tach?int(std::ceil(engine.torqueCurve.back().rpm/1000)):10;
        float limit=tach?marks*1000.f:200.f;
        float value=tach?car.rpm:glm::length(car.velocity)*metersPerSecondToMph;
        float start=tau*.37f,sweep=tau*.76f;
        float warning=tach?engine.upshiftRpm/limit:1.f;
        float fill=std::clamp(value/limit,0.f,1.f);
        auto at=[&](float t){return radial(start+sweep*t);};
        glow(p,radius*1.65f,radius*1.65f,accent,.16f);
        u.circle(p,radius+11,black);
        u.arcGradient(p,P(radius+4),0,tau,6,steel,track);
        u.circle(p,radius,black);
        u.arc(p,P(radius-8),start,start+sweep,6,track);
        if(tach)u.arc(p,P(radius-8),start+sweep*warning,start+sweep,9,red);
        if(fill>0)u.arcGradient(p,P(radius-8),start,start+sweep*fill,6,C(.56f,.04f,.07f,1),accent);
        for(int i=0;i<=marks*5;i++){
            float t=float(i)/(marks*5);
            auto d=at(t);
            bool major=i%5==0;
            C c=tach && t>=warning?red:major?snow:steel;
            u.line(p+d*(radius-19),p+d*(radius-(major?44:31)),major?5:2,c);
            if(major){
                char number[8];
                snprintf(number,sizeof number,"%d",i/5*(tach?1:20));
                auto q=p+d*(radius-70);
                float size=tach?radius*.175f:30;
                label(number,q.x,q.y-size*.52f,size,c,bold);
            }
        }
        label(tach?"RPM x 1000":"MPH",p.x,p.y+radius*.44f,19,steel);
        P d=at(fill),n(-d.y,d.x),tip=p+d*(radius-15);
        u.line(p-d*37.f,tip,12,C(.94f,.02f,.04f,.18f));
        u.poly({p-d*40.f+n*6.f,tip+n*1.5f,tip-n*1.5f,p-d*40.f-n*6.f},red);
        u.line(p,tip,1.7f,snow);
        glow(tip,36,36,red,.78f);
        u.circle(p,28,track);u.circle(p,24,black);u.arc(p,P(22),0,tau,2,steel);
    }
    void ledSpeed(float x,float y,float h,C color){
        static constexpr unsigned digits[]={63,6,91,79,102,109,125,7,127,111};
        int v=std::atoi(speed);
        for(int i=2;i>=0;--i){
            unsigned mask=i==2 || v?digits[v%10]:0;
            v/=10;
            float left=x+(i-1)*h*.68f-h*.27f;
            for(int k=0;k<7;k++){
                bool flat=k==0 || k==3 || k==6;
                float a=left+(flat?.057f:k==1||k==2?.46f:0)*h;
                float b=y+(k==3?.92f:k==6?.46f:k==0?0:k==1||k==5?.056f:.516f)*h;
                u.rounded({a,b,h*(flat?.425f:.08f),h*(flat?.08f:.427f)},3,
                    (mask&(1u<<k))?color:C(.15f,.043f,.045f,1));
            }
        }
        glow({x,y+h*.5f},h*2,h,color,.13f);
    }
    void cruiser(){
        backdrop(amber);
        label("Slim Cruiser",640,52,49,snow,bold);
        u.beveled({484,191,312,303},21,track,black,steel,black);
        u.rounded({512,211,256,257},10,C(.075f,.036f,.012f,1));
        dial({268,345},224,true,red);
        dial({1012,345},224,false,amber);
        ledSpeed(640,240,67,amber);
        label("MPH",640,319,18,amber);
        u.line({535,351},{745,351},2,C(.35f,.21f,.08f,1));
        label(car.automatic?"AUTO":"MANUAL",596,371,20,amber);
        label(gear,704,358,43,amber,bold);
        label(pressure,640,411,29,amber,bold);
        status(640,516,ice);
        label("THROTTLE",502,588,19,steel);
        bar(570,590,267,16,throttle,amber,18);
    }
    // Four-point glints travel within the illuminated section of a gauge.
    template<class Position>
    void stars(float fill,float thickness,Position position){
        for(int i=0;i<104;i++){
            float seed=glm::fract(i*.618034f+.23f);
            float t=glm::fract(i*.1473f+race.seconds*(.025f+.055f*seed));
            if(t>=fill)continue;
            P pos=position(t,thickness*.32f*std::sin(i*4.13f));
            float shine=.5f+.5f*std::sin(i*2.4f+race.seconds*(3+seed*3));
            float size=(.9f+shine*2.f)*(seed>.76f?1.85f:.68f);
            C tint(1,1,1,.34f+.66f*shine);
            P x(size,0),y(0,size);
            u.poly({pos-x,pos-y*.28f,pos+x,pos+y*.28f},tint);
            u.poly({pos-y,pos-x*.28f,pos+y,pos+x*.28f},tint);
        }
    }
    void sweep(P p,float radius,float start,float extent,float thickness,float fill,C a,C b,C base){
        fill=std::clamp(fill,0.f,1.f);
        u.arc(p,P(radius),start,start+extent,thickness,base);
        u.circle(p+radial(start)*radius,thickness*.5f,base);
        u.circle(p+radial(start+extent)*radius,thickness*.5f,base);
        if(fill<=0) return;
        u.arcGradient(p,P(radius),start,start+extent*fill,thickness,a,glm::mix(a,b,fill));
        u.circle(p+radial(start)*radius,thickness*.5f,a);
        u.circle(p+radial(start+extent*fill)*radius,thickness*.5f,glm::mix(a,b,fill));
        if(model==CarModel::Maelstrom) stars(fill,thickness,[&](float t,float offset){
            return p+radial(start+t*extent)*(radius+offset);
        });
    }
    void indicators(){
        const auto& data=race.instruments[race.index];
        auto mode=driveMode(model,car);
        C active(.18f,.93f,.59f,1);
        u.rounded({39,635,1202,62},24,black);
        // Dipped beam and skid telltales.
        C lamp=race.night?active:steel;
        u.arc({110,666},P(15),-tau*.25f,tau*.25f,3,lamp);
        u.line({110,651},{110,681},3,lamp);
        for(int k=-1;k<=1;k++)u.line({104,663.f+k*9},{83,670.f+k*9},3,lamp);
        label(race.night?"LIGHTS":"DRL",174,654,21,lamp);
        label(driveModeName(mode),359,652,23,snow);
        if(!tractionControlEnabled(mode)){
            u.rounded({499,652,32,13},4,amber);
            u.poly({{502,653},{507,645},{523,645},{528,653}},amber);
            for(float x:{505.f,525.f}){
                u.line({x,668},{x-5,675},3,amber);
                u.line({x-5,675},{x+2,681},3,amber);
                u.line({x+2,681},{x-2,687},3,amber);
            }
            label("TC OFF",579,653,21,amber);
        }
        char text[40];
        snprintf(text,sizeof text,"TRIP   %.2f MI",data.miles);
        label(text,744,653,22,snow);
        if(model!=CarModel::SlimRider){
            snprintf(text,sizeof text,"OIL   %.0f C",double(data.oil));
            label(text,956,653,21,data.oil>=120?amber:ice);
            snprintf(text,sizeof text,"FUEL   %.0f%%",100*data.fuel);
            label(text,1134,653,21,data.fuel<.15?amber:ice);
        }else label("Tap to mirror TV",1082,653,21,ice);
    }
    void rider(){
        const auto& data=race.instruments[race.index];
        C rim(.44f,.47f,.51f,1),scale(.22f,.055f,.07f,1);
        backdrop(red);
        auto face=[&](P p,float r){
            u.circle(p+P(0,7),r+6,C(.07f,.15f,.22f,.18f));
            u.circle(p,r+5,track);
            u.circle(p,r,rim);
            u.circle(p,r-5,black);
        };
        auto pointer=[&](P p,float angle,float radius){
            auto d=radial(angle);
            P n(-d.y,d.x);
            u.poly({p-d*14.f+n*5.f,p+d*radius,p-d*14.f-n*5.f},red);
            u.circle(p,10,snow);
        };
        P left(232,360),right(1048,360),center(640,302);
        face(left,192);face(right,192);
        float start=tau*.38f,range=tau*.70f;
        for(int i=0;i<=40;i++){
            P d=radial(start+range*i/40);
            u.line(left+d*172.f,left+d*(i%5?163.f:151.f),i%5?2:4,snow);
            if(i%5==0){
                char n[8];snprintf(n,sizeof n,"%d",i*5);
                auto q=left+d*126.f;
                label(n,q.x,q.y-14,27,snow,bold);
            }
        }
        label("MPH",232,300,20,ice);
        pointer(left,start+range*std::min(1.f,glm::length(car.velocity)*metersPerSecondToMph/200.f),150);
        ledSpeed(232,416,63,red);
        for(int k=0;k<2;k++){
            bool oil=k==0;
            P p=right+P(0,oil?-4:5);
            float a=(oil?.63f:.37f)*tau,span=(oil?.24f:-.24f)*tau;
            float fill=oil?std::clamp((data.oil-30)/110.f,0.f,1.f):float(data.fuel);
            u.arc(p,P(163),a,a+span,9,scale);
            u.arc(p,P(163),a,a+span*fill,9,oil?amber:red);
            for(int i=0;i<=8;i++){
                auto d=radial(a+span*i/8);
                u.line(p+d*150.f,p+d*(i%4?143.f:134.f),3,snow);
            }
            auto d=radial(a+span*fill);
            u.line(p+100.f*d,p+170.f*d,5,red);
            char val[20];
            if(oil)snprintf(val,sizeof val,"%.0f C",double(data.oil));
            else snprintf(val,sizeof val,"%.0f%%",100*data.fuel);
            label(oil?"OIL":"FUEL",1048,oil?263:433,19,ice);
            label(val,1048,oil?286:379,39,snow,bold);
        }
        u.line({956,355},{1140,355},2,rim);
        face(center,254);
        int marks=int(std::ceil(engine.torqueCurve.back().rpm/1000));
        float limit=marks*1000.f;
        start=tau*.42f;range=tau*.66f;
        sweep(center,227,start,range,24,car.rpm/limit,C(.48f,.035f,.06f,1),red,scale);
        u.arc(center,P(244),start+range*engine.upshiftRpm/limit,start+range,5,red);
        for(int i=0;i<=marks*5;i++){
            auto d=radial(start+range*i/(5*marks));
            u.line(center+d*209.f,center+d*(i%5?201.f:191.f),i%5?2:4,snow);
            if(i%5==0){
                auto q=center+d*164.f;
                char n[8];snprintf(n,sizeof n,"%d",i/5);
                label(n,q.x,q.y-19,36,snow,bold);
            }
        }

        pointer(center,start+range*std::min(1.f,car.rpm/limit),196);
        u.rounded({583,182,114,70},10,black);
        label("SlimRider",640,180,33,snow,bold);
        label("RPM x 1000",640,227,18,ice);
        label(gear,640,337,95,snow,bold);
        label(car.automatic?"AUTO":"MANUAL",640,442,19,ice);
        label(rpm,640,477,31,snow,bold);
        if(car.brakeLights || car.clutchDisengaged || race.recovery.falling())status(640,570,ice);
        else label(pressure,640,572,25,snow,bold);
    }
    void gale(){
        u.gradient({0,0,1280,720},snow,C(.72f,.82f,.92f,1));
        u.text("Gale",{74,40},71,navy,bold);
        u.text(engine.name,{218,73},26,blue);
        status(1070,72,blue);
        auto point=[](float t){return P(72+1136*t,162+156*std::pow(1-t,5.f));};
        int marks=int(std::ceil(engine.torqueCurve.back().rpm/1000));
        float limit=marks*1000.f;
        float fill=std::clamp(car.rpm/limit,0.f,1.f);
        for(int i=0;i<100;i++){
            float t=i*.01f;
            P p=point(t),q=point(t+.009f),h(0,43);
            C color=t*limit>=engine.upshiftRpm?red:glm::mix(blue,purple,t);
            u.poly({p,q,q+h,p+h},t<fill?color:glm::mix(color,snow,.76f));
        }
        stars(fill,43,[&](float t,float offset){return point(t)+P(0,21.5f+offset);});
        for(int i=0;i<=marks;i++){
            auto p=point(float(i)/marks);
            char n[6];snprintf(n,sizeof n,"%d",i);
            label(n,p.x,p.y+50,32,navy,bold);
        }
        label(speed,574,261,190,navy,UiFont::SpectralSpeed);
        label("MPH",575,446,31,blue,bold);
        u.line({832,282},{832,490},2,steel);
        label(gear,1014,254,167,navy,bold);
        label(car.automatic?"AUTO":"MANUAL",1014,447,26,blue);
        label(rpm,178,369,57,navy,bold);
        label("RPM",178,439,22,blue);
        u.roundedGradient({70,533,1140,78},20,navy,C(.05f,.19f,.4f,1),true);
        u.text("THROTTLE",{106,559},22,snow);
        bar(260,559,393,27,throttle,cyan,24);
        label(pressure,806,555,30,snow,bold);
        label(car.brakeLights?"BRAKE":"70% REAR",1080,555,30,car.brakeLights?red:ice,bold);
    }
    void maelstrom(){
        bool ev=electricOnly(model,car),jet=isTurbine(model,car.setup.engine);
        u.gradient({0,0,1280,720},C(.065f,.086f,.14f,1),black);
        P p(640,392);
        // Join a round crown to the lower panel, like the TV instrument.
        for(int edge:{4,0}){
            float e=float(edge);
            C color=edge?ice:black;
            P prev=p-P(365+e,0);
            for(int i=1;i<=80;++i){
                auto next=p+radial(tau*(.5f+i/160.f))*(365+e);
                u.poly({p,prev,next},color);
                prev=next;
            }
            u.rounded({38-e,265-e,1204+2*e,339+2*e},62+e,color);
        }
        float hp=car.electricHorsepower;
        sweep(p,327,tau*.5f,tau*.5f,19,hp/(2*maelstromMotorHp),blue,purple,track);
        sweep(p,284,tau*.5f,tau*.5f,35,ev?0.f:revs,C(.8f,.03f,.18f,1),C(1,.4f,.32f,1),track);
        label("Maelstrom",640,191,52,snow,bold);
        label(speed,640,251,154,snow,UiFont::SpectralSpeed);
        label("MPH",640,393,23,ice);
        label(jet?"GAS RPM":"ENGINE RPM",167,302,22,red);
        label(ev?"OFF":rpm,167,331,63,snow,bold);
        char power[16];snprintf(power,sizeof power,"%.0f",double(hp));
        label("ELECTRIC HP",1113,302,22,cyan);
        label(power,1113,331,63,snow,bold);
        u.line({260,465},{1020,465},2,track);
        label(gear,640,480,66,snow,bold);
        label(ev?"ELECTRIC":jet?"HYBRID":car.automatic?"AUTO":"MANUAL",640,558,19,ice);
        label("THROTTLE",379,493,20,ice);
        u.rounded({283,538,192,9},4,track);
        u.roundedGradient({283,538,192*throttle,9},4,blue,purple,true);
        if(car.brakeLights || car.clutchDisengaged || race.recovery.falling())status(901,515,cyan);
        else{
            label(jet?"SPOOL":"ACCELERATION",901,493,20,ice);
            char spool[16];snprintf(spool,sizeof spool,"%.0f%%",100.*car.turbineSpool);
            label(jet?spool:pressure,901,523,31,snow,bold);
        }
    }
    void draw(){
        switch(model){
            case CarModel::Gale:gale();break;
            case CarModel::SlimRider:rider();break;
            case CarModel::SlimCruiser:cruiser();break;
            case CarModel::Maelstrom:maelstrom();break;
        }
        indicators();
    }
};
