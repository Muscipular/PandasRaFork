-- 适用于已升级到 Pandas 1.2.5 的主库。执行前请备份并停止服务。
-- 与下列日期脚本二选一。启用 use_sql_db 时还需导入 upgrade_to_1.2.5.1_main_use_sql_db.sql。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_MAIN_1251;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_MAIN_1251()
SQL SECURITY INVOKER
BEGIN
	-- 先检查孤立附件，避免在建立外键时丢失物品。
	IF EXISTS (
		SELECT 1 FROM `mail_attachments` a
		LEFT JOIN `mail` m ON m.`id` = a.`id`
		WHERE m.`id` IS NULL
	) THEN
		SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '存在找不到对应邮件的附件，请核对 mail_attachments.id 后重试';
	END IF;

	-- upgrade_20250803.sql
	IF NOT EXISTS (SELECT 1 FROM information_schema.COLUMNS
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'char' AND COLUMN_NAME = 'disable_showcostumes') THEN
		ALTER TABLE `char`
			ADD COLUMN `disable_showcostumes` tinyint(1) unsigned NOT NULL default '0' AFTER `disable_partyinvite`;
	END IF;

	-- upgrade_20251030.sql
	ALTER TABLE `cart_inventory` MODIFY `char_id` int(11) unsigned NOT NULL default '0';
	ALTER TABLE `charlog` MODIFY `account_id` int(11) unsigned NOT NULL default '0';
	ALTER TABLE `elemental` MODIFY `char_id` int(11) unsigned NOT NULL;
	ALTER TABLE `friends`
		MODIFY `char_id` int(11) unsigned NOT NULL default '0',
		MODIFY `friend_id` int(11) unsigned NOT NULL default '0';
	ALTER TABLE `homunculus` MODIFY `char_id` int(11) unsigned NOT NULL;
	ALTER TABLE `hotkey` MODIFY `char_id` int(11) unsigned NOT NULL;
	ALTER TABLE `mercenary` MODIFY `char_id` int(11) unsigned NOT NULL;
	ALTER TABLE `mercenary_owner`
		MODIFY `char_id` int(11) unsigned NOT NULL,
		MODIFY `merc_id` int(11) unsigned NOT NULL default '0';
	ALTER TABLE `skillcooldown_mercenary` MODIFY `mer_id` int(11) unsigned NOT NULL;

	-- upgrade_20251031.sql 将旧外观标记转换为职业编号。
	UPDATE `char` SET `body` = `class` WHERE `body` = 0;
	UPDATE `char` SET `body` = CASE
		WHEN `class` IN (4054, 4060) THEN 4332
		WHEN `class` IN (4055, 4061) THEN 4335
		WHEN `class` IN (4056, 4062) THEN 4337
		WHEN `class` IN (4057, 4063) THEN 4336
		WHEN `class` IN (4058, 4064) THEN 4333
		WHEN `class` IN (4059, 4065) THEN 4334
		WHEN `class` IN (4066, 4073) THEN 4338
		WHEN `class` IN (4067, 4074) THEN 4341
		WHEN `class` IN (4068, 4075) THEN 4343
		WHEN `class` IN (4069, 4076) THEN 4344
		WHEN `class` IN (4070, 4077) THEN 4342
		WHEN `class` IN (4071, 4078) THEN 4339
		WHEN `class` IN (4072, 4079) THEN 4340
		ELSE `body`
	END WHERE `body` = 1;

	-- upgrade_20260225.sql
	IF NOT EXISTS (SELECT 1 FROM information_schema.KEY_COLUMN_USAGE
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mail_attachments' AND COLUMN_NAME = 'id'
			AND REFERENCED_TABLE_SCHEMA = DATABASE() AND REFERENCED_TABLE_NAME = 'mail' AND REFERENCED_COLUMN_NAME = 'id') THEN
		ALTER TABLE `mail` ENGINE = InnoDB;
		ALTER TABLE `mail_attachments` ENGINE = InnoDB;
		ALTER TABLE `mail_attachments` ADD FOREIGN KEY (`id`) REFERENCES `mail` (`id`)
			ON DELETE CASCADE ON UPDATE CASCADE;
	END IF;

	-- 部分旧版建库脚本缺少 1.1.8 已添加的角色索引。
	IF NOT EXISTS (SELECT 1 FROM information_schema.STATISTICS
		WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'bonus_script' AND COLUMN_NAME = 'char_id' AND SEQ_IN_INDEX = 1) THEN
		ALTER TABLE `bonus_script` ADD KEY `char_id` (`char_id`);
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_MAIN_1251();
DROP PROCEDURE UPDATE_PANDAS_MAIN_1251;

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
