-- 此脚本用于将 Pandas 的主数据库升级到 1.2.5 版本
-- 注意: 若存在更低版本且从未导入的升级脚本, 请按版本号从小到大依序导入
-- 若您在 inter_athena.conf 中启用了 use_sql_db 选项, 那么请导入本文件.
-- upgrade_20240519.sql
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_USESQLDB;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB()
BEGIN
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db') THEN
		ALTER TABLE `mob_db`
			ADD COLUMN `racegroup_illusion_frozen` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_illusion_moonlight` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2') THEN
		ALTER TABLE `mob_db2`
			ADD COLUMN `racegroup_illusion_frozen` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_illusion_moonlight` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db_re') THEN
		ALTER TABLE `mob_db_re`
			ADD COLUMN `racegroup_illusion_frozen` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_illusion_moonlight` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2_re') THEN
		ALTER TABLE `mob_db2_re`
			ADD COLUMN `racegroup_illusion_frozen` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_illusion_moonlight` tinyint(1) unsigned DEFAULT NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_USESQLDB();
DROP PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB;
-- upgrade_20241026.sql
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_USESQLDB;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB()
BEGIN
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db') THEN
		ALTER TABLE `mob_db`
			ADD COLUMN `racegroup_edda_arunafeltz` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2') THEN
		ALTER TABLE `mob_db2`
			ADD COLUMN `racegroup_edda_arunafeltz` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db_re') THEN
		ALTER TABLE `mob_db_re`
			ADD COLUMN `racegroup_edda_arunafeltz` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2_re') THEN
		ALTER TABLE `mob_db2_re`
			ADD COLUMN `racegroup_edda_arunafeltz` tinyint(1) unsigned DEFAULT NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_USESQLDB();
DROP PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB;
-- upgrade_20250223.sql
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_USESQLDB;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB()
BEGIN
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db') THEN
		ALTER TABLE `mob_db`
			ADD COLUMN `racegroup_lasagna` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_glast_heim_abyss` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2') THEN
		ALTER TABLE `mob_db2`
			ADD COLUMN `racegroup_lasagna` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_glast_heim_abyss` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db_re') THEN
		ALTER TABLE `mob_db_re`
			ADD COLUMN `racegroup_lasagna` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_glast_heim_abyss` tinyint(1) unsigned DEFAULT NULL;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2_re') THEN
		ALTER TABLE `mob_db2_re`
			ADD COLUMN `racegroup_lasagna` tinyint(1) unsigned DEFAULT NULL,
			ADD COLUMN `racegroup_glast_heim_abyss` tinyint(1) unsigned DEFAULT NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_USESQLDB();
DROP PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB;
-- upgrade_20250525.sql
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_USESQLDB;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB()
BEGIN
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db') THEN
		ALTER TABLE `mob_db`
			ADD COLUMN `groupid` smallint(6) unsigned DEFAULT NULL AFTER `damage_taken`,
			ADD COLUMN `title` text DEFAULT NULL AFTER `groupid`;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2') THEN
		ALTER TABLE `mob_db2`
			ADD COLUMN `groupid` smallint(6) unsigned DEFAULT NULL AFTER `damage_taken`,
			ADD COLUMN `title` text DEFAULT NULL AFTER `groupid`;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db_re') THEN
		ALTER TABLE `mob_db_re`
			ADD COLUMN `groupid` smallint(6) unsigned DEFAULT NULL AFTER `damage_taken`,
			ADD COLUMN `title` text DEFAULT NULL AFTER `groupid`;
	END IF;
	IF EXISTS (SELECT * FROM information_schema.TABLES WHERE TABLE_SCHEMA = (SELECT DATABASE ()) and TABLE_NAME = 'mob_db2_re') THEN
		ALTER TABLE `mob_db2_re`
			ADD COLUMN `groupid` smallint(6) unsigned DEFAULT NULL AFTER `damage_taken`,
			ADD COLUMN `title` text DEFAULT NULL AFTER `groupid`;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_USESQLDB();
DROP PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB;

-- 补齐魔物种族组字段. 已完成前面升级的数据库可单独执行本段.
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_USESQLDB;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB()
BEGIN
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db')
		AND NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db' AND COLUMN_NAME = 'racegroup_ep16_def') THEN
		ALTER TABLE `mob_db`
			ADD COLUMN `racegroup_ep16_def` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_illusion_moonlight`;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2')
		AND NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2' AND COLUMN_NAME = 'racegroup_ep16_def') THEN
		ALTER TABLE `mob_db2`
			ADD COLUMN `racegroup_ep16_def` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_illusion_moonlight`;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db_re')
		AND NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db_re' AND COLUMN_NAME = 'racegroup_ep16_def') THEN
		ALTER TABLE `mob_db_re`
			ADD COLUMN `racegroup_ep16_def` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_illusion_moonlight`;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2_re')
		AND NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mob_db2_re' AND COLUMN_NAME = 'racegroup_ep16_def') THEN
		ALTER TABLE `mob_db2_re`
			ADD COLUMN `racegroup_ep16_def` tinyint(1) unsigned DEFAULT NULL AFTER `racegroup_illusion_moonlight`;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_USESQLDB();
DROP PROCEDURE UPDATE_PANDAS_MAIN_USESQLDB;
