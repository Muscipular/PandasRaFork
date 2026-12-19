-- 此脚本用于将 Pandas 的 WEB 接口数据库升级到 1.1.19 版本
-- 注意: 若存在更低版本且从未导入的升级脚本, 请按版本号从小到大依序导入
-- 先升级主库到 1.1.19。在主库执行，分库时请先将旧 Web 库的 recruitment 表复制到主库。
-- 仅迁移尚未登记的角色，保留原表和已有的招募记录。
DROP PROCEDURE IF EXISTS MIGRATE_PANDAS_RECRUITMENT_1119;
DELIMITER $$
CREATE PROCEDURE MIGRATE_PANDAS_RECRUITMENT_1119()
SQL SECURITY INVOKER
BEGIN
	IF EXISTS (SELECT 1 FROM information_schema.TABLES
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'recruitment') THEN
		IF NOT EXISTS (SELECT 1 FROM information_schema.TABLES
			WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'party_bookings') THEN
			SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '请在已完成 1.1.19 升级的主库迁移招募记录';
		END IF;

		-- 旧表的角色名和等级字段比目标表宽，先检查待迁移记录，避免截断。
		IF EXISTS (
			SELECT 1 FROM `recruitment` r
			LEFT JOIN `party_bookings` b USING (`world_name`, `account_id`, `char_id`)
			WHERE b.`char_id` IS NULL AND (
				CHAR_LENGTH(r.`char_name`) > (SELECT CHARACTER_MAXIMUM_LENGTH FROM information_schema.COLUMNS
					WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'party_bookings' AND COLUMN_NAME = 'char_name')
				OR r.`min_level` > 65535 OR r.`max_level` > 65535
			)
		) THEN
			SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '旧招募记录的角色名或等级超过主库字段上限，请核对后重试';
		END IF;

		INSERT INTO `party_bookings` (`world_name`, `account_id`, `char_id`, `char_name`, `purpose`, `assist`,
			`damagedealer`, `healer`, `tanker`, `minimum_level`, `maximum_level`, `comment`)
		SELECT r.`world_name`, r.`account_id`, r.`char_id`, r.`char_name`, r.`adventure_type`, r.`assist`,
			r.`dealer`, r.`healer`, r.`tanker`, r.`min_level`, r.`max_level`, r.`memo`
		FROM `recruitment` r
		LEFT JOIN `party_bookings` b USING (`world_name`, `account_id`, `char_id`)
		WHERE b.`char_id` IS NULL;
	END IF;
END $$
DELIMITER ;
CALL MIGRATE_PANDAS_RECRUITMENT_1119();
DROP PROCEDURE MIGRATE_PANDAS_RECRUITMENT_1119;
