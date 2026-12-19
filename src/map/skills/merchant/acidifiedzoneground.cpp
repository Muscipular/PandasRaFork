// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "acidifiedzoneground.hpp"

#include "acidifiedzone.hpp"

#include "map/clif.hpp"

// BO_ACIDIFIED_ZONE_GROUND
SkillAcidifiedZoneGround::SkillAcidifiedZoneGround() : SkillImplRecursiveDamageSplash(BO_ACIDIFIED_ZONE_GROUND) {
}

void SkillAcidifiedZoneGround::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, false);
}

void SkillAcidifiedZoneGround::splashSearch(block_list* src, block_list* target, uint16 skill_lv, t_tick tick, int32 flag) const {
	clif_skill_nodamage(src, *target, getSkillId(), skill_lv);

	SkillImplRecursiveDamageSplash::splashSearch(src, target, skill_lv, tick, flag);
}


// BO_ACIDIFIED_ZONE_GROUND_ATK
SkillActifiedZoneGroundAttack::SkillActifiedZoneGroundAttack() : WeaponSkillImpl(BO_ACIDIFIED_ZONE_GROUND_ATK) {
}

void SkillActifiedZoneGroundAttack::calculateSkillRatio(const Damage *wd, const block_list *src, const block_list *target, uint16 skill_lv, int32 &skillratio, int32 mflag) const {
	skillratio = acidified_zone_ratio(src, target, skill_lv, skillratio, true);
}
