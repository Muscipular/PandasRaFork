// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "spiralpiercemax.hpp"

#include <config/core.hpp>

#include "map/clif.hpp"
#include "map/mob.hpp"
#include "map/pc.hpp"
#include "map/status.hpp"

SkillSpiralPierceMax::SkillSpiralPierceMax() : WeaponSkillImpl(HN_SPIRAL_PIERCE_MAX) {
}

void SkillSpiralPierceMax::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_data* sstatus = status_get_status_data(*src);
	const map_session_data* sd = BL_CAST( BL_PC, src );

	int32 level_ratio = (1500 + 3 * pc_checkskill(sd, HN_SELFSTUDY_TATICS)) * skill_lv;
	switch (status_get_size(target)){
		case SZ_SMALL:
			level_ratio = level_ratio * 150 / 100;
			break;
		case SZ_MEDIUM:
			level_ratio = level_ratio * 130 / 100;
			break;
		case SZ_BIG:
			level_ratio = level_ratio * 120 / 100;
			break;
	}
	skillratio += -100 + 1000 + level_ratio + 3 * sstatus->pow;
	RE_LVL_DMOD(100);
}

void SkillSpiralPierceMax::castendDamageId(block_list *src, block_list *target, uint16 skill_lv, t_tick tick, int32& flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);
	WeaponSkillImpl::castendDamageId(src, target, skill_lv, tick, flag);
}
