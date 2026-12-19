// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "lunaticcarrotbeat.hpp"
#include "summoner_bonus.hpp"

#include <config/core.hpp>

#include "map/pc.hpp"
#include "map/status.hpp"

// SU_LUNATICCARROTBEAT
SkillLunaticCarrotBeat::SkillLunaticCarrotBeat() : SkillImplRecursiveDamageSplash(SU_LUNATICCARROTBEAT) {
}

void SkillLunaticCarrotBeat::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_data* sstatus = status_get_status_data(*src);
	const map_session_data* sd = BL_CAST(BL_PC, src);

	skillratio += 100 + 100 * skill_lv;
	if (status_get_lv(src) > 99)
		skillratio += 5 * sstatus->str;
	skillratio += skillratio * summoner_life_bonus(sd) / 100;
	RE_LVL_DMOD(100);
}

void SkillLunaticCarrotBeat::castendDamageId(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32& flag) const {
	if (!(flag & 1)) {
		map_session_data* sd = BL_CAST(BL_PC, src);

		if (sd && summoner_consume_material(sd, ITEMID_CARROT)) {
			SkillLunaticCarrotBeat2 lunatic2;
			lunatic2.castendDamageId(src, target, skill_lv, tick, flag);
			return;
		}
	}
	SkillImplRecursiveDamageSplash::castendDamageId(src, target, skill_lv, tick, flag);
}


// SU_LUNATICCARROTBEAT2
SkillLunaticCarrotBeat2::SkillLunaticCarrotBeat2() : SkillImplRecursiveDamageSplash(SU_LUNATICCARROTBEAT2) {
}

void SkillLunaticCarrotBeat2::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const status_data* sstatus = status_get_status_data(*src);
	const map_session_data* sd = BL_CAST(BL_PC, src);

	skillratio += 100 + 100 * skill_lv;
	if (status_get_lv(src) > 99)
		skillratio += 5 * sstatus->str;
	skillratio += skillratio * summoner_life_bonus(sd) / 100;
	RE_LVL_DMOD(100);
}

void SkillLunaticCarrotBeat2::applyAdditionalEffects(block_list *src, block_list *target, uint16 skill_lv, t_tick tick, int32 attack_type, enum damage_lv dmg_lv) const {
	sc_start(src, target, SC_STUN, 20, skill_lv, skill_get_time2(getSkillId(), skill_lv));
}

