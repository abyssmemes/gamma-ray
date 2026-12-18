#include "GammaPlayAction.h"
#include "ActorCondition.h"
#include "WeaponMagazined.h"

static const char* GammaAction(const GammaPlay::Intent& in,GammaPlay::Reply& out){
    using Action=GammaPlay::Action;
    if(!g_pGameLevel||in.id>=65535||!_valid(in.scalar))return "Invalid command";
    auto* o=Level().Objects.net_Find(u16(in.id));
    if(!o||o->getDestroy())return "Object is not online";
    auto* actor=smart_cast<CActor*>(o);
    switch(in.action){
    case Action::Player:{
        if(!actor)return "No active player";
        const auto& c=actor->conditions();
        sprintf_s(out.text,"%.9g|%.9g|%.9g|%.9g|%u|%s",actor->GetfHealth(),c.GetPower(),c.GetSatiety(),
                  c.GetRadiation(),actor->get_money(),actor->g_Alive()?"true":"false");
        return nullptr;
    }
    case Action::Wallet:{
        if(!actor)return "No active player";
        const long long total=static_cast<long long>(actor->get_money())+in.value;
        if(total<0||total>2147483647)return "Insufficient funds or wallet limit";
        actor->set_money(u32(total),true);
        sprintf_s(out.text,"%u",actor->get_money());
        return nullptr;
    }
    case Action::Inventory:{
        auto* owner=smart_cast<CInventoryOwner*>(o);
        if(!owner||in.value<0||in.value>65535)return "Invalid inventory";
        const auto& items=owner->inventory().m_all;
        unsigned first=unsigned(in.value);
        int used=sprintf_s(out.text,"%u|%u",unsigned(items.size()),first);
        for(unsigned i=first;i<items.size()&&i<first+16;++i){
            if(!items[i])return "Missing inventory item";
            auto& obj=items[i]->object();
            const char* section=*obj.cNameSect();
            if(!section||strlen(section)>100||strchr(section,'|'))return "Invalid inventory section";
            used+=sprintf_s(out.text+used,sizeof(out.text)-used,"|%u|%s",unsigned(obj.ID()),section);
        }
        return nullptr;
    }
    case Action::Health:{
        auto* entity=smart_cast<CEntityAlive*>(o);
        if(!entity||!entity->g_Alive()||in.scalar< -1||in.scalar>1)return "Invalid health change";
        float target=entity->GetfHealth()+in.scalar;
        clamp(target,-.01f,1.f);
        entity->SetfHealth(target);
        sprintf_s(out.text,"%.9g",entity->GetfHealth());
        return nullptr;
    }
    case Action::Item:{
        auto* item=smart_cast<CInventoryItem*>(o);
        if(!item||in.scalar>1||(in.scalar<0&&in.scalar!=-1))return "Invalid inventory item";
        if(in.scalar>=0)item->ChangeCondition(in.scalar-item->GetCondition());
        sprintf_s(out.text,"%d|%s|%.9g|%u|%.9g|%s",o->H_Parent()?int(o->H_Parent()->ID()):-1,
                  *o->cNameSect(),item->GetCondition(),item->Cost(),item->Weight(),item->IsQuestItem()?"true":"false");
        return nullptr;
    }
    case Action::Magazine:{
        auto* gun=smart_cast<CWeaponMagazined*>(o);
        if(!gun||gun->IsGrenadeMode()||gun->GetAmmoMagSize()<=0)return "Expected a firearm in normal mode";
        if(in.value< -1||in.value>gun->GetAmmoMagSize())return "Magazine overflow";
        if(in.value>=0)gun->SetAmmoElapsed(in.value);
        sprintf_s(out.text,"%d|%d|%u|%.9g",gun->GetAmmoElapsed(),gun->GetAmmoMagSize(),
                  unsigned(gun->GetAmmoType()),gun->GetCondition());
        return nullptr;
    }
    case Action::Active:
    case Action::Trigger:{
        if(!actor)return "No active player";
        auto* gun=smart_cast<CWeaponMagazined*>(actor->inventory().ActiveItem());
        if(in.action==Action::Active){
            if(!gun)strcpy_s(out.text,"-1|-1|false");
            else sprintf_s(out.text,"%u|%u|%s",unsigned(gun->ID()),gun->GetState(),
                           gun->GetState()==0&&gun->GetAmmoElapsed()>0?"true":"false");
            return nullptr;
        }
        if(!gun||gun->GetState()!=0)return "No ready firearm";
        if(actor!=smart_cast<CActor*>(Level().CurrentControlEntity()))return "No player control";
        const unsigned id=gun->ID();
        if(const char* error=GammaTrigger(in.value))return error;
        sprintf_s(out.text,"%u",id);
        return nullptr;
    }
    default:return "Unknown action";
    }
}
