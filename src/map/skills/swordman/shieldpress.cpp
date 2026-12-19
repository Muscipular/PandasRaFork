// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "shieldpress.hpp"

#include <config/core.hpp>

#include "map/pc.hpp"
#include "map/status.hpp"

SkillShieldPress::SkillShieldPress() : WeaponSkillImpl(LG_SHIELDPRESS) {
}

void SkillShieldPress::calculateSkillRatio(const Damage* wd, const block_list* src, const block_list* target, uint16 skill_lv, int32& skillratio, int32 mflag) const {
	const map_session_data* sd = BL_CAST(BL_PC, src);
	const status_change* sc = status_get_sc(src);

	const bool empowered = sc && sc->hasSCE(SC_SHIELD_POWER);
	skillratio += -100 + (empowered ? 260 + 15 * pc_checkskill(sd, IG_SHIELD_MASTERY) : 200) * skill_lv;
	if (sd)
		skillratio += sd->status.str;

	if (sd && !empowered) {
		int16 index = sd->equip_index[EQI_HAND_L];
		if (index >= 0 && sd->inventory_data[index] && sd->inventory_data[index]->type == IT_ARMOR) {
			skillratio += sd->inventory_data[index]->weight / 10;
		}
	}
	RE_LVL_DMOD(100);
}
