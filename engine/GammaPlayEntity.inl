// Copy components of one live object at the completed tick boundary.
// One object can simultaneously be a weapon, an inventory item and a shell.
#include "InventoryOwner.h"
#include "InventoryBox.h"
#include "WeaponAmmo.h"
#include "CustomOutfit.h"
#include "Artefact.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/monsters/basemonster/base_monster.h"
static bool GammaPlayEntity(unsigned id,unsigned first,GammaPlay::Entity* data){
    if(!g_pGameLevel||!data||id>=65535||first>=65535)return false;
    auto* o=Level().Objects.net_Find(u16(id));
    if(!o||o->getDestroy())return false;
    auto& out=*data;
    out=GammaPlay::Entity{};
    out.id=id;out.first=first;out.active=-1;out.frame=Device.dwFrame;
    out.parent=o->H_Parent()?o->H_Parent()->ID():65535;
    const auto& p=o->Position();
    out.x=p.x;out.y=p.y;out.z=-p.z;
    strncpy_s(out.section,*o->cNameSect(),_TRUNCATE);
    if(auto* living=smart_cast<CEntityAlive*>(o)){
        out.features|=GammaPlay::Living;
        out.health=living->GetfHealth();out.team=living->g_Team();out.alive=!!living->g_Alive();
        if(smart_cast<CActor*>(o))out.features|=GammaPlay::Actor;
        if(smart_cast<CAI_Stalker*>(o))out.features|=GammaPlay::Stalker;
        if(smart_cast<CBaseMonster*>(o))out.features|=GammaPlay::Monster;
    }
    if(auto* owner=smart_cast<CInventoryOwner*>(o)){
        out.features|=GammaPlay::Owner;
        out.money=owner->get_money();
        const auto& inv=owner->inventory();
        if(auto* active=inv.ActiveItem())out.active=active->object().ID();
        out.total=unsigned(inv.m_all.size());
        for(unsigned i=first;i<out.total&&out.count<64;++i)
            out.contents[out.count++]=inv.m_all[i]->object().ID();
    }else if(auto* box=smart_cast<CInventoryBox*>(o)){
        out.features|=GammaPlay::Container;
        out.total=unsigned(box->m_items.size());
        for(unsigned i=first;i<out.total&&out.count<64;++i)
            out.contents[out.count++]=box->m_items[i];
    }
    if(auto* item=smart_cast<CInventoryItem*>(o)){
        out.features|=GammaPlay::Item;
        out.weight=item->Weight();out.condition=item->GetCondition();
        out.cost=item->Cost();out.quest=!!item->IsQuestItem();
        if(auto* weapon=smart_cast<CWeapon*>(o)){
            out.features|=GammaPlay::Weapon;
            out.loaded=weapon->GetAmmoElapsed();out.capacity=weapon->GetAmmoMagSize();out.ammoType=weapon->GetAmmoType();
        }else if(auto* ammo=smart_cast<CWeaponAmmo*>(o)){
            out.features|=GammaPlay::Ammo;
            out.loaded=ammo->m_boxCurr;out.capacity=ammo->m_boxSize;
        }
        if(smart_cast<CCustomOutfit*>(o))out.features|=GammaPlay::Outfit;
        if(smart_cast<CArtefact*>(o))out.features|=GammaPlay::Artifact;
    }
    auto* holder=smart_cast<CPhysicsShellHolder*>(o);
    if(holder&&holder->PPhysicsShell())out.features|=GammaPlay::Physics;
    return true;
}
