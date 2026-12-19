// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "swirlingpetal.hpp"

#include <config/core.hpp>

#include "map/pc.hpp"
#include "map/status.hpp"

SkillSwirlingPetal::SkillSwirlingPetal() : SkillImplRecursiveDamageSplash(KO_HUUMARANKA) {
}

void SkillSwirlingPetal::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_data* sstatus = status_get_status_data(*src);
	const map_session_data* sd = BL_CAST(BL_PC, src);

	skillratio += -100 + 150 * skill_lv + 5 * sstatus->str + (sd ? pc_checkskill(sd,NJ_HUUMA) * 100 : 0);
	RE_LVL_DMOD(100);
}
