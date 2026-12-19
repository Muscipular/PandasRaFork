// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "vending.hpp"

#include <cstdlib> // atoi
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <common/malloc.hpp> // aMalloc, aFree
#include <common/nullpo.hpp>
#include <common/showmsg.hpp> // ShowInfo
#include <common/strlib.hpp>
#include <common/timer.hpp>  // DIFF_TICK

#include "achievement.hpp"
#include "atcommand.hpp"
#include "battle.hpp"
#include "buyingstore.hpp" // struct s_autotrade_entry, struct s_autotrader
#include "chrif.hpp"
#include "clif.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "npc.hpp"
#include "path.hpp"
#include "pc.hpp"
#include "pc_groups.hpp"

static uint32 vending_nextid = 0; ///Vending_id counter
static DBMap *vending_db; ///DB holder the vender : charid -> map_session_data

//Autotrader
static DBMap *vending_autotrader_db; /// Holds autotrader info: char_id -> struct s_autotrader
static void vending_autotrader_remove(struct s_autotrader *at, bool remove);
static int32 vending_autotrader_free(DBKey key, DBData *data, va_list ap);

// 即使本次关闭扩展，也不能将旧版的道具或点数摊位恢复成金币摊。
enum class e_vending_schema { unknown, native, extended, blocked };
static e_vending_schema vending_schema = e_vending_schema::unknown;
static constexpr uint8 VENDING_HELD = 127;

static e_vending_schema vending_check_schema()
{
	if (vending_schema != e_vending_schema::unknown || !mmysql_handle)
		return vending_schema;

	vending_schema = e_vending_schema::blocked;
	if (Sql_Query(mmysql_handle,
		"SELECT COUNT(*), SUM(COLUMN_NAME='extended_vending_item'), "
		"SUM(COLUMN_NAME IN ('currency_id','currency_type','currency_item_id')), "
		"SUM(((COLUMN_NAME IN ('currency_id','currency_item_id') AND DATA_TYPE='int') OR "
		"(COLUMN_NAME='currency_type' AND DATA_TYPE='tinyint')) AND COLUMN_TYPE LIKE '%%unsigned%%' "
		"AND IS_NULLABLE='NO' AND COLUMN_DEFAULT='0') "
		"FROM information_schema.COLUMNS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='%s'", vendings_table) != SQL_SUCCESS ||
		Sql_NextRow(mmysql_handle) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		return vending_schema;
	}

	int32 counts[4] = {};
	for (size_t i = 0; i < 4; ++i) {
		char* data = nullptr;
		Sql_GetData(mmysql_handle, i, &data, nullptr);
		if (data)
			counts[i] = atoi(data);
	}
	Sql_FreeResult(mmysql_handle);
	if (counts[0] && !counts[1]) {
		if (counts[2] == 0)
			vending_schema = e_vending_schema::native;
		else if (counts[2] == 3 && counts[3] == 3)
			vending_schema = e_vending_schema::extended;
	}
	if (vending_schema == e_vending_schema::blocked)
		ShowError("vending: %s 币种列不完整或旧版映射未完成，已暂停露店，请检查主库升级脚本。\n", vendings_table);
	return vending_schema;
}

#ifdef Pandas_Extended_Vending
bool vending_schema_ready()
{
	return vending_check_schema() == e_vending_schema::extended;
}
#endif

static bool vending_storage_available()
{
	const auto schema = vending_check_schema();
#ifdef Pandas_Extended_Vending
	return schema == e_vending_schema::extended;
#else
	return schema == e_vending_schema::native || schema == e_vending_schema::extended;
#endif
}

static void vending_delete_record(uint32 id)
{
	if (Sql_Query(mmysql_handle,
		"DELETE v, i FROM `%s` v LEFT JOIN `%s` i ON i.`vending_id`=v.`id` WHERE v.`id`=%u",
		vendings_table, vending_items_table, id) != SQL_SUCCESS)
		Sql_ShowDebug(mmysql_handle);
}

#ifdef Pandas_Extended_Vending
// 成交后可能立即卖空下线。最后一份存档回执到达前保留摊位，按原摊号处理迟到的失败。
struct s_pending_vend_save {
	uint32 count;
	bool closed, failed;
};
static std::unordered_map<int32, s_pending_vend_save> pending_saves;

static void vending_hold(uint32 seller, int32 store) {
	if (Sql_Query(mmysql_handle, "UPDATE `%s` SET `autotrade`=%d WHERE `id`=%d AND `char_id`=%u",
		vendings_table, VENDING_HELD, store, seller) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		ShowError("vending: 留置失败，重启前请核账 store=%d seller=%u\n", store, seller);
	}
}

void vending_freeze(uint32 seller, int32 store) {
	auto* sd = map_charid2sd(seller);
	if (sd && sd->vender_id == store)
		sd->exvend.frozen = true;
	auto it = pending_saves.find(store);
	if (it != pending_saves.end())
		it->second.failed = true;
	vending_hold(seller, store);
}

void vending_track_save(int32 store) {
	++pending_saves[store].count;
}

void vending_finish_save(const s_vend_save& trade, uint8 type, uint32 aid, bool success) {
	auto it = pending_saves.find(trade.store);
	if (it == pending_saves.end())
		return;
	if (!success) {
		ShowError("vending: 存档失败或回执丢失 store=%d buyer=%u seller=%u aid=%u type=%u\n",
			trade.store, trade.buyer, trade.seller, aid, static_cast<uint32>(type));
		vending_freeze(trade.seller, trade.store);
	}
	if (--it->second.count == 0) {
		if (it->second.closed && !it->second.failed)
			vending_delete_record(trade.store);
		pending_saves.erase(it);
	}
}
#endif

