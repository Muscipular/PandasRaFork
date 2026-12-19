// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "shieldchain.hpp"

#include <config/core.hpp>

#include "map/pc.hpp"
#include "map/status.hpp"

SkillShieldChain::SkillShieldChain() : WeaponSkillImpl(PA_SHIELDCHAIN) {
}

void SkillShieldChain::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_change *sc = status_get_sc(src);

#ifdef RENEWAL
	const map_session_data* sd = BL_CAST( BL_PC, src );

	if (sc && sc->hasSCE(SC_SHIELD_POWER))
		skillratio += -100 + 400 + 250 * skill_lv + 15 * pc_checkskill(sd, IG_SHIELD_MASTERY);
	else
		skillratio += -100 + 300 + 200 * skill_lv;

	if( sd != nullptr ){
		int16 index = sd->equip_index[EQI_HAND_L];

		// Damage affected by the shield's weight and refine.
		if( index >= 0 && sd->inventory_data[index] != nullptr && sd->inventory_data[index]->type == IT_ARMOR ){
			skillratio += sd->inventory_data[index]->weight / 10 + 4 * sd->inventory.u.items_inventory[index].refine;
		}

	}

	RE_LVL_DMOD(100);
#else
	skillratio += 30 * skill_lv;
	if (sc && sc->getSCE(SC_SHIELD_POWER))
		skillratio += skillratio * 50 / 100;
#endif
}
