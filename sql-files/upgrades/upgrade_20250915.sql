-- 只升级已安装的物品和魔物表。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_SQL_DB_20250915;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_SQL_DB_20250915()
SQL SECURITY INVOKER
BEGIN
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'item_db') THEN
		ALTER TABLE `item_db`
			MODIFY `equip_level_min` smallint unsigned DEFAULT NULL,
			MODIFY `equip_level_max` smallint unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'item_db2') THEN
		ALTER TABLE `item_db2`
			MODIFY `equip_level_min` smallint unsigned DEFAULT NULL,
			MODIFY `equip_level_max` smallint unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'item_db_re') THEN
		ALTER TABLE `item_db_re`
			MODIFY `equip_level_min` smallint unsigned DEFAULT NULL,
			MODIFY `equip_level_max` smallint unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'item_db2_re') THEN
		ALTER TABLE `item_db2_re`
			MODIFY `equip_level_min` smallint unsigned DEFAULT NULL,
			MODIFY `equip_level_max` smallint unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db') THEN
		ALTER TABLE `mob_db` MODIFY `ai` varchar(50) DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2') THEN
		ALTER TABLE `mob_db2` MODIFY `ai` varchar(50) DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db_re') THEN
		ALTER TABLE `mob_db_re` MODIFY `ai` varchar(50) DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2_re') THEN
		ALTER TABLE `mob_db2_re` MODIFY `ai` varchar(50) DEFAULT NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_SQL_DB_20250915();
DROP PROCEDURE UPDATE_PANDAS_SQL_DB_20250915;