/**
 * Lookup to get the vending_db outside module
 * @return the vending_db
 */
DBMap * vending_getdb()
{
	return vending_db;
}

/**
 * Create an unique vending shop id.
 * @return the next vending_id
 */
static int32 vending_getuid(void)
{
	// 会话和原生购买流程使用有符号编号，禁止绕回并覆盖留置中的记录。
	if (vending_nextid >= INT32_MAX)
		return 0;
	return ++vending_nextid;
}

/**
 * Make a player close his shop
 * @param sd : player session
 */
void vending_closevending(map_session_data* sd)
{
	nullpo_retv(sd);

	if( sd->state.vending ) {
#ifdef Pandas_Extended_Vending
		auto pending = pending_saves.find(sd->vender_id);
		if (sd->exvend.frozen || pending != pending_saves.end()) {
			if (pending != pending_saves.end()) {
				pending->second.closed = true;
				pending->second.failed |= sd->exvend.frozen;
			}
			vending_hold(sd->status.char_id, sd->vender_id);
		} else
#endif
			vending_delete_record(sd->vender_id);

		sd->state.vending = false;
		sd->vender_id = 0;
#ifdef Pandas_Extended_Vending
		sd->exvend.phase = e_vend_phase::idle;
		sd->exvend.currency = {};
#endif
		clif_closevendingboard( *sd, AREA_WOS, nullptr );
		idb_remove(vending_db, sd->status.char_id);
	}
}

/**
 * Player request a shop's item list (a player shop)
 * @param sd : player requestion the list
 * @param id : vender account id (gid)
 */
void vending_vendinglistreq(map_session_data* sd, int32 id)
{
	map_session_data* vsd;
	nullpo_retv(sd);
#ifdef Pandas_Extended_Vending
	sd->exvend.view = {};
	sd->vended_id = 0;
#endif

#ifdef Pandas_ScriptCommand_ShowVend
	npc_data* nd = map_id2nd(id);
	if (nd != nullptr && nd->vendingboard.show) {
		npc_click(sd, nd);
		return;
	}
#endif // Pandas_ScriptCommand_ShowVend

	if( (vsd = map_id2sd(id)) == nullptr )
		return;
	if( !vsd->state.vending )
		return; // not vending

	if (!pc_can_give_items(sd) || !pc_can_give_items(vsd)) { //check if both GMs are allowed to trade
		clif_displaymessage( sd->fd, msg_txt( sd, 246 ) ); // Your GM level doesn't authorize you to perform this action.
		return;
	}

#ifdef Pandas_Extended_Vending
	if (!vending_ready(*sd) || vsd == sd || vsd->exvend.frozen || vsd->exvend.busy || !vsd->exvend.currency.id
		|| (!searchstore_queryremote(*sd, id) && (sd->m != vsd->m || !check_distance_bl(sd, vsd, AREA_SIZE)))
		|| !vending_currency_restore(vsd->exvend.currency)) {
		searchstore_clearremote(*sd);
		clif_displaymessage(sd->fd, msg_txt(sd, 3141));
		return;
	}
	sd->exvend.view = { vsd->status.account_id, static_cast<uint32>(vsd->vender_id),
		vsd->exvend.currency.id, sd->exvend.revision };
#endif
	sd->vended_id = vsd->vender_id;  // register vending uid

	clif_vendinglist( *sd, *vsd );
}

/**
 * Calculates taxes for vending
 * @param sd: Vender
 * @param zeny: Total amount to tax
 * @return Total amount after taxes
 */
double vending_calc_tax(map_session_data *sd, double zeny)
{
	if (battle_config.vending_tax && zeny >= battle_config.vending_tax_min)
		zeny -= zeny * (battle_config.vending_tax / 10000.);

	return zeny;
}

/**
 * Purchase item(s) from a shop
 * @param sd : buyer player session
 * @param aid : account id of vender
 * @param uid : shop unique id
 * @param data : items data who would like to purchase \n
 *	data := {<index>.w <amount>.w }[count]
 * @param count : number of different items he's trying to buy
 */
