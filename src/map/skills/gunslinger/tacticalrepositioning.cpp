// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "tacticalrepositioning.hpp"

#include "map/clif.hpp"
#include "map/map.hpp"
#include "map/path.hpp"
#include "map/pc.hpp"
#include "map/skill.hpp"
#include "map/status.hpp"
#include "map/unit.hpp"

SkillTacticalRepositioning::SkillTacticalRepositioning() : SkillImpl(NW_TACTICAL_REPOSITIONING) {
}

void SkillTacticalRepositioning::castendPos2(block_list* src, int32 x, int32 y, uint16 skill_lv, t_tick tick, int32& flag) const {
	map_session_data* sd = BL_CAST(BL_PC, src);
	status_change* sc = status_get_sc(src);

	if (sc == nullptr || !sc->hasSCE(SC_INTENSIVE_AIM) || !sc->hasSCE(SC_INTENSIVE_AIM_COUNT) || sc->getSCE(SC_INTENSIVE_AIM_COUNT)->val1 <= 0 ||
		map_getcell(src->m, x, y, CELL_CHKNOPASS) ||
		!path_search_long(nullptr, src->m, src->x, src->y, static_cast<int16>(x), static_cast<int16>(y), CELL_CHKNOPASS) ||
		!skill_check_unit_movepos(0, src, static_cast<int16>(x), static_cast<int16>(y), 1, true)) {
		if (sd != nullptr)
			clif_skill_fail(*sd, getSkillId(), USESKILL_FAIL_POS);
		return;
	}

	clif_blown(src);

	clif_skill_poseffect(*src, getSkillId(), skill_lv, x, y, tick);

	// OnTouch scripts at the destination can end either status.
	auto* aim = sc->getSCE(SC_INTENSIVE_AIM);
	auto* count = sc->getSCE(SC_INTENSIVE_AIM_COUNT);
	if (aim == nullptr || count == nullptr || count->val1 <= 0)
		return;

	int32 left = count->val1 - 1;
	aim->val4 = left;
	// The generic overlap rule rejects a smaller val1. Remove the old count first.
	status_change_end(src, SC_INTENSIVE_AIM_COUNT);
	if (left > 0)
		sc_start(src, src, SC_INTENSIVE_AIM_COUNT, 100, left, INFINITE_TICK);
}
