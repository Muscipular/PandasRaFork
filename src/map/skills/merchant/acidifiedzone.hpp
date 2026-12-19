// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#pragma once

#include <config/core.hpp>

#include "map/status.hpp"

// 四系共用半个百分点精度，等级修正后再截断。
inline int32 acidified_zone_ratio(const block_list* src, const block_list* target, uint16 skill_lv, int32 base, bool ground) {
	const int32 pow = status_get_status_data(*src)->pow;
	int32 skillratio = (base - 100) * 2;

	if (ground) {
		skillratio += 125 * skill_lv + 3 * pow;
	} else if (const auto* sc = status_get_sc(src); sc && sc->hasSCE(SC_RESEARCHREPORT)) {
		const auto race = status_get_status_data(*target)->race;
		skillratio += 1200 * skill_lv + (race == RC_FORMLESS || race == RC_PLANT ? 27 : 18) * pow;
	} else {
		skillratio += 800 * skill_lv + 12 * pow;
	}
	RE_LVL_DMOD(100);
	return skillratio / 2;
}
