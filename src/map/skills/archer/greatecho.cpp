// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "greatecho.hpp"

#include <config/core.hpp>

#include "map/battle.hpp"
#include "map/map.hpp"
#include "map/pc.hpp"
#include "map/pc_groups.hpp"
#include "map/status.hpp"

SkillGreatEcho::SkillGreatEcho() : WeaponSkillImpl(WM_GREAT_ECHO) {
}

void SkillGreatEcho::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	const map_session_data* sd = BL_CAST(BL_PC, src);

	skillratio += -100 + 250 + 500 * skill_lv;
	if (sd) {
		skillratio += pc_checkskill(sd, WM_LESSON) * 50; // !TODO: Confirm bonus
		if (wd->miscflag & SKILL_ALTDMG_FLAG)
			skillratio *= 2;
	}
	RE_LVL_DMOD(100);
}

void SkillGreatEcho::castendPos2(block_list* src, int32 x, int32 y, uint16 skill_lv, t_tick tick, int32& flag) const {
	int32 attack_flag = (flag & ~SKILL_ALTDMG_FLAG) | BCT_ENEMY | 1;
	if (auto* sd = BL_CAST(BL_PC, src)) {
		if (!battle_config.player_skill_partner_check || pc_has_permission(sd, PC_PERM_SKILL_UNCONDITIONAL)) {
			attack_flag |= SKILL_ALTDMG_FLAG;
		} else {
			int32 partners[MAX_PARTY] = {};
			int32 count = 0;
			map_foreachinallrange(skill_check_condition_char_sub, sd, 9, BL_PC, src, &count, partners, getSkillId());

			// 施放完成后只扣一名搭档的 SP，所有目标共享本次扣费结果。
			const int32 cost = skill_get_sp(getSkillId(), skill_lv) / 2;
			for (int32 i = 0; i < count; ++i) {
				auto* partner = map_id2sd(partners[i]);
				if (partner && status_charge(partner, 0, cost) == cost) {
					attack_flag |= SKILL_ALTDMG_FLAG;
					break;
				}
			}
		}
	}

	const int32 splash = skill_get_splash(getSkillId(), skill_lv);
	map_foreachinarea(skill_area_sub, src->m, x - splash, y - splash, x + splash, y + splash, BL_CHAR,
		src, getSkillId(), skill_lv, tick, attack_flag, skill_castend_damage_id);
}
