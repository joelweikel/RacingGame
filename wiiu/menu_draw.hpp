#pragma once
void menuOverlay(UiDraw& u,const Garage& g){
    auto model=cars[g.selected].model;
    auto& spec=carSpec(model);
    auto& engine=engineSpec(model,g.setup().engine);
    auto page=g.page;
    float t=g.clock;
    float pulse=.5f+.5f*std::sin(t*4);
    // A translucent sweep leaves the showroom visible behind the controls.
    u.roundedGradient({0,0,680,720},0,C(.94f,.98f,1,1),C(.75f,.9f,1,0),true);
    for(int i=0;i<32;i++){
        P p{float(i*283%1280),720*glm::fract(i*.137f-t*(.013f+.002f*(i%6)))};
        u.circle(p,1.5f+i%3,C(.77f,.93f,1,.22f+.15f*std::sin(t+i)));
    }
    auto panel=[&](UiBox box){
        u.rounded({box.x,box.y+5,box.w,box.h},16,C(0,0,0,.21f));
        u.beveled(box,16,C(.15f,.19f,.25f,.96f),C(.025f,.043f,.08f,.97f),C(.52f,.6f,.7f,1),navy);
    };
    bool home=page==Page::Main;
    if(home){
        u.text("MMORP",{66,68},151,navy,bold);
        u.text("RACER",{70,180},111,blue,bold);
    }else{
        const char* heading=page==Page::Cars?"Choose a car":page==Page::Maps?"Choose a map":page==Page::Garage?"Garage":"Controls";
        u.text(heading,{62,49},75,navy,bold);
        panel({1088,43,125,41});
        centerText(u,"B   Back",1150,51,20,snow);
    }
    auto button=[&](int i,float y,float h,const char* name,const char* value=""){
        bool on=i==g.row;
        float slide=1-glm::smoothstep(0.f,.24f,g.age-i*.023f);
        float x=66-56*slide+(on?7:0);
        UiBox b{x,y,440,h};
        if(on){
            u.bloom({x-10,y-12,460,h+24},C(.09f,.53f,1,.54f));
            u.beveled(b,15,C(.15f,.56f,1,1),C(.03f,.2f,.62f,1),snow,blue);
            u.bloom({x+24,y,392,6},C(.54f,.89f,1,.3f+.25f*pulse));
            float sweep=glm::fract(t*.43f)*380;
            u.bloom({x+12+sweep,y,36,3},C(.75f,.96f,1,.72f));
        }else panel(b);
        float mid=y+h/2;
        float size=h>60?34:26;
        if(home){
            P p{x+39,mid};
            if(!i) u.poly({p+P(-8,-13),p+P(13,0),p+P(-8,13)},snow);
            if(i==1) {
                u.rounded({p.x-16,p.y-4,32,13},4,snow);
                u.poly({p+P(-14,-3),p+P(-8,-12),p+P(8,-12),p+P(14,-3)},snow);
                for(int s:{-1,1})u.circle(p+P(s*10,8),4,snow);
            }
            if(i==2) for(int j=-1;j<=1;j++){
                u.line(p+P(-14,9*j),p+P(14,9*j),2,snow);
                u.circle(p+P(j?6:-6,9*j),4,snow);
            }
        }
        u.text(name,{x+(home?74:22),mid-size*.61f},size,snow,bold);
        float vx=x+392-u.measure(value,20);
        u.text(value,{vx,mid-12},20,on?snow:ice);
        P tip{x+413+(on?4*pulse:0),mid};
        for(int sign:{-1,1}) u.line(tip,tip+P(-7,sign*8),2.5f,on?snow:ice);
        return x;
    };
    if(home){
        button(0,327,72,"Play");
        button(1,415,72,"Garage");
        button(2,503,72,"Controls");
        button(3,591,72,"Multiplayer","Red Mesa Dragway");
    }else if(page==Page::Cars){
        for(int i=0;i<int(carModelCount);i++)
            button(i,174+92*i,76,carSpec(cars[i].model).name.data(),i==0||i==3?"Joeltech":"Slim Motorsports");
    }else if(page==Page::Maps){
        for(int i=0;i<int(std::size(maps));i++)button(i,155+85*i,70,maps[i].name);
    }else if(page==Page::Garage){
        constexpr const char* names[]={"Red","Green","Blue","Hood intake","Splitter","Wing","Engine","Choose track"};
        auto rgb=g.paint();
        for(int i=0;i<8;i++){
            char val[48]{};
            if(i<3) snprintf(val,sizeof val,"%d",rgb[i]);
            else if(i<6) snprintf(val,sizeof val,"%s",g.setup().*Garage::toggles[i-3]?"On":"Off");
            else if(i==6) snprintf(val,sizeof val,"%s",engine.name.data());
            float y=143+i*60;
            float x=button(i,y,51,names[i],val);
            if(i<3){
                C channel(.18f,.24f,.32f,1);channel[i]=1;
                u.roundedGradient({x+110,y+21,220,9},4,navy,channel,true);
                u.circle({x+110+220*rgb[i]/255.f,y+25},9,snow);
            }
        }
    }else{
        panel({64,145,450,467});
        const char* rows[]={"ZR / ZL    Accelerate / reverse","Y    Brake        B    E-brake","L / R    Manual shifts","Minus    Auto / manual","Left stick click    Clutch","Right stick click    Drive mode","Right stick    Orbit camera","A    Reset        X    Change car","Plus    Pause","Tap GamePad    Dash / TV"};
        for(int i=0;i<10;i++)u.text(rows[i],{90,163.f+i*44},24,snow);
    }
    panel({710,575,498,84});
    u.text(spec.name,{735,589},44,snow,bold);
    char mass[32];
    snprintf(mass,sizeof mass,"%d kg    %s",int(spec.mass),model==CarModel::SlimRider?"RWD":"AWD");
    u.text(mass,{985,603},23,ice);
    const char* hint=home?"A   Select":page==Page::Garage?"Left / Right   Adjust      X   Reset paint      +   Tracks":page==Page::Maps?"A   Start race":page==Page::Cars?"A   Customize":"B   Back";
    panel({65,644,u.measure(hint,19)+44,42});
    u.text(hint,{87,653},19,snow);
}
