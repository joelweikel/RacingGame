#pragma once

enum class Page { Main, Cars, Garage, Maps, Controls, Drive };

struct Garage {
    float clock=0,age=0;
    Page page=Page::Main;
    int row=0,selected=0,course=0;
    std::array<CarSetup,carModelCount> setups{};
    float yaw=2.38f,pitch=.26f,repeat=0;
    int lastDirection=0;
    bool fromGarage=false;
    bool localMode=false;

    static constexpr bool CarSetup::* toggles[]={&CarSetup::hoodIntake,&CarSetup::splitter,&CarSetup::wing};
    CarSetup& setup() {return setups[selected];}
    const CarSetup& setup() const {return setups[selected];}
    glm::ivec3 paint() const {
        return setup().paint.r<0 ? glm::ivec3(glm::round(cars[selected].paint*255.f)) : setup().paint;
    }

    void open(Page next,int focus=0)
    {
        age=0;
        page=next;
        row=focus;
        lastDirection=0;
    }

    void update(const Buttons& input,float dt)
    {
        clock+=dt; age+=dt;
        if(page==Page::Drive) return;
        if(input.pressed & VPAD_BUTTON_B) {
            switch(page) {
            case Page::Controls: open(Page::Main,2); break;
            case Page::Maps: if(fromGarage) open(Page::Garage,7); else open(Page::Main); break;
            case Page::Garage: open(Page::Cars,selected); break;
            case Page::Cars: open(Page::Main,1); break;
            default: break;
            }
            return;
        }
        bool confirm=input.pressed & VPAD_BUTTON_A;
        if(page==Page::Controls) {
            if(confirm) open(Page::Main,2);
            return;
        }
        yaw-=stick(input.look.x)*dt*2.5f;
        pitch=std::clamp(pitch-stick(input.look.y)*dt,.06f,1.32f);
        int x=bool((input.held|input.pressed)&VPAD_BUTTON_RIGHT)-bool((input.held|input.pressed)&VPAD_BUTTON_LEFT);
        int y=bool((input.held|input.pressed)&VPAD_BUTTON_DOWN)-bool((input.held|input.pressed)&VPAD_BUTTON_UP);
        if(!x) x=(input.axis>.58f)-(input.axis<-.58f);
        if(!y) y=(input.vertical<-.58f)-(input.vertical>.58f);
        int direction=y?2*y:x;
        repeat-=dt;
        bool fresh=direction!=lastDirection;
        lastDirection=direction;
        bool channel=page==Page::Garage && row<3;
        if(!fresh && repeat>0) x=y=0;
        else repeat=fresh?.31f:(channel && x?.026f:.14f);
        int count=page==Page::Garage?8:page==Page::Cars?int(carModelCount):
                  page==Page::Maps?int(std::size(maps)):4;
        if(page!=Page::Garage && !y) y=x;
        row=(row+y+count)%count;
        if(page==Page::Main) {
            if(confirm) {
                if(row==0) { localMode=false; fromGarage=false; open(Page::Maps,course); }
                else if(row==1) { localMode=false; open(Page::Cars,selected); }
                else if(row==2) open(Page::Controls);
                else { localMode=true; fromGarage=false; open(Page::Drive); }
            }
        } else if(page==Page::Cars) {
            selected=row;
            if(confirm) open(Page::Garage);
        } else if(page==Page::Maps) {
            course=row;
            if(confirm) open(Page::Drive);
        } else {
            if(input.pressed&VPAD_BUTTON_X) setup().paint=glm::ivec3(-1);
            if((input.pressed&VPAD_BUTTON_PLUS) || (row==7 && confirm)) {
                fromGarage=true;
                open(Page::Maps,course);
                return;
            }
            if(y || (!x && !confirm)) return;
            if(row<3 && x) {
                auto rgb=paint();
                rgb[row]=std::clamp(rgb[row]+x*(fresh?1:4),0,255);
                setup().paint=rgb;
            } else if(row>=3 && row<=5) {
                auto& flag=setup().*toggles[row-3];
                flag=x?x>0:!flag;
            } else if(row==6) {
                auto choices=engineChoices(cars[selected].model);
                int current=std::find(choices.begin(),choices.end(),setup().engine)-choices.begin();
                int n=int(choices.size());
                setup().engine=choices[(current+n+(x<0?-1:1))%n];
            }
        }
    }
};
