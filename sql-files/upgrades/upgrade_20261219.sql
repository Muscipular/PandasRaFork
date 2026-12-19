-- 日期升级路径。适用于已完成 upgrade_20260225.sql 的主库，执行前请备份并停止服务。
-- Pandas 1.2.5 用户也可直接走 composer/community/main 下的 1.2.5.1 升级路径，无需重复导入。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_20261219;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_20261219()
SQL SECURITY INVOKER
BEGIN
	-- rAthena 仅有 char_id 普通索引。为旧记录分配唯一编号，随后由服务端指定编号。
	IF NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'bonus_script' AND COLUMN_NAME = 'id') THEN
		ALTER TABLE `bonus_script` ADD COLUMN `id` bigint unsigned NOT NULL AUTO_INCREMENT FIRST, ADD PRIMARY KEY (`id`);
		ALTER TABLE `bonus_script` MODIFY `id` bigint unsigned NOT NULL;
	END IF;
	IF NOT EXISTS (SELECT 1 FROM information_schema.STATISTICS
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'bonus_script' AND COLUMN_NAME = 'char_id' AND SEQ_IN_INDEX = 1) THEN
		ALTER TABLE `bonus_script` ADD KEY `char_id` (`char_id`);
	END IF;

	IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
		AND TABLE_NAME = 'char' AND COLUMN_NAME IN ('str','agi','vit','int','dex','luk','pow','sta','wis','spl','con','crt')
		AND DATA_TYPE = 'smallint') THEN
		ALTER TABLE `char`
			MODIFY `str` int(11) unsigned NOT NULL default '0',
			MODIFY `agi` int(11) unsigned NOT NULL default '0',
			MODIFY `vit` int(11) unsigned NOT NULL default '0',
			MODIFY `int` int(11) unsigned NOT NULL default '0',
			MODIFY `dex` int(11) unsigned NOT NULL default '0',
			MODIFY `luk` int(11) unsigned NOT NULL default '0',
			MODIFY `pow` int(11) unsigned NOT NULL default '0',
			MODIFY `sta` int(11) unsigned NOT NULL default '0',
			MODIFY `wis` int(11) unsigned NOT NULL default '0',
			MODIFY `spl` int(11) unsigned NOT NULL default '0',
			MODIFY `con` int(11) unsigned NOT NULL default '0',
			MODIFY `crt` int(11) unsigned NOT NULL default '0';
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
		AND TABLE_NAME = 'elemental' AND COLUMN_NAME IN ('aspd','def','mdef','flee','hit') AND DATA_TYPE = 'smallint') THEN
		ALTER TABLE `elemental`
			MODIFY `aspd` int(11) unsigned NOT NULL default '0',
			MODIFY `def` int(11) unsigned NOT NULL default '0',
			MODIFY `mdef` int(11) unsigned NOT NULL default '0',
			MODIFY `flee` int(11) unsigned NOT NULL default '0',
			MODIFY `hit` int(11) unsigned NOT NULL default '0';
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
		AND TABLE_NAME = 'homunculus' AND COLUMN_NAME IN ('str','agi','vit','int','dex','luk') AND DATA_TYPE = 'smallint') THEN
		ALTER TABLE `homunculus`
			MODIFY `str` int(11) unsigned NOT NULL default '0',
			MODIFY `agi` int(11) unsigned NOT NULL default '0',
			MODIFY `vit` int(11) unsigned NOT NULL default '0',
			MODIFY `int` int(11) unsigned NOT NULL default '0',
			MODIFY `dex` int(11) unsigned NOT NULL default '0',
			MODIFY `luk` int(11) unsigned NOT NULL default '0';
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
		AND TABLE_NAME = 'party_bookings' AND COLUMN_NAME = 'char_name' AND CHARACTER_MAXIMUM_LENGTH < 30) THEN
		ALTER TABLE `party_bookings` MODIFY `char_name` varchar(30) NOT NULL;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_20261219();
DROP PROCEDURE UPDATE_PANDAS_MAIN_20261219;

CREATE TABLE IF NOT EXISTS `suspend` (
  `account_id` int(11) unsigned NOT NULL,
  `char_id` int(10) unsigned NOT NULL,
  `sex` enum('F','M') NOT NULL DEFAULT 'M',
  `map` varchar(20) NOT NULL,
  `x` smallint(5) unsigned NOT NULL,
  `y` smallint(5) unsigned NOT NULL,
  `body_direction` CHAR( 1 ) NOT NULL DEFAULT '4',
  `head_direction` CHAR( 1 ) NOT NULL DEFAULT '0',
  `sit` CHAR( 1 ) NOT NULL DEFAULT '1',
  `mode` tinyint(4) NOT NULL,
  `tick` bigint(20) NOT NULL default '0',
  `val1` int(11) NOT NULL default '0',
  `val2` int(11) NOT NULL default '0',
  `val3` int(11) NOT NULL default '0',
  `val4` int(11) NOT NULL default '0',
  PRIMARY KEY (`account_id`)
) ENGINE=MyISAM;