void vending_purchasereq(map_session_data* sd, int32 aid, int32 uid, const uint8* data, int32 count)
{
	map_session_data* vsd = map_id2sd(aid);

	nullpo_retv(sd);
#ifdef Pandas_Extended_Vending
	const auto view = sd->exvend.view;
	const bool remote = searchstore_queryremote(*sd, aid);
	vending_clear_view(*sd);
	if (!vsd || vsd == sd || !vsd->state.vending || !vending_ready(*sd)
		|| sd->exvend.busy || vsd->exvend.busy || vsd->exvend.frozen
		|| view.owner != static_cast<uint32>(aid) || view.store != static_cast<uint32>(uid)
		|| uid != vsd->vender_id || view.revision != sd->exvend.revision
		|| view.currency != vsd->exvend.currency.id || !vending_currency_restore(vsd->exvend.currency)
		|| count < 1 || count > MAX_VENDING || count > vsd->vend_num
		|| !pc_can_give_items(sd) || !pc_can_give_items(vsd) || pc_cant_act(sd) || pc_isdead(sd)
		|| (!remote && (sd->m != vsd->m || !check_distance_bl(sd, vsd, AREA_SIZE)))) {
		clif_buyvending(*sd, 0, 0, PURCHASEMC_STORE_INCORRECT);
		return;
	}
	vending_purchase_extended(*sd, *vsd, data, count);
#else
	int32 i, j, cursor, w, new_ = 0, blank, vend_list[MAX_VENDING];
	double z;
	struct s_vending vending[MAX_VENDING]; // against duplicate packets
	if( vsd == nullptr || !vsd->state.vending || vsd->id == sd->id )
		return; // invalid shop

	if( vsd->vender_id != uid ) { // shop has changed
		clif_buyvending( *sd, 0, 0, PURCHASEMC_STORE_INCORRECT );  // store information was incorrect
		return;
	}

	if( !searchstore_queryremote(*sd, aid) && ( sd->m != vsd->m || !check_distance_bl(sd, vsd, AREA_SIZE) ) )
		return; // shop too far away

	searchstore_clearremote(*sd);

	if( count < 1 || count > MAX_VENDING || count > vsd->vend_num )
		return; // invalid amount of purchased items

	blank = pc_inventoryblank(sd); //number of free cells in the buyer's inventory

	// duplicate item in vending to check hacker with multiple packets
	memcpy(&vending, &vsd->vending, sizeof(vsd->vending)); // copy vending list

	// some checks
	z = 0.; // zeny counter
	w = 0;  // weight counter
	for( i = 0; i < count; i++ ) {
		int16 amount = *(uint16*)(data + 4*i + 0);
		int16 idx    = *(uint16*)(data + 4*i + 2);
		idx -= 2;

		if( amount <= 0 )
			return;

		// check of item index in the cart
		if( idx < 0 || idx >= MAX_CART )
			return;

		ARR_FIND( 0, vsd->vend_num, j, vsd->vending[j].index == idx );
		if( j == vsd->vend_num )
			return; //picked non-existing item
		else
			vend_list[i] = j;

		z += ((double)vsd->vending[j].value * (double)amount);
		if( z > (double)sd->status.zeny || z < 0. || z > (double)MAX_ZENY ) {
			clif_buyvending( *sd, idx, amount, PURCHASEMC_NO_ZENY ); // you don't have enough zeny
			return;
		}
		if( z + (double)vsd->status.zeny > (double)MAX_ZENY ) {
			clif_buyvending( *sd, idx, vsd->vending[j].amount, PURCHASEMC_OUT_OF_STOCK ); // too much zeny = overflow
			return;

		}
		w += itemdb_weight(vsd->cart.u.items_cart[idx].nameid) * amount;
		if( w + sd->weight > sd->max_weight ) {
			clif_buyvending( *sd, idx, amount, PURCHASEMC_OVERWEIGHT );
			return;
		}

		//Check to see if cart/vend info is in sync.
		if( vending[j].amount > vsd->cart.u.items_cart[idx].amount )
			vending[j].amount = vsd->cart.u.items_cart[idx].amount;

		// if they try to add packets (example: get twice or more 2 apples if marchand has only 3 apples).
		// here, we check cumulative amounts
		if( vending[j].amount < amount ) {
			// send more quantity is not a hack (an other player can have buy items just before)
			clif_buyvending( *sd, idx, vsd->vending[j].amount, PURCHASEMC_OUT_OF_STOCK );
			return;
		}

		vending[j].amount -= amount;

		switch( pc_checkadditem(sd, vsd->cart.u.items_cart[idx].nameid, amount) ) {
		case CHKADDITEM_EXIST:
			break;	//We'd add this item to the existing one (in buyers inventory)
		case CHKADDITEM_NEW:
			new_++;
			if (new_ > blank)
				return; //Buyer has no space in his inventory
			break;
		case CHKADDITEM_OVERAMOUNT:
			return; //too many items
		}
	}

	pc_payzeny(sd, (int32)z, LOG_TYPE_VENDING, vsd->status.char_id);
	achievement_update_objective(sd, AG_SPEND_ZENY, 1, (int32)z);
	z = vending_calc_tax(sd, z);
	pc_getzeny(vsd, (int32)z, LOG_TYPE_VENDING, sd->status.char_id);

	for( i = 0; i < count; i++ ) {
		int16 amount = *(uint16*)(data + 4*i + 0);
		int16 idx    = *(uint16*)(data + 4*i + 2);
		idx -= 2;
		z = 0.; // zeny counter

		// vending item
		pc_additem(sd, &vsd->cart.u.items_cart[idx], amount, LOG_TYPE_VENDING);
		vsd->vending[vend_list[i]].amount -= amount;
		z += ((double)vsd->vending[vend_list[i]].value * (double)amount);

		if( vsd->vending[vend_list[i]].amount ) {
			if( Sql_Query( mmysql_handle, "UPDATE `%s` SET `amount` = %d WHERE `vending_id` = %d and `cartinventory_id` = %d", vending_items_table, vsd->vending[vend_list[i]].amount, vsd->vender_id, vsd->cart.u.items_cart[idx].id ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		} else {
			if( Sql_Query( mmysql_handle, "DELETE FROM `%s` WHERE `vending_id` = %d and `cartinventory_id` = %d", vending_items_table, vsd->vender_id, vsd->cart.u.items_cart[idx].id ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		}

		pc_cart_delitem(vsd, idx, amount, 0, LOG_TYPE_VENDING);
		z = vending_calc_tax(sd, z);
		clif_vendingreport( *vsd, idx, amount, sd->status.char_id, (int32)z );

		//print buyer's name
		if( battle_config.buyer_name ) {
			char temp[256];
			sprintf(temp, msg_txt(sd,265), sd->status.name);
			clif_messagecolor(vsd, color_table[COLOR_LIGHT_GREEN], temp, false, SELF);
		}
	}

	// compact the vending list
	for( i = 0, cursor = 0; i < vsd->vend_num; i++ ) {
		if( vsd->vending[i].amount == 0 )
			continue;

		if( cursor != i ) { // speedup
			vsd->vending[cursor].index = vsd->vending[i].index;
			vsd->vending[cursor].amount = vsd->vending[i].amount;
			vsd->vending[cursor].value = vsd->vending[i].value;
		}

		cursor++;
	}

	vsd->vend_num = cursor;

	//Always save BOTH: customer (buyer) and vender
	if( save_settings&CHARSAVE_VENDING ) {
		chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
		chrif_save(vsd, CSAVE_INVENTORY|CSAVE_CART);
	}

	//check for @AUTOTRADE users [durf]
	if( vsd->state.autotrade ) {
		//see if there is anything left in the shop
		ARR_FIND( 0, vsd->vend_num, i, vsd->vending[i].amount > 0 );
		if( i == vsd->vend_num ) {
			//Close Vending (this was automatically done by the client, we have to do it manually for autovenders) [Skotlex]
			vending_closevending(vsd);
			map_quit(vsd);	//They have no reason to stay around anymore, do they?
		}
	}
#endif
}

/**
 * Player setup a new shop
 * @param sd : player opening the shop
 * @param message : shop title
 * @param data : itemlist data
 *	data := {<index>.w <amount>.w <value>.l}[count]
 * @param count : number of different items
 * @param at Autotrader info, or nullptr if requetsed not from autotrade persistance
 * @return 0 If success, 1 - Cannot open (die, not state.prevend, trading), 2 - No cart, 3 - Count issue, 4 - Cart data isn't saved yet, 5 - No valid item found
 */
int8 vending_openvending( map_session_data& sd, const char* message, const uint8* data, int32 count, struct s_autotrader *at ){
	int32 i, j;
	int32 vending_skill_lvl;
	char message_sql[MESSAGE_SIZE*2];
	StringBuf buf;

#ifdef Pandas_Extended_Vending
	if (sd.exvend.busy || sd.exvend.frozen || !sd.exvend.currency.id ||
		(!at && (sd.exvend.phase != e_vend_phase::editing || !vending_can_prepare(sd))) ||
		!vending_currency_restore(sd.exvend.currency)) {
		clif_openvending_ack(sd, OPENSTORE2_FAILED);
		return 1;
	}
	bool listed[MAX_CART]{};
#endif

	if ( pc_isdead(&sd) || !sd.state.prevend || pc_istrading(&sd)) {
		return 1; // can't open vendings lying dead || didn't use via the skill (wpe/hack) || can't have 2 shops at once
	}

	vending_skill_lvl = pc_checkskill(&sd, MC_VENDING);
	
	// skill level and cart check
	if( !vending_skill_lvl || !pc_iscarton(&sd) ) {
		clif_skill_fail( sd, MC_VENDING );
		sd.state.prevend = 0;
		sd.state.workinprogress = WIP_DISABLE_NONE;
		clif_openvending_ack( sd, OPENSTORE2_FAILED );
		return 2;
	}

	// check number of items in shop
	if( count < 1 || count > MAX_VENDING || count > 2 + vending_skill_lvl ) { // invalid item count
		clif_skill_fail( sd, MC_VENDING );
		sd.state.prevend = 0;
		sd.state.workinprogress = WIP_DISABLE_NONE;
		clif_openvending_ack( sd, OPENSTORE2_FAILED );
		return 3;
	}

	if (save_settings&CHARSAVE_VENDING) // Avoid invalid data from saving
		chrif_save(&sd, CSAVE_INVENTORY|CSAVE_CART);

	// filter out invalid items
	i = 0;
	int64 total = 0;
	for( j = 0; j < count; j++ ) {
		int16 index        = *(uint16*)(data + 8*j + 0);
		int16 amount       = *(uint16*)(data + 8*j + 2);
		uint32 value       = *(uint32*)(data + 8*j + 4);

		index -= 2; // offset adjustment (client says that the first cart position is 2)

		if( index < 0 || index >= MAX_CART // invalid position
		||  pc_cartitem_amount(&sd, index, amount) < 0 // invalid item or insufficient quantity
		//NOTE: official server does not do any of the following checks!
		||  !sd.cart.u.items_cart[index].identify // unidentified item
		||  sd.cart.u.items_cart[index].attribute == 1 // broken item
		||  sd.cart.u.items_cart[index].expire_time // It should not be in the cart but just in case
		||  (sd.cart.u.items_cart[index].bound && !pc_can_give_bounded_items(&sd)) // can't trade account bound items and has no permission
		||  !itemdb_cantrade(&sd.cart.u.items_cart[index], pc_get_group_level(&sd), pc_get_group_level(&sd)) ) // untradeable item
			continue;

#ifdef Pandas_Extended_Vending
		const auto& cart = sd.cart.u.items_cart[index];
		if (listed[index] || !cart.id || !cart.nameid || amount <= 0 || amount > cart.amount
			|| !value || value > static_cast<uint32>(battle_config.vending_max_value))
			continue;
		listed[index] = true;
		sd.vending[i].cart_id = cart.id;
		sd.vending[i].nameid = cart.nameid;
		sd.vending[i].db_index = static_cast<uint16>(i);
#endif
		sd.vending[i].index = index;
		sd.vending[i].amount = amount;
		sd.vending[i].value = min(value, (uint32)battle_config.vending_max_value);
		total += static_cast<int64>(sd.vending[i].value) * amount;
		i++; // item successfully added
	}

	// check if the total value of the items plus the current zeny is over the limit
	if (
#ifdef Pandas_Extended_Vending
		sd.exvend.currency.type == VEND_ZENY &&
#endif
		!battle_config.vending_over_max && (static_cast<int64>(sd.status.zeny) + total) > MAX_ZENY ) {
#if PACKETVER >= 20200819
		clif_msg_color( sd, MSI_MERCHANTSHOP_TOTA_LOVER_ZENY_ERR, color_table[COLOR_RED] );
#endif
		clif_skill_fail( sd, MC_VENDING );
		sd.state.prevend = 0;
		sd.state.workinprogress = WIP_DISABLE_NONE;
		clif_openvending_ack( sd, OPENSTORE2_FAILED );
		return 1;
	}

	if (i != j) {
		clif_displaymessage(sd.fd, msg_txt(&sd, 266)); //"Some of your items cannot be vended and were removed from the shop."
		clif_skill_fail( sd, MC_VENDING ); // custom reply packet
		sd.state.prevend = 0;
		sd.state.workinprogress = WIP_DISABLE_NONE;
		clif_openvending_ack( sd, OPENSTORE2_FAILED );
		return 5;
	}

	if( i == 0 ) { // no valid item found
		clif_skill_fail( sd, MC_VENDING ); // custom reply packet
		sd.state.prevend = 0;
		sd.state.workinprogress = WIP_DISABLE_NONE;
		clif_openvending_ack( sd, OPENSTORE2_FAILED );
		return 5;
	}

	sd.state.prevend = 0;
	sd.state.workinprogress = WIP_DISABLE_NONE;
	const int32 store_id = vending_getuid();
	auto save_failed = [&sd, store_id]() -> int8 {
		ShowError("vending_openvending: 摊位写入失败 (CID=%u, store=%d)。\n", sd.status.char_id, store_id);
#ifdef Pandas_Extended_Vending
		vending_cancel_prepare(sd);
#endif
		clif_openvending_ack(sd, OPENSTORE2_FAILED);
		return 4;
	};
	if (!store_id || !vending_storage_available())
		return save_failed();

	safestrncpy(sd.message, message, MESSAGE_SIZE);
	Sql_EscapeString(mmysql_handle, message_sql, sd.message);
	StringBuf_Init(&buf);
	// MyISAM 写入明细可能只成功一部分。完整持久化前，新的摊位永远不参加自动恢复。
	StringBuf_Printf(&buf, "INSERT INTO `%s` SET `id`=%d, `account_id`=%u, `char_id`=%u, `sex`='%c', "
		"`map`='%s', `x`=%d, `y`=%d, `title`='%s', `autotrade`=0, `body_direction`='%d', `head_direction`='%d', `sit`='%d'",
		vendings_table, store_id, sd.status.account_id, sd.status.char_id, sd.status.sex == SEX_FEMALE ? 'F' : 'M',
		map_getmapdata(sd.m)->name, sd.x, sd.y, message_sql, at ? at->dir : sd.ud.dir,
		at ? at->head_dir : sd.head_dir, at ? at->sit : pc_issit(&sd));
#ifdef Pandas_Extended_Vending
	const auto& currency = sd.exvend.currency;
	StringBuf_Printf(&buf, ", `currency_id`=%u, `currency_type`=%u, `currency_item_id`=%u",
		currency.id, static_cast<uint32>(currency.type), currency.item_id);
#endif
	if (Sql_QueryStr(mmysql_handle, StringBuf_Value(&buf)) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		return save_failed();
	}

	StringBuf_Clear(&buf);
	StringBuf_Printf(&buf, "INSERT INTO `%s`(`vending_id`,`index`,`cartinventory_id`,`amount`,`price`) VALUES", vending_items_table);
	for (j = 0; j < i; j++) {
		StringBuf_Printf(&buf, "(%d,%d,%u,%d,%u)", store_id, j, static_cast<uint32>(sd.cart.u.items_cart[sd.vending[j].index].id), sd.vending[j].amount, sd.vending[j].value);
		if (j < i-1)
			StringBuf_AppendStr(&buf, ",");
	}
	if (Sql_QueryStr(mmysql_handle, StringBuf_Value(&buf)) != SQL_SUCCESS || Sql_NumRowsAffected(mmysql_handle) != static_cast<uint64>(i) ||
		(at && (Sql_Query(mmysql_handle, "UPDATE `%s` SET `autotrade`=1 WHERE `id`=%d", vendings_table, store_id) != SQL_SUCCESS ||
			Sql_NumRowsAffected(mmysql_handle) != 1))) {
		Sql_ShowDebug(mmysql_handle);
		vending_delete_record(store_id);
		return save_failed();
	}

	if (at)
		vending_delete_record(at->id);
	sd.vender_id = store_id;
	sd.vend_num = i;
	sd.state.vending = true;
#ifdef Pandas_Extended_Vending
	sd.exvend.phase = e_vend_phase::open;
#endif
	clif_openvending( sd );
	clif_showvendingboard( sd );

	idb_put(vending_db, sd.status.char_id, &sd);

	return 0;
}

/**
 * Checks if an item is being sold in given player's vending.
 * @param sd : vender session (player)
 * @param nameid : item id
 * @return 0:not selling it, 1: yes
 */
bool vending_search( const map_session_data* sd, t_itemid nameid )
{
	int32 i;

	if( !sd->state.vending ) { // not vending
		return false;
	}

	ARR_FIND( 0, sd->vend_num, i, sd->cart.u.items_cart[sd->vending[i].index].nameid == nameid );
	if( i == sd->vend_num ) { // not found
		return false;
	}

	return true;
}

/**
 * Searches for all items in a vending, that match given ids, price and possible cards.
 * @param sd : The vender session to search into
 * @param s : parameter of the search (see s_search_store_search)
 * @return Whether or not the search should be continued.
 */
bool vending_searchall( const map_session_data* sd, const struct s_search_store_search* s )
{
#ifdef Pandas_Extended_Vending
	if (sd->exvend.frozen || !sd->exvend.currency.id)
		return true;
#endif
	int32 i, c, slot;
	uint32 idx, cidx;
	const item* it;

	if( !sd->state.vending ) // not vending
		return true;

	for( idx = 0; idx < s->item_count; idx++ ) {
		ARR_FIND( 0, sd->vend_num, i, sd->cart.u.items_cart[sd->vending[i].index].nameid == s->itemlist[idx].itemId );
		if( i == sd->vend_num ) { // not found
			continue;
		}
		it = &sd->cart.u.items_cart[sd->vending[i].index];

		if( s->min_price && s->min_price > sd->vending[i].value ) { // too low price
			continue;
		}

		if( s->max_price && s->max_price < sd->vending[i].value ) { // too high price
			continue;
		}

		if( s->card_count ) { // check cards
			if( itemdb_isspecial(it->card[0]) ) { // something, that is not a carded
				continue;
			}
			slot = itemdb_slots(it->nameid);

			for( c = 0; c < slot && it->card[c]; c ++ ) {
				ARR_FIND( 0, s->card_count, cidx, s->cardlist[cidx].itemId == it->card[c] );
				if( cidx != s->card_count ) { // found
					break;
				}
			}

			if( c == slot || !it->card[c] ) { // no card match
				continue;
			}
		}

		// Check if the result set is full
		if( s->search_sd->searchstore.items.size() >= (uint32)battle_config.searchstore_maxresults ){
			return false;
		}

		std::shared_ptr<s_search_store_info_item> ssitem = std::make_shared<s_search_store_info_item>();

		ssitem->store_id = sd->vender_id;
#ifdef Pandas_Extended_Vending
		ssitem->currency_id = sd->exvend.currency.id;
#endif
		ssitem->account_id = sd->status.account_id;
		safestrncpy( ssitem->store_name, sd->message, sizeof( ssitem->store_name ) );
		ssitem->nameid = it->nameid;
		ssitem->amount = sd->vending[i].amount;
		ssitem->price = sd->vending[i].value;
		for( int32 j = 0; j < MAX_SLOTS; j++ ){
			ssitem->card[j] = it->card[j];
		}
		ssitem->refine = it->refine;
		ssitem->enchantgrade = it->enchantgrade;

		s->search_sd->searchstore.items.push_back( ssitem );
	}

	return true;
}

/**
* Open vending for Autotrader
* @param sd Player as autotrader
*/
void vending_reopen( map_session_data& sd )
{
	struct s_autotrader *at = nullptr;
	int8 fail = -1;

	// Open vending for this autotrader
	at = (struct s_autotrader *)uidb_get(vending_autotrader_db, sd.status.char_id);
	bool valid = at && at->sd == &sd && at->account_id == sd.status.account_id && at->count && at->entries;
#ifdef Pandas_Extended_Vending
	// 鉴权和读取手推车期间可能发生重载，使用保存的快照再次核对。
	if (valid) {
		sd.exvend.currency = at->currency;
		valid = vending_currency_restore(sd.exvend.currency);
	}
#endif
	if (valid) {
		uint8 *data, *p;
		uint16 j, count;

		// Init vending data for autotrader
		CREATE(data, uint8, at->count * 8);

		for (j = 0, p = data, count = at->count; j < at->count; j++) {
			struct s_autotrade_entry *entry = at->entries[j];
			uint16 *index = (uint16*)(p + 0);
			uint16 *amount = (uint16*)(p + 2);
			uint32 *value = (uint32*)(p + 4);

			// Find item position in cart
			ARR_FIND(0, MAX_CART, entry->index, sd.cart.u.items_cart[entry->index].id == entry->cartinventory_id);

			if (entry->index == MAX_CART || (!itemdb_isstackable(sd.cart.u.items_cart[entry->index].nameid) && entry->amount != 1)) {
				valid = false;
				break;
			}

			*index = entry->index + 2;
			*amount = entry->amount;
			*value = entry->price;

			p += 8;
		}

		sd.state.prevend = 1; // Set him into a hacked prevend state
		sd.state.autotrade = 1;
#ifdef Pandas_Struct_Autotrade_Extend
		sd.state.autotrade |= AUTOTRADE_VENDING;
#endif // Pandas_Struct_Autotrade_Extend

		// Make sure abort all NPCs
		npc_event_dequeue(&sd);
		pc_cleareventtimer(&sd);

		// Open the vending again
		if (valid && (fail = vending_openvending(sd, at->title, data, count, at)) == 0) {
			// Make vendor look perfect
			pc_setdir(&sd, at->dir, at->head_dir);
			clif_changed_dir(sd, AREA_WOS);
			if( at->sit ) {
				pc_setsit(&sd);
				skill_sit(&sd, 1);
				clif_sitting(sd);
			}

			// Immediate save
			chrif_save(&sd, CSAVE_AUTOTRADE);

			ShowInfo("Vending loaded for '" CL_WHITE "%s" CL_RESET "' with '" CL_WHITE "%d" CL_RESET "' items at " CL_WHITE "%s (%d,%d)" CL_RESET "\n",
				sd.status.name, count, mapindex_id2name(sd.mapindex), sd.x, sd.y);
		}
		aFree(data);
	}

	if (at) {
		vending_autotrader_remove(at, true);
	}

	if (fail != 0) {
		ShowError("vending_reopen: (Error:%d) Load failed for autotrader '" CL_WHITE "%s" CL_RESET "' (CID=%d/AID=%d)\n", fail, sd.status.name, sd.status.char_id, sd.status.account_id);
		// pc_autotrade_timer 在检查两种商店的恢复结果后统一下线。
		sd.state.prevend = 0;
	}
}

static uint32 vending_read_uint(size_t column)
{
	char* data = nullptr;
	Sql_GetData(mmysql_handle, column, &data, nullptr);
	return data ? static_cast<uint32>(strtoul(data, nullptr, 10)) : 0;
}

static bool vending_load_items(s_autotrader& at)
{
	if (Sql_Query(mmysql_handle, "SELECT `cartinventory_id`,`amount`,`price` FROM `%s` "
		"WHERE `vending_id`=%u ORDER BY `index`", vending_items_table, at.id) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	const uint64 count = Sql_NumRows(mmysql_handle);
	if (!count || count > MAX_VENDING) {
		Sql_FreeResult(mmysql_handle);
		return false;
	}
	CREATE(at.entries, s_autotrade_entry*, count);
	while (at.count < count && Sql_NextRow(mmysql_handle) == SQL_SUCCESS) {
		const uint32 cart_id = vending_read_uint(0);
		const uint32 amount = vending_read_uint(1);
		const uint32 price = vending_read_uint(2);
		uint16 j;
		ARR_FIND(0, at.count, j, at.entries[j]->cartinventory_id == cart_id);
		if (!cart_id || j < at.count || !amount || amount > INT16_MAX || price > static_cast<uint32>(battle_config.vending_max_value))
			break;
		s_autotrade_entry* entry;
		CREATE(entry, s_autotrade_entry, 1);
		entry->cartinventory_id = cart_id;
		entry->amount = static_cast<uint16>(amount);
		entry->price = price;
		at.entries[at.count++] = entry;
	}
	Sql_FreeResult(mmysql_handle);
	return at.count == count;
}

void do_init_vending_autotrade(void)
{
	if (!vending_storage_available()) {
		ShowError("vending: 未完成露店数据库升级，暂停恢复及开店。\n");
		vending_schema = e_vending_schema::blocked;
		return;
	}
	// 普通在线摊位无需恢复。离线摊位与明细一直保留到对应的新摊位持久化成功。
	if (Sql_Query(mmysql_handle, "DELETE v,i FROM `%s` v LEFT JOIN `%s` i ON i.`vending_id`=v.`id` "
		"WHERE v.`autotrade`=0", vendings_table, vending_items_table) != SQL_SUCCESS ||
		Sql_Query(mmysql_handle, "SELECT GREATEST(IFNULL((SELECT MAX(`id`) FROM `%s` WHERE `id`<=%d),0),"
			"IFNULL((SELECT MAX(`vending_id`) FROM `%s` WHERE `vending_id`<=%d),0))",
			vendings_table, INT32_MAX, vending_items_table, INT32_MAX) != SQL_SUCCESS ||
		Sql_NextRow(mmysql_handle) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		vending_schema = e_vending_schema::blocked;
		return;
	}
	vending_nextid = vending_read_uint(0);
	Sql_FreeResult(mmysql_handle);

	const char* columns = vending_schema == e_vending_schema::extended ? "`currency_id`,`currency_type`,`currency_item_id`" : "0,0,0";
	if (Sql_Query(mmysql_handle, "SELECT `id`,`account_id`,`char_id`,`sex`,`title`,`body_direction`,`head_direction`,`sit`,%s "
		"FROM `%s` WHERE `autotrade` IN (1,3) ORDER BY `account_id`,`id`", columns, vendings_table) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		vending_schema = e_vending_schema::blocked;
		return;
	}
	std::vector<s_autotrader> pending;
	std::unordered_set<uint32> conflicts;
	uint32 previous_account = 0;
	int32 result;
	while ((result = Sql_NextRow(mmysql_handle)) == SQL_SUCCESS) {
		s_autotrader at{};
		at.id = vending_read_uint(0);
		at.account_id = vending_read_uint(1);
		at.char_id = vending_read_uint(2);
		if (previous_account == at.account_id)
			conflicts.insert(at.account_id);
		previous_account = at.account_id;
		char* data = nullptr;
		Sql_GetData(mmysql_handle, 3, &data, nullptr);
		at.sex = data[0] == 'F' ? SEX_FEMALE : SEX_MALE;
		Sql_GetData(mmysql_handle, 4, &data, nullptr);
		safestrncpy(at.title, data, MESSAGE_SIZE);
		at.dir = battle_config.feature_autotrade_direction >= 0 ? battle_config.feature_autotrade_direction : vending_read_uint(5);
		at.head_dir = battle_config.feature_autotrade_head_direction >= 0 ? battle_config.feature_autotrade_head_direction : vending_read_uint(6);
		at.sit = battle_config.feature_autotrade_sit >= 0 ? battle_config.feature_autotrade_sit : vending_read_uint(7);
#ifdef Pandas_Extended_Vending
		at.currency = { vending_read_uint(8), static_cast<uint8>(vending_read_uint(9)), vending_read_uint(10) };
		auto currency = at.currency;
		const bool valid = vending_currency_restore(currency);
#else
		const bool valid = !vending_read_uint(8) && !vending_read_uint(9) && !vending_read_uint(10);
#endif
		if (!valid || !battle_config.feature_autotrade) {
			ShowWarning("vending: 币种不符或功能关闭，留置离线摊位 %u (CID=%u)。\n", at.id, at.char_id);
			continue;
		}
		pending.push_back(at);
	}
	Sql_FreeResult(mmysql_handle);
	// 未恢复记录不参与下一次自动登录。由管理员核账后再决定是否重新开放。
	if (result != SQL_NO_DATA || Sql_Query(mmysql_handle, "UPDATE `%s` SET `autotrade`=%d WHERE `autotrade` IN (1,3)",
		vendings_table, VENDING_HELD) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
		vending_schema = e_vending_schema::blocked;
		return;
	}

	uint32 items = 0;
	for (const auto& record : pending) {
		if (!record.account_id || !record.char_id || conflicts.count(record.account_id) ||
			map_id2sd(record.account_id) || chrif_search(record.account_id) || uidb_get(vending_autotrader_db, record.char_id)) {
			ShowWarning("vending: 账号冲突，留置离线摊位 %u (CID=%u)。\n", record.id, record.char_id);
			continue;
		}
		s_autotrader* at;
		CREATE(at, s_autotrader, 1);
		*at = record;
		if (!vending_load_items(*at)) {
			ShowWarning("vending: 商品明细无效或读取失败，留置离线摊位 %u (CID=%u)。\n", at->id, at->char_id);
			vending_autotrader_remove(at, false);
			continue;
		}
		items += at->count;
		CREATE(at->sd, map_session_data, 1);
		new (at->sd) map_session_data();
		pc_setnewpc(at->sd, at->account_id, at->char_id, 0, gettick(), at->sex, 0);
#ifndef Pandas_Struct_Autotrade_Extend
		at->sd->state.autotrade = 1|2;
#else
		at->sd->state.autotrade = AUTOTRADE_ENABLED | AUTOTRADE_VENDING;
#endif
		if (battle_config.autotrade_monsterignore)
			at->sd->state.block_action |= PCBLOCK_IMMUNE;
		else
			at->sd->state.block_action &= ~PCBLOCK_IMMUNE;
#ifdef Pandas_Struct_Map_Session_Data_Autotrade_Configure
		at->sd->pandas.at_dir = at->dir;
		at->sd->pandas.at_head_dir = at->head_dir;
		at->sd->pandas.at_sit = at->sit;
#endif
		uidb_put(vending_autotrader_db, at->char_id, at);
		chrif_authreq(at->sd, true);
	}
	ShowStatus("Done loading '" CL_WHITE "%d" CL_RESET "' vending autotraders with '" CL_WHITE "%d" CL_RESET "' items.\n", db_size(vending_autotrader_db), items);
}

#ifdef Pandas_Fix_When_Relogin_Then_Clear_Autotrade_Store
void vending_autotrader_cleardb(map_session_data* sd)
{
	nullpo_retv(sd);

	if (vending_storage_available() && Sql_Query(mmysql_handle,
		"DELETE v,i FROM `%s` v LEFT JOIN `%s` i ON i.`vending_id`=v.`id` WHERE v.`account_id`=%u AND v.`autotrade`<>%d",
		vendings_table, vending_items_table, sd->status.account_id, VENDING_HELD) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
	}
}
#endif // Pandas_Fix_When_Relogin_Then_Clear_Autotrade_Store

/**
 * Remove an autotrader's data
 * @param at Autotrader
 * @param remove If true will removes from vending_autotrader_db
 **/
static void vending_autotrader_remove(struct s_autotrader *at, bool remove) {
	nullpo_retv(at);
	if (at->entries) {
		uint16 i = 0;
		for (i = 0; i < at->count; i++) {
			if (at->entries[i])
				aFree(at->entries[i]);
		}
		aFree(at->entries);
	}
	if (remove)
		uidb_remove(vending_autotrader_db, at->char_id);
	aFree(at);
}

/**
* Clear all autotraders
* @author [Cydh]
*/
static int32 vending_autotrader_free(DBKey key, DBData *data, va_list ap) {
	struct s_autotrader *at = (struct s_autotrader *)db_data2ptr(data);
	if (at)
		vending_autotrader_remove(at, false);
	return 0;
}

/**
* Update vendor location
* @param sd: Player's session data
*/
void vending_update(map_session_data &sd)
{
#ifdef Pandas_Extended_Vending
	if (sd.exvend.frozen) {
		vending_hold(sd.status.char_id, sd.vender_id);
		return;
	}
#endif
	int32 autotrade = sd.state.autotrade;
#ifdef Pandas_Struct_Autotrade_Extend
	autotrade &= ~AUTOTRADE_VENDING;
#endif
	if (Sql_Query(mmysql_handle, "UPDATE `%s` SET `map` = '%s', `x` = '%d', `y` = '%d', `body_direction` = '%d', `head_direction` = '%d', `sit` = '%d', `autotrade` = '%d' WHERE `id` = '%d'",
		vendings_table, map_getmapdata(sd.m)->name, sd.x, sd.y, sd.ud.dir, sd.head_dir, pc_issit(&sd), autotrade,
		sd.vender_id
	) != SQL_SUCCESS) {
		Sql_ShowDebug(mmysql_handle);
	}
}

/**	
 * Initialise the vending module
 * called in map::do_init
 */
void do_final_vending(void)
{
	db_destroy(vending_db);
	vending_autotrader_db->destroy(vending_autotrader_db, vending_autotrader_free);
}

/**
 * Destory the vending module
 * called in map::do_final
 */
void do_init_vending(void)
{
	vending_db = idb_alloc(DB_OPT_BASE);
	vending_autotrader_db = uidb_alloc(DB_OPT_BASE);
	vending_nextid = 0;
}
