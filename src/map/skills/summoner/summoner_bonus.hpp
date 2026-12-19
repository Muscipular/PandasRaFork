// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#pragma once

#include "map/log.hpp"
#include "map/pc.hpp"

inline int32 summoner_life_bonus(const map_session_data* sd) {
	if (!sd || !pc_checkskill(sd, SU_SPIRITOFLIFE) || !sd->battle_status.max_hp)
		return 0;

	const uint64 percent = static_cast<uint64>(sd->battle_status.hp) * 100 / sd->battle_status.max_hp;
	if (percent >= 100) return 120;
	if (percent >= 81) return 90;
	if (percent >= 51) return 60;
	return percent >= 10 ? 30 : 0;
}

inline bool summoner_consume_material(map_session_data* sd, t_itemid item_id) {
	const int32 index = pc_search_inventory(sd, item_id);
	return index >= 0 && pc_delitem(sd, index, 1, 0, 1, LOG_TYPE_CONSUME) == 0;
}
