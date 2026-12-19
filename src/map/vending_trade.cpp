// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "vending.hpp"

#ifdef Pandas_Extended_Vending

#include <algorithm>
#include <cstring>
#include <ctime>

#include <common/showmsg.hpp>
#include <common/sql.hpp>
#include <common/strlib.hpp>
#include <common/utf8.hpp>

#include "achievement.hpp"
#include "battle.hpp"
#include "chrif.hpp"
#include "clif.hpp"
#include "intif.hpp"
#include "itemamulet.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "packets_struct.hpp"
#include "pc.hpp"
#include "script.hpp"

namespace {

struct Sale {
	s_vending listing;
	item goods;
	int32 amount;
	int32 gross;
	int32 net;
};

struct Change {
	int16 slot;
	int32 delta;
	item before;
	item after;
};

// pc_additem 会立即发包、触发脚本和成就。先在副本里按相同栏位规则预演整单，
// 直到库存、手推车与支付都成功，才发布已经验证过的栏位变更。
struct Inventory {
	map_session_data& sd;
	std::vector<item> slots;
	std::vector<Change> changes;
	int64 weight;

	explicit Inventory(map_session_data& player)
		: sd(player), slots(sd.inventory.u.items_inventory, sd.inventory.u.items_inventory + MAX_INVENTORY),
		  weight(sd.weight) {}

	bool pay(t_itemid id, int32 amount, item& token) {
		for (int16 i = 0; i < sd.status.inventory_slots && amount; ++i) {
			auto& current = slots[i];
			if (current.nameid != id || current.amount <= 0 || !sd.inventory_data[i] ||
				!vending_currency_item(current))
				continue;
			const int32 take = std::min<int32>(current.amount, amount);
			token = current;
			weight -= static_cast<int64>(sd.inventory_data[i]->weight) * take;
			current.amount -= take;
			if (!current.amount)
				current = {};
			changes.push_back({i, -take, token, current});
			amount -= take;
		}
		return amount == 0 && weight >= 0;
	}

	e_additem_result add(const item& incoming, int32 amount, bool payment = false) {
		auto data = item_db.find(incoming.nameid);
		if (!data || ((!itemdb_isstackable2(data.get()) || data->flag.guid) && amount != 1))
			return ADDITEM_INVALID;
		weight += static_cast<int64>(data->weight) * amount;
		if (weight > sd.max_weight)
			return ADDITEM_OVERWEIGHT;
		int16 index;
		item received = incoming;
		// 旧装备可能没有序号。预演仅保留待分配的序号，提交后再推进角色计数器。
		if ((!data->isStackable() || data->flag.guid) && !received.unique_id)
			received.unique_id = (static_cast<uint64>(sd.status.char_id) << 32) |
				static_cast<uint32>(sd.status.uniqueitem_counter + generated++);
		auto result = pc_inventory_destination(slots.data(), sd.status.inventory_slots, received, amount, *data, index);
		if (result != ADDITEM_SUCCESS)
			return result;
		auto& current = slots[index];
		const item before = current;
		if (current.nameid) {
			if (payment && !vending_currency_item(current))
				return ADDITEM_INVALID;
			current.amount += amount;
		} else {
			current = received;
			current.id = 0; // 数据库行号属于原容器
			current.favorite = 0;
			current.equip = current.equipSwitch = 0;
			current.amount = static_cast<int16>(amount);
		}
		changes.push_back({index, amount, before, current});
		return ADDITEM_SUCCESS;
	}

	uint32 generated = 0;

	void publish() {
		sd.status.uniqueitem_counter += generated;
		for (const auto& change : changes) {
			const auto i = change.slot;
			sd.inventory.u.items_inventory[i] = change.after;
			sd.inventory_data[i] = change.after.nameid ? itemdb_search(change.after.nameid) : nullptr;
			if (change.delta > 0) {
				if (!change.before.nameid)
					sd.last_addeditem_index = i;
				clif_additem(&sd, i, change.delta, 0);
			} else {
				clif_delitem(sd, i, -change.delta, 6);
			}
			log_pick_pc(&sd, LOG_TYPE_VENDING, change.delta, change.delta > 0 ? &change.after : &change.before);
		}
		if (!changes.empty()) {
			sd.weight = static_cast<uint32>(weight);
			clif_updatestatus(sd, SP_WEIGHT);
		}
	}

