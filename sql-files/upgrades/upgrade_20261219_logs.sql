-- 在日志库执行。请先完成 upgrade_20220912_logs.sql，与 upgrade_to_1.2.5.1_logs.sql 二选一。
-- 聊天内容按 log_chat 的 CHAT_SIZE_MAX 绑定上限保存。
ALTER TABLE `chatlog` MODIFY `message` varchar(256) NOT NULL default '';
ALTER TABLE `feedinglog` ALTER COLUMN `item_id` SET DEFAULT '0';
