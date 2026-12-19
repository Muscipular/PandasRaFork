// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "acidifiedzonewind.hpp"

#include "acidifiedzone.hpp"

#include "map/clif.hpp"

// BO_ACIDIFIED_ZONE_WIND
SkillAcidifiedZoneWind::SkillAcidifiedZoneWind() : SkillImplRecursiveDamageSplash(BO_ACIDIFIED_ZONE_WIND) {
}

void SkillAcidifiedZoneWind::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, false);
}

void SkillAcidifiedZoneWind::splashSearch(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32 flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);

	SkillImplRecursiveDamageSplash::splashSearch(src, target, skill_lv, tick, flag);
}


// BO_ACIDIFIED_ZONE_WIND_ATK
SkillActifiedZoneWindAttack::SkillActifiedZoneWindAttack() : WeaponSkillImpl(BO_ACIDIFIED_ZONE_WIND_ATK) {
}

void SkillActifiedZoneWindAttack::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, true);
}
