-- 仅供启用 use_sql_db 的 Pandas 1.2.5 主库使用，兼容只安装一种模式的数据库。
-- 包含 upgrade_20250915.sql 和 upgrade_20261219.sql 的物品、魔物表变更。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_SQL_DB_1251;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_SQL_DB_1251(IN p_table varchar(32))
SQL SECURITY INVOKER
upgrade_table: BEGIN
	DECLARE changes_sql text DEFAULT '';
	IF NOT EXISTS (SELECT 1 FROM information_schema.TABLES
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND TABLE_TYPE = 'BASE TABLE') THEN
		LEAVE upgrade_table;
	END IF;
	IF p_table IN ('item_db', 'item_db2', 'item_db_re', 'item_db2_re') THEN
		SET changes_sql = 'MODIFY `equip_level_min` smallint unsigned DEFAULT NULL, MODIFY `equip_level_max` smallint unsigned DEFAULT NULL';
	ELSEIF p_table IN ('mob_db', 'mob_db2', 'mob_db_re', 'mob_db2_re') THEN
		-- 一次 ALTER 完成同一张表的变更，保留已有种族组数据。
		SELECT CONCAT_WS(', ',
			'MODIFY `ai` varchar(50) DEFAULT NULL',
			IF(SUM(COLUMN_NAME = 'racegroup_ep16_def') = 0,
				'ADD COLUMN `racegroup_ep16_def` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_illusion_moonlight`', NULL),
			IF(SUM(COLUMN_NAME = 'racegroup_destroyed_valkyrie_realm') = 0,
				'ADD COLUMN `racegroup_destroyed_valkyrie_realm` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_glast_heim_abyss`', NULL),
			IF(SUM(COLUMN_NAME = 'racegroup_encroached_gephenia') = 0,
				'ADD COLUMN `racegroup_encroached_gephenia` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_destroyed_valkyrie_realm`', NULL)
		) INTO changes_sql
		FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table;
	END IF;

	IF changes_sql <> '' THEN
		SET @pandas_alter = CONCAT('ALTER TABLE `', p_table, '` ', changes_sql);
		PREPARE pandas_stmt FROM @pandas_alter;
		EXECUTE pandas_stmt;
		DEALLOCATE PREPARE pandas_stmt;
		SET @pandas_alter = NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_SQL_DB_1251('item_db');
CALL UPDATE_PANDAS_SQL_DB_1251('item_db2');
CALL UPDATE_PANDAS_SQL_DB_1251('item_db_re');
CALL UPDATE_PANDAS_SQL_DB_1251('item_db2_re');
CALL UPDATE_PANDAS_SQL_DB_1251('mob_db');
CALL UPDATE_PANDAS_SQL_DB_1251('mob_db2');
CALL UPDATE_PANDAS_SQL_DB_1251('mob_db_re');
CALL UPDATE_PANDAS_SQL_DB_1251('mob_db2_re');
DROP PROCEDURE UPDATE_PANDAS_SQL_DB_1251;
