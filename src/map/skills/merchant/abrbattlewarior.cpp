// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "abrbattlewarior.hpp"

#include "map/clif.hpp"
#include "map/mob.hpp"
#include "map/status.hpp"

SkillAbrBattleWarrior::SkillAbrBattleWarrior() : SkillImpl(MT_SUMMON_ABR_BATTLE_WARIOR) {
}

void SkillAbrBattleWarrior::castendNoDamageId(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32& flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);

	mob_data *md = mob_once_spawn_sub(src, src->m, src->x, src->y, "--ja--", MOBID_ABR_BATTLE_WARIOR, "", SZ_SMALL, AI_ABR);

	if (md) {
		md->master_id = src->id;
		md->special_state.ai = AI_ABR;

		if (md->deletetimer != INVALID_TIMER)
			delete_timer(md->deletetimer, mob_timer_delete);
		md->deletetimer = add_timer(gettick() + skill_get_time(getSkillId(), skill_lv), mob_timer_delete, md->id, 0);
		const int32 id = md->id;
		if (mob_spawn(md) == 0 && map_id2md(id) == md && !status_isdead(*md))
			sc_start2(src, src, skill_get_sc(getSkillId()), 100, skill_lv, id, skill_get_time(getSkillId(), skill_lv));
	}
}
