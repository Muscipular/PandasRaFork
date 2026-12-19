// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "hundredspear.hpp"

#include <config/core.hpp>

#include "map/pc.hpp"
#include "map/status.hpp"

SkillHundredSpear::SkillHundredSpear() : SkillImplRecursiveDamageSplash(RK_HUNDREDSPEAR) {
}

void SkillHundredSpear::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_change *sc = status_get_sc(src);
	const map_session_data* sd = BL_CAST(BL_PC, src);

	const int32 spiral = pc_checkskill(sd, LK_SPIRALPIERCE);
	if (sc && sc->hasSCE(SC_DRAGONIC_AURA))
		skillratio += -100 + 700 + 350 * skill_lv + 25 * spiral;
	else
		skillratio += -100 + 600 + 200 * skill_lv + 50 * spiral;
	RE_LVL_DMOD(100);
}
