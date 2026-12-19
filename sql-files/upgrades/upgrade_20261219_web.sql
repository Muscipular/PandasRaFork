-- 在 Web 库执行，与 upgrade_to_1.2.5.1_web.sql 二选一。缺表时可先导入 web.sql。
-- 仅修复已知的旧版商店主键，已升级的表无需重建索引。
DROP PROCEDURE IF EXISTS UPDATE_PANDAS_WEB_1251;
DELIMITER $$
CREATE PROCEDURE UPDATE_PANDAS_WEB_1251()
SQL SECURITY INVOKER
BEGIN
	DECLARE merchant_key text;
	SELECT GROUP_CONCAT(COLUMN_NAME ORDER BY SEQ_IN_INDEX) INTO merchant_key
	FROM information_schema.STATISTICS
	WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'merchant_configs' AND INDEX_NAME = 'PRIMARY';

	IF merchant_key IN ('world_name,account_id,char_id', 'account_id,char_id,world_name',
		'account_id,char_id,world_name,store_type') THEN
		ALTER TABLE `merchant_configs`
			DROP PRIMARY KEY,
			ADD PRIMARY KEY (`world_name`, `account_id`, `char_id`, `store_type`);
	ELSEIF merchant_key IS NULL OR merchant_key <> 'world_name,account_id,char_id,store_type' THEN
		SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '未识别 merchant_configs 主键，请核对 Web 库和表结构';
	END IF;
END $$
DELIMITER ;
CALL UPDATE_PANDAS_WEB_1251();
DROP PROCEDURE UPDATE_PANDAS_WEB_1251;