-- 可选物品、魔物表。旧版 mob_db_re 建库脚本仍可能使用 varchar(2)。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_SQL_DB_20261219;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_SQL_DB_20261219(IN p_table varchar(32))
SQL SECURITY INVOKER
upgrade_table: BEGIN
	DECLARE changes_sql text DEFAULT '';
	IF NOT EXISTS (SELECT 1 FROM information_schema.TABLES
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND TABLE_TYPE = 'BASE TABLE') THEN
		LEAVE upgrade_table;
	END IF;
	IF p_table IN ('item_db', 'item_db2', 'item_db_re', 'item_db2_re') THEN
		IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
			AND TABLE_NAME = p_table AND COLUMN_NAME IN ('price_buy','price_sell') AND DATA_TYPE = 'mediumint') THEN
			SET changes_sql = 'MODIFY `price_buy` int(10) unsigned DEFAULT NULL, MODIFY `price_sell` int(10) unsigned DEFAULT NULL';
		END IF;
	ELSEIF p_table IN ('mob_db', 'mob_db2', 'mob_db_re', 'mob_db2_re') THEN
		SELECT CONCAT_WS(', ',
			IF(SUM(COLUMN_NAME = 'ai' AND CHARACTER_MAXIMUM_LENGTH < 50) > 0,
				'MODIFY `ai` varchar(50) DEFAULT NULL', NULL),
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
CALL UPDATE_PANDAS_SQL_DB_20261219('item_db');
CALL UPDATE_PANDAS_SQL_DB_20261219('item_db2');
CALL UPDATE_PANDAS_SQL_DB_20261219('item_db_re');
CALL UPDATE_PANDAS_SQL_DB_20261219('item_db2_re');
CALL UPDATE_PANDAS_SQL_DB_20261219('mob_db');
CALL UPDATE_PANDAS_SQL_DB_20261219('mob_db2');
CALL UPDATE_PANDAS_SQL_DB_20261219('mob_db_re');
CALL UPDATE_PANDAS_SQL_DB_20261219('mob_db2_re');
DROP PROCEDURE UPDATE_PANDAS_SQL_DB_20261219;

-- 多货币露店，可单独重复执行。停服备份后操作，自定义表名须同步替换本段所有 vendings。
-- 旧版须按原服配置及新目录逐项核实，包含旧编号 0。旧服可能截断过道具编号，无法确认时保留原记录。
-- 例：核实旧编号 674 对应新目录 3 的道具 674 后，执行以下语句，再单独重跑本段。
-- UPDATE `vendings` SET `currency_id`=3, `currency_type`=3, `currency_item_id`=674 WHERE `extended_vending_item`=674;
-- 金币、商城点数分别填类型 1、2，道具编号填 0。不要直接套用别服的占位编号。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_VENDING;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_VENDING()
SQL SECURITY INVOKER
BEGIN
	IF NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='vendings' AND COLUMN_NAME='currency_id') THEN
		ALTER TABLE `vendings` ADD COLUMN `currency_id` int unsigned NOT NULL DEFAULT 0;
	END IF;
	IF NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='vendings' AND COLUMN_NAME='currency_type') THEN
		ALTER TABLE `vendings` ADD COLUMN `currency_type` tinyint unsigned NOT NULL DEFAULT 0;
	END IF;
	IF NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='vendings' AND COLUMN_NAME='currency_item_id') THEN
		ALTER TABLE `vendings` ADD COLUMN `currency_item_id` int unsigned NOT NULL DEFAULT 0;
	END IF;
	IF EXISTS (SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='vendings' AND COLUMN_NAME='extended_vending_item') THEN
		IF EXISTS (SELECT 1 FROM `vendings` WHERE COALESCE(`currency_id`,0)=0 OR COALESCE(`currency_type`,0) NOT IN (1,2,3)
			OR `currency_item_id` IS NULL OR (`currency_type`=3) <> (`currency_item_id`>0)) THEN
			SELECT `id`, `account_id`, `char_id`, `extended_vending_item`, `currency_id`, `currency_type`, `currency_item_id`
				FROM `vendings` WHERE COALESCE(`currency_id`,0)=0 OR COALESCE(`currency_type`,0) NOT IN (1,2,3)
					OR `currency_item_id` IS NULL OR (`currency_type`=3) <> (`currency_item_id`>0);
			SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT='旧露店币种待核实，请按原服配置填写三列快照后重新执行露店升级。';
		END IF;
		ALTER TABLE `vendings` CHANGE COLUMN `extended_vending_item` `legacy_vending_item` int unsigned NOT NULL DEFAULT 0;
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_VENDING();
DROP PROCEDURE UPDATE_PANDAS_VENDING;
