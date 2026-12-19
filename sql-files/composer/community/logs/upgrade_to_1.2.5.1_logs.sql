-- 在日志库执行。请先完成 1.1.18 及之前的日志升级，与 upgrade_20261219_logs.sql 二选一。
-- 聊天内容按 log_chat 的 CHAT_SIZE_MAX 绑定上限保存。
ALTER TABLE `chatlog` MODIFY `message` varchar(256) NOT NULL default '';
ALTER TABLE `feedinglog` ALTER COLUMN `item_id` SET DEFAULT '0';
