// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "acidifiedzonewater.hpp"

#include "acidifiedzone.hpp"

#include "map/clif.hpp"

// BO_ACIDIFIED_ZONE_WATER
SkillAcidifiedZoneWater::SkillAcidifiedZoneWater() : SkillImplRecursiveDamageSplash(BO_ACIDIFIED_ZONE_WATER) {
}

void SkillAcidifiedZoneWater::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, false);
}

void SkillAcidifiedZoneWater::splashSearch(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32 flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);

	SkillImplRecursiveDamageSplash::splashSearch(src, target, skill_lv, tick, flag);
}


// BO_ACIDIFIED_ZONE_WATER_ATK
SkillActifiedZoneWaterAttack::SkillActifiedZoneWaterAttack() : WeaponSkillImpl(BO_ACIDIFIED_ZONE_WATER_ATK) {
}

void SkillActifiedZoneWaterAttack::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, true);
}