	void effects() {
		for (const auto& change : changes) {
			if (change.delta < 0)
				continue; // 支付币种不允许护身符、装备或租赁物品
			const int16 i = change.slot;
			auto data = item_db.find(change.after.nameid);
			if (!data || sd.inventory.u.items_inventory[i].nameid != change.after.nameid)
				continue;
#ifdef Pandas_Item_Amulet_System
			amulet_apply_additem(&sd, i, !change.before.nameid);
#endif
			if (data->flag.autoequip && sd.inventory.u.items_inventory[i].nameid == change.after.nameid)
				pc_equipitem(&sd, i, data->equip);
			achievement_update_objective(&sd, AG_GET_ITEM, 1, data->value_sell);
		}
		if (!changes.empty())
			pc_show_questinfo(&sd);
	}
};

// 明细表可能是 MyISAM。按开店时的数据库下标比较旧值，失败时逆序补偿。
bool change_stock(int32 store, const Sale& sale, bool restore) {
	const auto& entry = sale.listing;
	const int32 remaining = entry.amount - sale.amount;
	const uint32 cart_id = static_cast<uint32>(entry.cart_id);
	int32 result;
	if (remaining == 0 && restore) {
		result = Sql_Query(mmysql_handle,
			"INSERT INTO `%s` (`vending_id`,`index`,`cartinventory_id`,`amount`,`price`) VALUES (%d,%d,%u,%d,%u)",
			vending_items_table, store, entry.db_index, cart_id, entry.amount, entry.value);
	} else if (remaining == 0) {
		result = Sql_Query(mmysql_handle,
			"DELETE FROM `%s` WHERE `vending_id`=%d AND `index`=%d AND `cartinventory_id`=%u AND `amount`=%d AND `price`=%u",
			vending_items_table, store, entry.db_index, cart_id, entry.amount, entry.value);
	} else {
		result = Sql_Query(mmysql_handle,
			"UPDATE `%s` SET `amount`=%d WHERE `vending_id`=%d AND `index`=%d AND `cartinventory_id`=%u AND `amount`=%d AND `price`=%u",
			vending_items_table, restore ? entry.amount : remaining, store, entry.db_index, cart_id,
			restore ? remaining : entry.amount, entry.value);
	}
	if (result != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	return Sql_NumRowsAffected(mmysql_handle) == 1;
}

void send_report(map_session_data& buyer, map_session_data& seller, const std::vector<Sale>& sales,
	const std::string& currency, int32 net) {
	if (!battle_config.extended_vending_report || !seller.vars_ok || pc_readglobalreg(&seller, add_str("NOVREPORT")))
		return;
	mail_message mail{};
	mail.dest_id = seller.status.char_id;
	mail.status = MAIL_NEW;
	mail.type = MAIL_INBOX_NORMAL;
	mail.timestamp = time(nullptr);
	safestrncpy(mail.send_name, msg_txt(&seller, 3130), sizeof(mail.send_name));
	safestrncpy(mail.title, msg_txt(&seller, 3124), sizeof(mail.title));

	char text[CHAT_SIZE_MAX];
	if (seller.exvend.currency.type == VEND_ZENY)
		safesnprintf(text, sizeof(text), msg_txt(&seller, 3128), net);
	else
		safesnprintf(text, sizeof(text), msg_txt(&seller, 3129), currency.c_str(), net);
	const std::string total = text;
	const std::string more = std::string(msg_txt(&seller, 3127)) + "\r\n";
	safesnprintf(text, sizeof(text), msg_txt(&seller, 3125), battle_config.buyer_name ? buyer.status.name : "***");
	std::string body = std::string(text) + "\r\n";
	for (const auto& sale : sales) {
		safesnprintf(text, sizeof(text), msg_txt(&seller, 3126), itemdb_ename(sale.goods.nameid), sale.amount);
		if (body.size() + strlen(text) + 2 + more.size() + total.size() >= sizeof(mail.body)) {
			if (body.size() + more.size() + total.size() < sizeof(mail.body))
				body += more;
			break;
		}
		body += text;
		body += "\r\n";
	}
	if (body.size() + total.size() >= sizeof(mail.body))
		body.clear();
	body += total;
	safestrncpy(mail.body, body.c_str(), sizeof(mail.body));
	if (!intif_Mail_send(0, &mail))
		ShowWarning("vending: report failed for store %d, buyer %u, seller %u.\n",
			seller.vender_id, buyer.status.char_id, seller.status.char_id);
}

void notify(map_session_data& buyer, map_session_data& seller, const std::vector<Sale>& sales,
	const std::string& currency, int32 net) {
	for (const auto& sale : sales) {
		log_pick_pc(&seller, LOG_TYPE_VENDING, -sale.amount, &sale.goods);
		if (!seller.state.autotrade) {
			clif_cart_delitem(seller, sale.listing.index, sale.amount);
			clif_vendingreport(seller, sale.listing.index, sale.amount, buyer.status.char_id, sale.net);
		}
		if (battle_config.extended_vending_trade_info) {
			char text[CHAT_SIZE_MAX];
			const auto* name = itemdb_ename(sale.goods.nameid);
			safesnprintf(text, sizeof(text), msg_txt(&buyer, 3123), seller.status.name, name, sale.amount,
				sale.gross, currency.c_str());
			clif_displaymessage(buyer.fd, text);
			if (!seller.state.autotrade) {
				safesnprintf(text, sizeof(text), msg_txt(&seller, 3122), battle_config.buyer_name ? buyer.status.name : "***", name, sale.amount,
					sale.net, currency.c_str());
				clif_displaymessage(seller.fd, text);
			}
		}
	}
	if (!seller.state.autotrade && !battle_config.extended_vending_trade_info && battle_config.buyer_name) {
		char text[CHAT_SIZE_MAX];
		safesnprintf(text, sizeof(text), msg_txt(&seller, 265), buyer.status.name);
		clif_messagecolor(&seller, color_table[COLOR_LIGHT_GREEN], text, false, SELF);
	}
	if (!seller.state.autotrade)
		clif_updatestatus(seller, SP_CARTINFO);
	send_report(buyer, seller, sales, currency, net);
}

bool transfer(map_session_data& buyer, map_session_data& seller, int32 gross, int32 net) {
	if (!gross || seller.exvend.currency.type == VEND_ITEM)
		return true;
	if (seller.exvend.currency.type == VEND_ZENY) {
		if (pc_payzeny(&buyer, gross, LOG_TYPE_VENDING, seller.status.char_id))
			return false;
		if (!pc_getzeny(&seller, net, LOG_TYPE_VENDING, buyer.status.char_id))
			return true;
		if (pc_getzeny(&buyer, gross, LOG_TYPE_VENDING, seller.status.char_id))
			seller.exvend.frozen = true;
		return false;
	}
	if (pc_paycash(&buyer, gross, 0, LOG_TYPE_VENDING) != gross)
		return false;
	const int32 credited = pc_getcash(&seller, gross, 0, LOG_TYPE_VENDING);
	if (credited == gross)
		return true;
	if (credited > 0 && pc_paycash(&seller, credited, 0, LOG_TYPE_VENDING) != credited)
		seller.exvend.frozen = true;
	if (pc_getcash(&buyer, gross, 0, LOG_TYPE_VENDING) != gross)
		seller.exvend.frozen = true;
	return false;
}

bool commit(map_session_data& buyer, map_session_data& seller, const std::vector<Sale>& sales, int32 gross, int32 net) {
	const int32 cart_weight = seller.cart_weight, cart_num = seller.cart_num;
	size_t written = 0;
	auto rollback = [&](const char* step) {
		for (const auto& sale : sales)
			seller.cart.u.items_cart[sale.listing.index] = sale.goods;
		seller.cart_weight = cart_weight;
		seller.cart_num = cart_num;
		while (written > 0) {
			if (!change_stock(seller.vender_id, sales[--written], true))
				seller.exvend.frozen = true;
		}
		ShowError("vending: rollback step=%s store=%d buyer=%u seller=%u currency=%u gross=%d net=%d frozen=%d\n",
			step, seller.vender_id, buyer.status.char_id, seller.status.char_id, seller.exvend.currency.id,
			gross, net, seller.exvend.frozen);
		if (seller.exvend.frozen) {
			vending_freeze(seller.status.char_id, seller.vender_id);
			for (const auto& sale : sales)
				ShowError("vending: store=%d cart=%u item=%u stock=%d requested=%d price=%u\n", seller.vender_id,
					static_cast<uint32>(sale.listing.cart_id), sale.goods.nameid, sale.listing.amount, sale.amount, sale.listing.value);
		}
		return false;
	};
	for (const auto& sale : sales) {
		if (!change_stock(seller.vender_id, sale, false)) {
			// 通信中断可能丢失 SQL 应答，无法确认当前行是否已经写入。
			seller.exvend.frozen = true;
			return rollback("stock");
		}
		++written;
		const int16 index = sale.listing.index;
		pc_cart_delitem(&seller, index, sale.amount, 1, LOG_TYPE_NONE);
		if (seller.cart.u.items_cart[index].amount != sale.goods.amount - sale.amount)
			return rollback("cart");
	}
	if (!transfer(buyer, seller, gross, net))
		return rollback("payment");
	return true;
}

} // namespace

void vending_purchase_extended(map_session_data& buyer, map_session_data& seller, const uint8* data, int32 count) {
	auto reject = [&](e_pc_purchase_result_frommc reason = PURCHASEMC_STORE_INCORRECT, int32 message = 0) {
		if (reason == PURCHASEMC_NO_ZENY || message == 3115 || message == 3116)
			vending_context(buyer, seller, e_vend_context::refresh);
		clif_buyvending(buyer, 0, 0, reason);
		if (message)
			clif_displaymessage(buyer.fd, msg_txt(&buyer, message));
	};
	const auto currency = seller.exvend.currency;
	const auto* definition = vending_currency_find(currency.id);
	if (!definition || definition->currency.type != currency.type || definition->currency.item_id != currency.item_id ||
		buyer.exvend.busy || seller.exvend.busy || seller.exvend.frozen || !chrif_isconnected() ||
		buyer.status.inventory_slots > MAX_INVENTORY || seller.status.inventory_slots > MAX_INVENTORY ||
		!data || count <= 0 || count > MAX_VENDING || seller.vend_num <= 0 || seller.vend_num > MAX_VENDING ||
		&buyer == &seller || !seller.state.vending)
		return reject();

	int32 amounts[MAX_VENDING] = {};
	for (int32 i = 0; i < count; ++i) {
		CZ_PURCHASE_ITEM_FROMMC input;
		memcpy(&input, data + i * sizeof(input), sizeof(input));
		const int32 index = input.index - 2;
		if (input.count <= 0 || index < 0 || index >= MAX_CART)
			return reject();
		int32 j;
		ARR_FIND(0, seller.vend_num, j, seller.vending[j].index == index);
		if (j == seller.vend_num || (amounts[j] += input.count) > seller.vending[j].amount)
			return reject(PURCHASEMC_OUT_OF_STOCK);
	}

	std::vector<Sale> sales;
	int64 total = 0, cart_weight = seller.cart_weight;
	for (int32 i = 0; i < seller.vend_num; ++i) {
		if (!amounts[i])
			continue;
		const auto& entry = seller.vending[i];
		const auto& goods = seller.cart.u.items_cart[entry.index];
		const auto meta = item_db.find(goods.nameid);
		if (!meta || !meta->flag.available || !goods.id || !entry.value || entry.cart_id != goods.id || entry.nameid != goods.nameid ||
			entry.amount > goods.amount || goods.expire_time || !goods.identify || goods.attribute == 1 ||
			(goods.bound && !pc_can_give_bounded_items(&seller)) ||
			!itemdb_cantrade(&goods, pc_get_group_level(&seller), pc_get_group_level(&buyer)))
			return reject(PURCHASEMC_OUT_OF_STOCK);
		// 单价与重量为 u32，单项数量不超过车栏中的正 int16，乘积一定在 int64 内。
		const int64 line = static_cast<int64>(entry.value) * amounts[i];
		cart_weight -= static_cast<int64>(meta->weight) * amounts[i];
		if (cart_weight < 0 || line > INT32_MAX - total)
			return reject(PURCHASEMC_OUT_OF_STOCK);
		total += line;
		sales.push_back({entry, goods, amounts[i], static_cast<int32>(line), static_cast<int32>(line)});
	}
	const int32 gross = static_cast<int32>(total);
	int32 net = gross;
	Inventory customer(buyer), merchant(seller);
	switch (currency.type) {
	case VEND_ZENY:
		if (gross > buyer.status.zeny || gross > MAX_ZENY)
			return reject(PURCHASEMC_NO_ZENY);
		if (total + seller.status.zeny > MAX_ZENY)
			return reject(PURCHASEMC_OUT_OF_STOCK);
		net = static_cast<int32>(vending_calc_tax(&seller, gross));
		if (gross > 0) {
			// 先算整单税后收入，再按累计金额分配取整差额。
			int64 subtotal = 0;
			int32 allocated = 0;
			for (auto& sale : sales) {
				subtotal += sale.gross;
				const int32 target = static_cast<int32>(subtotal * net / gross);
				sale.net = target - allocated;
				allocated = target;
			}
		}
		break;
	case VEND_CASH:
		if (!buyer.vars_ok || !seller.vars_ok || buyer.cashPoints < gross ||
			seller.cashPoints < 0 || total + seller.cashPoints > MAX_CASHPOINT ||
			pc_readaccountreg(&buyer, add_str(CASHPOINT_VAR)) != buyer.cashPoints ||
			pc_readaccountreg(&seller, add_str(CASHPOINT_VAR)) != seller.cashPoints)
			return reject(PURCHASEMC_STORE_INCORRECT, 3115);
		break;
	case VEND_ITEM:
		if (gross) {
			item token{};
			if (!customer.pay(currency.item_id, gross, token))
				return reject(PURCHASEMC_STORE_INCORRECT, 3116);
			auto result = merchant.add(token, gross, true);
			if (result != ADDITEM_SUCCESS)
				return reject(PURCHASEMC_STORE_INCORRECT, result == ADDITEM_OVERWEIGHT ? 3118 : 3117);
		}
		break;
	default:
		return reject();
	}
	for (const auto& sale : sales) {
		auto result = customer.add(sale.goods, sale.amount);
		if (result == ADDITEM_OVERWEIGHT)
			return reject(PURCHASEMC_OVERWEIGHT);
		if (result != ADDITEM_SUCCESS)
			return reject(PURCHASEMC_STORE_INCORRECT, 3117);
	}

	const auto name = PandasUtf8::utf8ToAnsi(definition->name);
	buyer.exvend.busy = seller.exvend.busy = true;
	if (!commit(buyer, seller, sales, gross, net)) {
		buyer.exvend.busy = seller.exvend.busy = false;
		return reject();
	}
	int32 remaining = 0;
	for (int32 i = 0; i < seller.vend_num; ++i) {
		seller.vending[i].amount -= amounts[i];
		if (seller.vending[i].amount > 0)
			seller.vending[remaining++] = seller.vending[i];
	}
	seller.vend_num = remaining;
	customer.publish();
	merchant.publish();
	vending_context(buyer, seller, e_vend_context::refresh);
	ShowInfo("vending: store=%d buyer=%u seller=%u currency=%u gross=%d tax=%d net=%d\n",
		seller.vender_id, buyer.status.char_id, seller.status.char_id, currency.id, gross, gross - net, net);
	notify(buyer, seller, sales, name, net);
	if (currency.type == VEND_ZENY)
		achievement_update_objective(&buyer, AG_SPEND_ZENY, 1, gross);
	customer.effects();
	merchant.effects();
	const s_vend_save trade{seller.vender_id, seller.status.char_id, buyer.status.char_id};
	auto save = [&trade](map_session_data& sd) {
		sd.exvend.saving = trade;
		const int32 result = chrif_save(&sd, CSAVE_INVENTORY | CSAVE_CART);
		sd.exvend.saving = {};
		return result;
	};
	const int32 saved_buyer = save(buyer);
	const int32 saved_seller = save(seller);
	buyer.exvend.busy = seller.exvend.busy = false;
	if (saved_buyer != 0 || saved_seller != 0) {
		vending_freeze(trade.seller, trade.store);
		ShowError("vending: save failed store=%d buyer=%u (%d) seller=%u (%d) currency=%u gross=%d net=%d\n",
			seller.vender_id, buyer.status.char_id, saved_buyer, seller.status.char_id, saved_seller,
			currency.id, gross, net);
		return;
	}
	if (seller.state.autotrade && !seller.vend_num) {
		vending_closevending(&seller);
		map_quit(&seller);
	}
}

#endif // Pandas_Extended_Vending
