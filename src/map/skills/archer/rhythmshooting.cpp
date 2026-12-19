// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "rhythmshooting.hpp"

#include <config/core.hpp>

#include "map/clif.hpp"
#include "map/pc.hpp"
#include "map/status.hpp"

SkillRhythmShooting::SkillRhythmShooting() : WeaponSkillImpl(TR_RHYTHMSHOOTING) {
}

void SkillRhythmShooting::castendDamageId(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32& flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);
	WeaponSkillImpl::castendDamageId(src, target, skill_lv, tick, flag);
}

void SkillRhythmShooting::calculateSkillRatio(const Damage* wd, const block_list* src, const block_list* target, uint16 skill_lv, int32& skillratio, int32 mflag) const {
	const map_session_data* sd = BL_CAST(BL_PC, src);
	const status_change* tsc = status_get_sc(target);
	const status_data* sstatus = status_get_status_data(*src);
	const bool marked = tsc && tsc->hasSCE(SC_SOUNDBLEND);

	skillratio += -100 + 550 + 950 * skill_lv;

	skillratio += (marked ? 7 : 5) * sstatus->con * pc_checkskill(sd, TR_STAGE_MANNER);
	if (marked)
		skillratio += 300 + 100 * skill_lv;

	RE_LVL_DMOD(100);
}
