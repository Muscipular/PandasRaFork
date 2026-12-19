// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "storage.hpp"

#if PACKETVER >= 20260916
#include <algorithm>
#if defined(Pandas_ScriptCommand_GetInventoryList) || defined(Pandas_ScriptCommand_GetInventoryInfo)
#include "npc.hpp"
#endif
#endif
#include <cstdlib>
#include <cstring>
#include <map>

#include <common/cbasetypes.hpp>
#include <common/nullpo.hpp>
#include <common/showmsg.hpp>
#include <common/utilities.hpp>

#include "battle.hpp"
#include "chrif.hpp"
#include "clif.hpp"
#include "guild.hpp"
#include "intif.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "map.hpp" // map_session_data
#if defined(Pandas_NpcFilter_STORAGE_ADD) || defined(Pandas_NpcFilter_STORAGE_DEL)
#include "npc.hpp"
#endif // Pandas_NpcFilter_STORAGE_ADD || Pandas_NpcFilter_STORAGE_DEL
#include "packets.hpp"
#include "pc.hpp"
#include "pc_groups.hpp"

using namespace rathena;

std::unordered_map<uint16, std::shared_ptr<struct s_storage_table>> storage_db;

///Databases of guild_storage : int32 guild_id -> struct guild_storage
std::map<int32, struct s_storage> guild_storage_db;

/**
 * Get storage name
 * @param id Storage ID
 * @return Storage name or "Storage" if not found
 **/
const char *storage_getName(uint8 id) {
	std::shared_ptr<struct s_storage_table> storage = util::umap_find( storage_db, (uint16)id );

	if( storage ){
		return storage->name;
	}

	return "Storage";
}

/**
 * Check if sotrage ID is valid
 * @param id Storage ID
 * @return True:Valid, False:Invalid
 **/
bool storage_exists(uint8 id) {
	return util::umap_find( storage_db, (uint16)id ) != nullptr;
}

#if PACKETVER >= 20260916
static uint8 page_ids[200], page_count[2];
static constexpr t_tick STORAGE_PAGE_TIMEOUT = 8000;

void storage_page_catalog() {
	// 重连后目录可能变化，不能在已打开的窗口里重新分配标签。
	map_foreachpc([](map_session_data* sd, va_list) -> int32 {
		if (sd->storage_page.current || sd->storage_page.timer != INVALID_TIMER)
			storage_page_close(sd);
		return 0;
	});

	bool seen[200] = {}, invalid[2] = {};
	page_count[0] = page_count[1] = 0;
	for (const auto& entry : storage_db) {
		const auto& stor = *entry.second;
		uint8 number = stor.page;
		if (!number || number == 100 || number >= 200)
			continue;
		const int group = number / 100;
		if (seen[number] || !stor.max_num || stor.max_num > MAX_STORAGE || !stor.table[0])
			invalid[group] = true;
		for (const auto& other : storage_db) {
			if (other.first != entry.first && strcmpi(stor.table, other.second->table) == 0)
				invalid[group] = true;
		}
		seen[number] = true;
		page_ids[number] = stor.id;
		page_count[group] = std::max<uint8>(page_count[group], number % 100);
	}
	for (int group = 0; group < 2; ++group) {
		for (int i = 1; i <= page_count[group]; ++i)
			if (!seen[group * 100 + i])
				invalid[group] = true;
		if (invalid[group]) {
			ShowError("Invalid storage page group %d. Check Page, Table and Max in inter_server.yml.\n", group + 1);
			page_count[group] = 0;
		}
	}
}

static uint8 storage_page_count(const map_session_data* sd, int group) {
	int64 count = pc_readreg2(sd, group ? "#NYANG_STORAGE_COUNT" : "#KAFRA_STORAGE_COUNT");
	return static_cast<uint8>(std::min<int64>(page_count[group], std::max<int64>(group ? 0 : 1, count)));
}

static void storage_page_open(map_session_data* sd, const s_storage& stor) {
	auto& page = sd->storage_page;
	auto& counts = page.counts;
	counts[0] = storage_page_count(sd, 0);
	counts[1] = storage_page_count(sd, 1);
	auto entry = storage_db.find(stor.stor_id);
	uint8 number = entry == storage_db.end() ? 0 : entry->second->page;
	int group = number > 100;
	page.mode = (stor.state.get ? STOR_MODE_GET : 0) | (stor.state.put ? STOR_MODE_PUT : 0);
	if (!number || number == 100 || number >= 200 || number % 100 > counts[group]) {
		// 脚本直开的独立单页只借用首个显示号，绝不据此重新查找物理仓库。
		counts[group] = 1;
		counts[!group] = 0;
		number = group ? 101 : 1;
	}
	page.current = number;
	page.last_change = gettick();
	clif_storage_page_counts(*sd, counts[0], counts[1]);
	clif_storage_page_result(*sd, number, 0);
}

static TIMER_FUNC(storage_page_timeout);

static void storage_page_finish(map_session_data* sd, bool failed) {
	auto& page = sd->storage_page;
	if (page.timer != INVALID_TIMER)
		delete_timer(page.timer, storage_page_timeout);
	// 只有替换扩展仓缓存才会异步等待。取消时保留脏数据，忽略迟到的保存回执。
	if (page.target_id && sd->premiumStorage.stor_id != page.target_id) {
		if (!page.load[1])
			page.save[1] = 0;
		page.load[1] = 0;
	}
	page.timer = INVALID_TIMER;
	page.target = page.target_id = 0;
	if (failed && page.current) {
		clif_storage_page_result(*sd, page.current, 2);
		if (page.refresh_pending)
			clif_refresh_storagewindow(sd);
	}
}

static TIMER_FUNC(storage_page_timeout) {
	map_session_data* sd = map_id2sd(id);
	if (sd && sd->storage_page.timer == tid) {
		sd->storage_page.timer = INVALID_TIMER;
		storage_page_finish(sd, true);
	}
	return 0;
}

void storage_page_cancel(map_session_data* sd, bool quitting) {
	auto& page = sd->storage_page;
	if (page.timer != INVALID_TIMER)
		storage_page_finish(sd, false);
	if (page.current && sd->storage.type == TABLE_STORAGE)
		sd->storage.state.get = sd->storage.state.put = 1;
	page.current = page.counts[0] = page.counts[1] = 0;
	page.refresh_pending = false;
	page.mode = STOR_MODE_ALL;
#if defined(Pandas_ScriptCommand_GetInventoryList) || defined(Pandas_ScriptCommand_GetInventoryInfo)
	if (quitting && page.script_rid) {
		page.load[1] = 0;
		if (page.script_rid == sd->id)
			page.script_id = 0;
		storage_page_loaded(sd, nullptr);
	}
#endif
}

void storage_page_close(map_session_data* sd) {
	if (sd->state.storage_flag == 1)
		storage_storageclose(sd);
	else if (sd->state.storage_flag == 3)
		storage_premiumStorage_close(sd);
	else
		storage_page_cancel(sd);
}

static bool storage_page_busy(const map_session_data* sd) {
	return sd->state.trading || sd->state.vending || sd->state.buyingstore || sd->state.prevend ||
		sd->state.autotrade || sd->state.banking || sd->state.callshop;
}

static bool storage_page_allowed(const map_session_data* sd, uint16 number) {
	const auto& page = sd->storage_page;
	int group = page.current / 100;
	return number / 100 == group && number % 100 != 0 && number % 100 <= page.counts[group] &&
		number % 100 <= storage_page_count(sd, group);
}

// 目标数据和权限就绪后才替换共用缓存。首开仍走原扩展仓入口。
static void storage_page_commit(map_session_data* sd, const s_storage& data) {
	auto& page = sd->storage_page;
	uint8 id = page.target_id;
	auto& stor = id ? sd->premiumStorage : sd->storage;
	auto entry = storage_db.find(id);
	if (!sd->state.active || !pc_can_give_items(sd) || (page.target && storage_page_busy(sd)) ||
		entry == storage_db.end() || data.id != sd->status.account_id || data.type != TABLE_STORAGE ||
		data.stor_id != id || data.max_amount > MAX_STORAGE || data.lock ||
		(page.target && id && data.max_amount != entry->second->max_num) ||
		(&stor != &data && (stor.dirty || data.dirty || data.status)) ||
		(page.target ? (!storage_page_allowed(sd, page.target) || page_ids[page.target] != id ||
			(sd->state.storage_flag != 1 && sd->state.storage_flag != 3)) : sd->state.storage_flag != 0)) {
		storage_page_finish(sd, true);
		return;
	}
	if (&stor != &data)
		stor = data;
	stor.state.get = (page.mode & STOR_MODE_GET) != 0;
	stor.state.put = (page.mode & STOR_MODE_PUT) != 0;
	uint8 target = page.target;
	storage_page_finish(sd, false);
	if (!target) {
		storage_premiumStorage_open(sd);
		return;
	}
	if (id && sd->state.storage_flag == 1)
		sd->storage.state.get = sd->storage.state.put = 1;
	sd->state.storage_flag = id ? 3 : 1;
	page.current = target;
	page.last_change = gettick();
	if (page.refresh_pending)
		return clif_refresh_storagewindow(sd);
	storage_sortitem(stor.u.items_storage, ARRAYLENGTH(stor.u.items_storage));
	clif_storage_page_result(*sd, target, 0);
	clif_storagelist(sd, stor.u.items_storage, ARRAYLENGTH(stor.u.items_storage), storage_getName(id));
	clif_updatestorageamount(*sd, stor.amount, stor.max_amount);
}

static bool storage_page_prepare(map_session_data* sd) {
	auto& page = sd->storage_page;
	uint8 id = page.target_id;
	auto& stor = id ? sd->premiumStorage : sd->storage;
	if (stor.stor_id == id) {
		storage_page_commit(sd, stor);
		return sd->state.storage_flag != 0;
	}
	if (stor.dirty || !intif_storage_request(sd, TABLE_STORAGE, id, page.mode)) {
		storage_page_finish(sd, true);
		return false;
	}
	return true;
}

void storage_page_saved(map_session_data* sd, bool success) {
	auto& page = sd->storage_page;
	if (page.timer == INVALID_TIMER || page.load[1])
		return;
	if (!success || sd->premiumStorage.dirty)
		storage_page_finish(sd, true);
	else
		storage_page_prepare(sd);
}

static bool storage_page_begin(map_session_data* sd, uint8 id, uint8 target, uint8 mode) {
	auto& page = sd->storage_page;
	const bool replace = id && sd->premiumStorage.stor_id != id;
	if (replace && page.load[1])
		return false;
	page.target = target;
	page.target_id = id;
	page.mode = mode;
	if (replace)
		page.timer = add_timer(gettick() + STORAGE_PAGE_TIMEOUT, storage_page_timeout, sd->id, 0);

	// 沿用退出仓库时的保存策略，不清空窗口。只有被覆盖的缓存必须等保存成功。
	const bool save_normal = target && sd->state.storage_flag == 1 && sd->storage.dirty;
	if (save_normal)
		storage_storage_quit(sd, 0);
	if (sd->premiumStorage.dirty && (replace || sd->state.storage_flag == 3)
		&& !(save_normal && (save_settings & CHARSAVE_STORAGE)))
		storage_premiumStorage_quit(sd);
	if (!replace || !sd->premiumStorage.dirty)
		return storage_page_prepare(sd);
	if (!page.save[1]) {
		storage_page_finish(sd, true);
		return false;
	}
	return true;
}

void storage_page_select(map_session_data* sd, uint16 number) {
	auto& page = sd->storage_page;
	if (!page.current || page.timer != INVALID_TIMER || (sd->state.storage_flag != 1 && sd->state.storage_flag != 3))
		return;
	if (number == page.current)
		return clif_storage_page_result(*sd, page.current, 3);
	if (!storage_page_allowed(sd, number))
		return clif_storage_page_result(*sd, page.current, 5);
	if (DIFF_TICK(gettick(), page.last_change) < 500)
		return clif_storage_page_result(*sd, page.current, 4);
	uint8 id = page_ids[number];
	if (storage_page_busy(sd) || (id && id != sd->premiumStorage.stor_id && page.load[1]))
		return clif_storage_page_result(*sd, page.current, 1);
	if (!pc_can_give_items(sd) || !storage_exists(id) || !chrif_isconnected())
		return clif_storage_page_result(*sd, page.current, 2);
	storage_page_begin(sd, id, static_cast<uint8>(number), page.mode);
}

#if defined(Pandas_ScriptCommand_GetInventoryList) || defined(Pandas_ScriptCommand_GetInventoryInfo)
static TIMER_FUNC(storage_query_timeout) {
	map_session_data* sd = map_id2sd(id);
	if (sd && sd->storage_page.query_timer == tid) {
		sd->storage_page.query_timer = INVALID_TIMER;
		sd->storage_page.load[1] = 0;
		storage_page_loaded(sd, nullptr);
	}
	return 0;
}

bool storage_page_query(map_session_data* sd, script_state* st, uint8 id) {
	auto& page = sd->storage_page;
	if (page.timer != INVALID_TIMER || page.load[1] || !st->rid || !intif_storage_request(sd, TABLE_STORAGE, id, STOR_MODE_ALL))
		return false;
	page.script_rid = st->rid;
	page.script_id = st->id;
	page.query_timer = add_timer(gettick() + STORAGE_PAGE_TIMEOUT, storage_query_timeout, sd->id, 0);
	return true;
}
#endif

void storage_page_loaded(map_session_data* sd, s_storage* data) {
	auto& page = sd->storage_page;
#if defined(Pandas_ScriptCommand_GetInventoryList) || defined(Pandas_ScriptCommand_GetInventoryInfo)
	if (page.script_rid) {
		// 只在 RERUNLINE 执行期间借用查询结果，不写入正在使用的扩展仓。
		map_session_data* owner = map_id2sd(page.script_rid);
		page.script_rid = 0;
		if (page.query_timer != INVALID_TIMER)
			delete_timer(page.query_timer, storage_query_timeout);
		page.query_timer = INVALID_TIMER;
		if (owner && owner->npc_id && owner->st && owner->st->id == page.script_id &&
			owner->st->waiting_premium_storage && owner->st->state == RERUNLINE) {
			int32 aid = sd->id;
			page.query_result = data;
			npc_scriptcont(owner, owner->npc_id, false);
			if (map_id2sd(aid) == sd)
				page.query_result = nullptr;
		}
		return;
	}
#endif
	if (page.timer == INVALID_TIMER)
		return;
	if (!data)
		storage_page_finish(sd, true);
	else
		storage_page_commit(sd, *data);
}
#endif // PACKETVER >= 20260916

/**
 * Storage item comparator (for qsort)
 * sort by itemid and amount
 * @param _i1 : item a
 * @param _i2 : item b
 * @return i1<=>i2
 */
static int32 storage_comp_item(const void *_i1, const void *_i2)
{
	struct item *i1 = (struct item *)_i1;
	struct item *i2 = (struct item *)_i2;

	if (i1->nameid == i2->nameid)
		return 0;
	else if (!(i1->nameid) || !(i1->amount))
		return 1;
	else if (!(i2->nameid) || !(i2->amount))
		return -1;

	return i1->nameid - i2->nameid;
}

/**
 * Sort item by storage_comp_item (nameid)
 * used when we open up our storage or guild_storage
 * @param items : list of items to sort
 * @param size : number of item in list
 */
void storage_sortitem(struct item* items, uint32 size)
{
	nullpo_retv(items);

	if( battle_config.client_sort_storage )
		qsort(items, size, sizeof(struct item), storage_comp_item);
}

/**
 * Initiate storage module
 * Called from map.cpp::do_init()
 */
void do_init_storage(void)
{
}

/**
 * Destroy storage module
 * @author : [MC Cameri]
 * Called from map.cpp::do_final()
 */
void do_final_storage(void)
{
	guild_storage_db.clear();
	storage_db.clear();
}

/**
 * Function to be invoked upon server reconnection to char. To save all 'dirty' storages
 * @author [Skotlex]
 */
void do_reconnect_storage(void){
	for( const auto& entry : guild_storage_db ){
		struct s_storage stor = entry.second;

		// Save closed storages.
		if( stor.dirty && stor.status == 0 ){
			storage_guild_storagesave(0, stor.id, 0);
		}
	}
}

/**
 * Player attempt tp open his storage.
 * @param sd : player
 * @return  0:success, 1:fail
 */
int32 storage_storageopen(map_session_data *sd)
{
	nullpo_ret(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.timer != INVALID_TIMER || sd->storage.type != TABLE_STORAGE)
		return 1;
#endif
	if(sd->state.storage_flag)
		return 1; //Already open?

	if( !pc_can_give_items(sd) ) { // check is this GM level is allowed to put items to storage
		clif_displaymessage( sd->fd, msg_txt( sd, 246 ) ); // Your GM level doesn't authorize you to perform this action.
		return 1;
	}

	sd->state.storage_flag = 1;
	storage_sortitem(sd->storage.u.items_storage, ARRAYLENGTH(sd->storage.u.items_storage));
#if PACKETVER >= 20260916
	storage_page_open(sd, sd->storage);
#endif
	clif_storagelist(sd, sd->storage.u.items_storage, ARRAYLENGTH(sd->storage.u.items_storage), storage_getName(0));
	clif_updatestorageamount(*sd, sd->storage.amount, sd->storage.max_amount);

	return 0;
}

/**
 * Check if 2 item a and b have same values
 * @param a : item 1
 * @param b : item 2
 * @return 1:same, 0:are different
 */
int32 compare_item(struct item *a, struct item *b)
{
	if( a->nameid == b->nameid &&
		a->identify == b->identify &&
		a->refine == b->refine &&
		a->attribute == b->attribute &&
		a->expire_time == b->expire_time &&
		a->bound == b->bound &&
		a->unique_id == b->unique_id
		)
	{
		int32 i;

		for (i = 0; i < MAX_SLOTS && (a->card[i] == b->card[i]); i++);

		return (i == MAX_SLOTS);
	}

	return 0;
}

/**
 * Check if item can be added to storage
 * @param stor Storage data
 * @param idx Index item from inventory/cart
 * @param items List of items from inventory/cart
 * @param amount Amount of item will be added
 * @param max_num Max inventory/cart
 * @return @see enum e_storage_add
 **/
static enum e_storage_add storage_canAddItem(struct s_storage *stor, int32 idx, struct item items[], int32 amount, int32 max_num) {
	if (idx < 0 || idx >= max_num)
		return STORAGE_ADD_INVALID;

	if (items[idx].nameid <= 0)
		return STORAGE_ADD_INVALID; // No item on that spot

	if (amount < 1 || amount > items[idx].amount)
		return STORAGE_ADD_INVALID;

	if (itemdb_ishatched_egg(&items[idx]))
		return STORAGE_ADD_INVALID;

	if (!stor->state.put)
		return STORAGE_ADD_NOACCESS;

	return STORAGE_ADD_OK;
}

/**
 * Check if item can be moved from storage
 * @param stor Storage data
 * @param idx Index from storage
 * @param amount Number of item
 * @return @see enum e_storage_add
 **/
static enum e_storage_add storage_canGetItem(struct s_storage *stor, int32 idx, int32 amount) {
	// If last index check is sd->storage_size, if player isn't VIP anymore but there's item, player can't take it
	// Example the storage size when not VIP anymore is 350/300, player still can take the 301st~349th item.
	if( idx < 0 || idx >= ARRAYLENGTH(stor->u.items_storage) )
		return STORAGE_ADD_INVALID;

	if( stor->u.items_storage[idx].nameid <= 0 )
		return STORAGE_ADD_INVALID; //Nothing there

	if( amount < 1 || amount > stor->u.items_storage[idx].amount )
		return STORAGE_ADD_INVALID;

	if (!stor->state.get)
		return STORAGE_ADD_NOACCESS;

	return STORAGE_ADD_OK;
}

/**
 * Make a player add an item to his storage
 * @param sd : player
 * @param stor : Storage data
 * @param item_data : item to add
 * @param amount : quantity of items
 * @return 0:success, 1:failed, 2:failed because of room or stack checks
 */
#ifndef Pandas_FuncDefine_STORAGE_ADDITEM
static int32 storage_additem(map_session_data* sd, struct s_storage *stor, struct item *it, int32 amount)
#else
int32 storage_additem(map_session_data* sd, struct s_storage *stor, struct item *it, int32 amount, bool direct_creater)
#endif // Pandas_FuncDefine_STORAGE_ADDITEM
{
	struct item_data *data;
	int32 i;

	if( it->nameid == 0 || amount <= 0 )
		return 1;

	data = itemdb_search(it->nameid);

	if( data->stack.storage && amount > data->stack.amount ) // item stack limitation
		return 2;

	if( !itemdb_canstore(it, pc_get_group_level(sd)) ) { // Check if item is storable. [Skotlex]
		clif_displaymessage (sd->fd, msg_txt(sd,264));
		return 1;
	}

	if( (it->bound > BOUND_ACCOUNT) && !pc_can_give_bounded_items(sd) ) {
		clif_displaymessage(sd->fd, msg_txt(sd,294));
		return 1;
	}

	if( itemdb_isstackable2(data) ) { // Stackable
		for( i = 0; i < stor->max_amount; i++ ) {
			if( compare_item(&stor->u.items_storage[i], it) ) { // existing items found, stack them
				if( amount > MAX_AMOUNT - stor->u.items_storage[i].amount || ( data->stack.storage && amount > data->stack.amount - stor->u.items_storage[i].amount ) )
					return 2;

				stor->u.items_storage[i].amount += amount;
				stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
				stor->dirty_when_saving = true;
#elif PACKETVER >= 20260916
				sd->storage_page.invalidate_switch_save(stor->stor_id);
#endif // Pandas_Fix_Storage_DirtyFlag_Override
#ifdef Pandas_FuncDefine_STORAGE_ADDITEM
				if( direct_creater )
					return 0;
#endif // Pandas_FuncDefine_STORAGE_ADDITEM
				clif_storageitemadded(sd,&stor->u.items_storage[i],i,amount);

				return 0;
			}
		}
	}

	if( stor->amount >= stor->max_amount )
		return 2;

	// find free slot
	ARR_FIND( 0, stor->max_amount, i, stor->u.items_storage[i].nameid == 0 );
	if( i >= stor->max_amount )
		return 2;

#ifdef Pandas_FuncDefine_STORAGE_ADDITEM
	if( direct_creater && data->flag.guid && !it->unique_id )
		it->unique_id = pc_generate_unique_id(sd);
	log_pick_pc(sd, LOG_TYPE_SCRIPT, amount, it);
#endif // Pandas_FuncDefine_STORAGE_ADDITEM

	// add item to slot
	memcpy(&stor->u.items_storage[i],it,sizeof(stor->u.items_storage[0]));
	stor->amount++;
	stor->u.items_storage[i].amount = amount;
	stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
	stor->dirty_when_saving = true;
#elif PACKETVER >= 20260916
	sd->storage_page.invalidate_switch_save(stor->stor_id);
#endif // Pandas_Fix_Storage_DirtyFlag_Override
#ifdef Pandas_FuncDefine_STORAGE_ADDITEM
	if( direct_creater )
		return 0;
#endif // Pandas_FuncDefine_STORAGE_ADDITEM
	clif_storageitemadded(sd,&stor->u.items_storage[i],i,amount);
	clif_updatestorageamount(*sd, stor->amount, stor->max_amount);

	return 0;
}

/**
 * Make a player delete an item from his storage
 * @param sd : player
 * @param n : idx on storage to remove the item from
 * @param amount :number of item to remove
 * @return 0:success, 1:fail
 */
int32 storage_delitem(map_session_data* sd, struct s_storage *stor, int32 index, int32 amount)
{
#if PACKETVER >= 20260916
	const bool visible = (sd->state.storage_flag == 1 && stor == &sd->storage) ||
		(sd->state.storage_flag == 3 && stor == &sd->premiumStorage);
#endif
	if( stor->u.items_storage[index].nameid == 0 || stor->u.items_storage[index].amount < amount )
		return 1;

	stor->u.items_storage[index].amount -= amount;
	stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
	stor->dirty_when_saving = true;
#elif PACKETVER >= 20260916
	sd->storage_page.invalidate_switch_save(stor->stor_id);
#endif // Pandas_Fix_Storage_DirtyFlag_Override

	if( stor->u.items_storage[index].amount == 0 ) {
		memset(&stor->u.items_storage[index],0,sizeof(stor->u.items_storage[0]));
		stor->amount--;
#if PACKETVER >= 20260916
		if (visible)
#else
		if( sd->state.storage_flag == 1 || sd->state.storage_flag == 3 )
#endif
			clif_updatestorageamount(*sd, stor->amount, stor->max_amount);
	}

#if PACKETVER >= 20260916
	if (visible)
#else
	if( sd->state.storage_flag == 1 || sd->state.storage_flag == 3 )
#endif
		clif_storageitemremoved( *sd, index, amount );

	return 0;
}

/**
 * Add an item to the storage from the inventory.
 * @param sd : player
 * @param stor : Storage data
 * @param index : inventory index to take the item from
 * @param amount : number of item to take
 * @return 0:fail, 1:success
 */
void storage_storageadd(map_session_data* sd, struct s_storage *stor, int32 index, int32 amount)
{
	enum e_storage_add result;

	nullpo_retv(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.target)
		return;
#endif
	result = storage_canAddItem(stor, index, sd->inventory.u.items_inventory, amount, MAX_INVENTORY);
	if (result == STORAGE_ADD_INVALID)
		return;
	else if (result == STORAGE_ADD_OK) {
#ifdef Pandas_NpcFilter_STORAGE_ADD
		if (npc_event_aide_storage_add(sd, stor, index, amount, TABLE_INVENTORY)) {
			clif_storageitemremoved(*sd, index, 0);
			clif_dropitem(*sd, index, 0);
			return;
		}
#endif // Pandas_NpcFilter_STORAGE_ADD

		switch( storage_additem(sd, stor, &sd->inventory.u.items_inventory[index], amount) ){
			case 0:
				pc_delitem(sd,index,amount,0,4,LOG_TYPE_STORAGE);
				return;
			case 1:
				break;
			case 2:
				result = STORAGE_ADD_NOROOM;
				break;
		}
	}

	clif_storageitemremoved( *sd, index, 0 );
	clif_dropitem( *sd, index, 0 );
}

/**
 * Retrieve an item from the storage into inventory
 * @param sd : player
 * @param index : storage index to take the item from
 * @param amount : number of item to take
 * @return 0:fail, 1:success
 */
void storage_storageget(map_session_data *sd, struct s_storage *stor, int32 index, int32 amount, bool favorite)
{
	unsigned char flag = 0;
	enum e_storage_add result;

	nullpo_retv(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.target)
		return;
#endif
	result = storage_canGetItem(stor, index, amount);
	if (result != STORAGE_ADD_OK)
		return;

#ifdef Pandas_NpcFilter_STORAGE_DEL
	if (npc_event_aide_storage_del(sd, stor, index, amount, TABLE_INVENTORY)) {
		clif_storageitemremoved(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_DEL

	if ((flag = pc_additem(sd,&stor->u.items_storage[index],amount,LOG_TYPE_STORAGE, favorite)) == ADDITEM_SUCCESS)
		storage_delitem(sd,stor,index,amount);
	else {
		clif_storageitemremoved( *sd, index, 0 );
		clif_additem(sd,0,0,flag);
	}
}

/**
 * Move an item from cart to storage.
 * @param sd : player
 * @param stor : Storage data
 * @param index : cart index to take the item from
 * @param amount : number of item to take
 * @return 0:fail, 1:success
 */
void storage_storageaddfromcart(map_session_data *sd, struct s_storage *stor, int32 index, int32 amount)
{
	enum e_storage_add result;
	nullpo_retv(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.target)
		return;
#endif
	if (sd->state.prevend) {
		return;
	}

	result = storage_canAddItem(stor, index, sd->cart.u.items_cart, amount, MAX_CART);
	if (result == STORAGE_ADD_INVALID)
		return;
	else if (result == STORAGE_ADD_OK) {
#ifdef Pandas_NpcFilter_STORAGE_ADD
		if (npc_event_aide_storage_add(sd, stor, index, amount, TABLE_CART)) {
			clif_storageitemremoved(*sd, index, 0);
			clif_cart_delitem(*sd, index, 0);
			return;
		}
#endif // Pandas_NpcFilter_STORAGE_ADD

		switch( storage_additem(sd, stor, &sd->cart.u.items_cart[index], amount) ){
			case 0:
				pc_cart_delitem(sd,index,amount,0,LOG_TYPE_STORAGE);
				return;
			case 1:
				break;
			case 2:
				result = STORAGE_ADD_NOROOM;
				break;
		}
	}

	clif_storageitemremoved( *sd, index, 0 );
	clif_dropitem( *sd, index, 0 );
}

/**
 * Get from Storage to the Cart inventory
 * @param sd : player
 * @param stor : Storage data
 * @param index : storage index to take the item from
 * @param amount : number of item to take
 * @return 0:fail, 1:success
 */
void storage_storagegettocart(map_session_data* sd, struct s_storage *stor, int32 index, int32 amount)
{
	unsigned char flag = 0;
	enum e_storage_add result;

	nullpo_retv(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.target)
		return;
#endif
	if (sd->state.prevend) {
		return;
	}

	result = storage_canGetItem(stor, index, amount);
	if (result != STORAGE_ADD_OK)
		return;

#ifdef Pandas_NpcFilter_STORAGE_DEL
	if (npc_event_aide_storage_del(sd, stor, index, amount, TABLE_CART)) {
		clif_storageitemremoved(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_DEL

	if ((flag = pc_cart_additem(sd,&stor->u.items_storage[index],amount,LOG_TYPE_STORAGE)) == 0)
		storage_delitem(sd,stor,index,amount);
	else {
		clif_storageitemremoved( *sd, index, 0 );
		if (flag == ADDITEM_INVALID)
			clif_cart_additem_ack( *sd, ADDITEM_TO_CART_FAIL_WEIGHT );
		else
			clif_cart_additem_ack( *sd, ADDITEM_TO_CART_FAIL_COUNT );
	}
}

/**
 * Request to save storage
 * @param sd: Player who has the storage
 */
void storage_storagesave(map_session_data *sd)
{
	nullpo_retv(sd);

	intif_storage_save(sd, &sd->storage);
}

/**
 * Make player close his storage
 * @param sd: Player who has the storage
 * @author [massdriller] / modified by [Valaris]
 */
void storage_storageclose(map_session_data *sd)
{
	nullpo_retv(sd);

#if PACKETVER >= 20260916
	if (sd->storage_page.current)
		storage_page_cancel(sd);
#endif
	if (sd->storage.dirty) {
		if (save_settings&CHARSAVE_STORAGE)
			chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
		else
			storage_storagesave(sd);
	}
	
	if( sd->state.storage_flag == 1 ){
		sd->state.storage_flag = 0;
		clif_storageclose( *sd );
	}
}

/**
 * Force closing the storage for player without displaying result
 * (example when quitting the game)
 * @param sd : player to close storage
 * @param flag :
 *  1: Character is quitting
 *	2(x): Character is changing map-servers 
 */
void storage_storage_quit(map_session_data* sd, int32 flag)
{
	nullpo_retv(sd);

	if (save_settings&CHARSAVE_STORAGE)
		chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
	else
		storage_storagesave(sd);
}

/**
 * Retrieve the guild_storage of a guild
 * will create a new storage if none found for the guild
 * @param guild_id : id of the guild
 * @return s_storage
 */
struct s_storage *guild2storage(int32 guild_id)
{
	struct s_storage *gs;

	if (guild_search(guild_id) == nullptr)
		return nullptr;

	gs = guild2storage2(guild_id);
	
	if( gs == nullptr ){
		gs = &guild_storage_db[guild_id];
		gs->id = guild_id;
		gs->type = TABLE_GUILD_STORAGE;
	}

	return gs;
}

/**
 * See if the guild_storage exist in db and fetch it if it's the case
 * @author : [Skotlex]
 * @param guild_id : guild_id to search the storage
 * @return s_storage or nullptr
 */
struct s_storage *guild2storage2(int32 guild_id){
	return util::map_find( guild_storage_db, guild_id );
}

/**
 * Delete a guild_storage and remove it from db
 * @param guild_id : guild to remove the storage from
 */
void storage_guild_delete(int32 guild_id)
{
	guild_storage_db.erase(guild_id);
}

/**
 * Attempt to open guild storage for player
 * @param sd : player
 * @return 0 : success, 1 : fail, 2 : no guild found
 */
char storage_guild_storageopen(map_session_data* sd)
{
	struct s_storage *gstor;

	nullpo_ret(sd);

	if(sd->status.guild_id <= 0)
		return GSTORAGE_NO_GUILD;

#ifdef OFFICIAL_GUILD_STORAGE
	uint16 level = guild_checkskill(sd->guild->guild, GD_GUILD_STORAGE);

	if (level == 0)
		return GSTORAGE_NO_STORAGE; // Can't open storage if the guild has not learned the skill

	uint16 max = 100 + level * 100; // Lv1..5 => 200..600
#endif

	if (sd->state.storage_flag == 2)
		return GSTORAGE_ALREADY_OPEN; // Guild storage already open.
	else if (sd->state.storage_flag)
		return GSTORAGE_STORAGE_ALREADY_OPEN; // Can't open both storages at a time.

#if PACKETVER >= 20140205
	int32 pos;

	if ((pos = guild_getposition(*sd)) < 0 || !(sd->guild->guild.position[pos].mode&GUILD_PERM_STORAGE))
		return GSTORAGE_NO_PERMISSION; // Guild member doesn't have permission
#endif

	if( !pc_can_give_items(sd) ) { //check is this GM level can open guild storage and store items [Lupus]
		clif_displaymessage( sd->fd, msg_txt( sd, 246 ) ); // Your GM level doesn't authorize you to perform this action.
		return GSTORAGE_ALREADY_OPEN;
	}

	if((gstor = guild2storage2(sd->status.guild_id)) == nullptr
#ifdef OFFICIAL_GUILD_STORAGE
		|| (gstor->max_amount != max)
#endif
	) {
		intif_request_guild_storage(sd->status.account_id,sd->status.guild_id);
		return GSTORAGE_OPEN;
	}

	if(gstor->status)
		return GSTORAGE_ALREADY_OPEN;

	if( gstor->lock )
		return GSTORAGE_ALREADY_OPEN;

	gstor->status = true;
	sd->state.storage_flag = 2;
	storage_sortitem(gstor->u.items_guild, ARRAYLENGTH(gstor->u.items_guild));
	clif_storagelist(sd, gstor->u.items_guild, ARRAYLENGTH(gstor->u.items_guild), "Guild Storage");
	clif_updatestorageamount(*sd, gstor->amount, gstor->max_amount);

	return GSTORAGE_OPEN;
}

void storage_guild_log( map_session_data* sd, struct item* item, int16 amount ){
	int32 i;
	SqlStmt stmt{ *mmysql_handle };
	StringBuf buf;

#ifdef Pandas_Fix_Guild_Storage_Log_Escape_For_CharName
	char esc_name[NAME_LENGTH * 2 + 1] = { 0 };
	Sql_EscapeStringLen(mmysql_handle, esc_name, sd->status.name, strnlen(sd->status.name, NAME_LENGTH));
#endif // Pandas_Fix_Guild_Storage_Log_Escape_For_CharName

	StringBuf_Init(&buf);

	StringBuf_Printf(&buf, "INSERT INTO `%s` (`time`, `guild_id`, `char_id`, `name`, `nameid`, `amount`, `identify`, `refine`, `attribute`, `unique_id`, `bound`, `enchantgrade`", guild_storage_log_table);
	for (i = 0; i < MAX_SLOTS; ++i)
		StringBuf_Printf(&buf, ", `card%d`", i);
	for (i = 0; i < MAX_ITEM_RDM_OPT; ++i) {
		StringBuf_Printf(&buf, ", `option_id%d`", i);
		StringBuf_Printf(&buf, ", `option_val%d`", i);
		StringBuf_Printf(&buf, ", `option_parm%d`", i);
	}
#ifndef Pandas_Fix_Guild_Storage_Log_Escape_For_CharName
	StringBuf_Printf(&buf, ") VALUES(NOW(),'%u','%u', '%s', '%u', '%d','%d','%d','%d','%" PRIu64 "','%d','%d'",
		sd->status.guild_id, sd->status.char_id, sd->status.name, item->nameid, amount, item->identify, item->refine,item->attribute, item->unique_id, item->bound, item->enchantgrade);
#else
	StringBuf_Printf(&buf, ") VALUES(NOW(),'%u','%u', '%s', '%u', '%d','%d','%d','%d','%" PRIu64 "','%d','%d'",
		sd->status.guild_id, sd->status.char_id, esc_name, item->nameid, amount, item->identify, item->refine,item->attribute, item->unique_id, item->bound, item->enchantgrade);
#endif // Pandas_Fix_Guild_Storage_Log_Escape_For_CharName

	for (i = 0; i < MAX_SLOTS; i++)
		StringBuf_Printf(&buf, ",'%u'", item->card[i]);
	for (i = 0; i < MAX_ITEM_RDM_OPT; i++)
		StringBuf_Printf(&buf, ",'%d','%d','%d'", item->option[i].id, item->option[i].value, item->option[i].param);
	StringBuf_Printf(&buf, ")");

	if (SQL_SUCCESS != stmt.PrepareStr(StringBuf_Value(&buf)) || SQL_SUCCESS != stmt.Execute())
		SqlStmt_ShowDebug(stmt);
}

enum e_guild_storage_log storage_guild_log_read_sub( map_session_data* sd, std::vector<struct guild_log_entry>& log, uint32 max ){
	StringBuf buf;
	int32 j;

	StringBuf_Init(&buf);

	StringBuf_AppendStr(&buf, "SELECT `id`, `time`, `name`, `amount`");
	StringBuf_AppendStr(&buf, " , `nameid`, `identify`, `refine`, `attribute`, `expire_time`, `bound`, `unique_id`, `enchantgrade`");
	for (j = 0; j < MAX_SLOTS; ++j)
		StringBuf_Printf(&buf, ", `card%d`", j);
	for (j = 0; j < MAX_ITEM_RDM_OPT; ++j) {
		StringBuf_Printf(&buf, ", `option_id%d`", j);
		StringBuf_Printf(&buf, ", `option_val%d`", j);
		StringBuf_Printf(&buf, ", `option_parm%d`", j);
	}
	StringBuf_Printf(&buf, " FROM `%s` WHERE `guild_id`='%u'", guild_storage_log_table, sd->status.guild_id );
	StringBuf_Printf(&buf, " ORDER BY `time` DESC LIMIT %u", max);

	SqlStmt stmt{ *mmysql_handle };
	if( SQL_ERROR == stmt.PrepareStr(StringBuf_Value(&buf)) ||
		SQL_ERROR == stmt.Execute() )
	{
		SqlStmt_ShowDebug(stmt);

		return GUILDSTORAGE_LOG_FAILED;
	}

	struct guild_log_entry entry;

	// General data
	stmt.BindColumn(0, SQLDT_UINT32, &entry.id);
	stmt.BindColumn(1, SQLDT_STRING, &entry.time, sizeof(entry.time));
	stmt.BindColumn(2, SQLDT_STRING, &entry.name, sizeof(entry.name));
	stmt.BindColumn(3, SQLDT_INT16, &entry.amount);

	// Item data
	stmt.BindColumn(4, SQLDT_UINT32, &entry.item.nameid);
	stmt.BindColumn(5, SQLDT_CHAR, &entry.item.identify);
	stmt.BindColumn(6, SQLDT_CHAR, &entry.item.refine);
	stmt.BindColumn(7, SQLDT_CHAR, &entry.item.attribute);
	stmt.BindColumn(8, SQLDT_UINT32, &entry.item.expire_time);
	stmt.BindColumn(9, SQLDT_UINT32, &entry.item.bound);
	stmt.BindColumn(10, SQLDT_UINT64, &entry.item.unique_id);
	stmt.BindColumn(11, SQLDT_INT8, &entry.item.enchantgrade);
	for( j = 0; j < MAX_SLOTS; ++j )
		stmt.BindColumn(12+j, SQLDT_UINT32, &entry.item.card[j]);
	for( j = 0; j < MAX_ITEM_RDM_OPT; ++j ) {
		stmt.BindColumn(12+MAX_SLOTS+j*3, SQLDT_INT16, &entry.item.option[j].id);
		stmt.BindColumn(12+MAX_SLOTS+j*3+1, SQLDT_INT16, &entry.item.option[j].value);
		stmt.BindColumn(12+MAX_SLOTS+j*3+2, SQLDT_CHAR, &entry.item.option[j].param);
	}

	log.reserve(max);

	while( SQL_SUCCESS == stmt.NextRow() ){
		log.push_back( entry );
	}

	Sql_FreeResult(mmysql_handle);

	if( log.empty() ){
		return GUILDSTORAGE_LOG_EMPTY;
	}

	return GUILDSTORAGE_LOG_FINAL_SUCCESS;
}

enum e_guild_storage_log storage_guild_log_read( map_session_data* sd ){
	std::vector<struct guild_log_entry> log;

	enum e_guild_storage_log ret = storage_guild_log_read_sub( sd, log, MAX_GUILD_STORAGE_LOG_PACKET );

	clif_guild_storage_log( *sd, log, ret );

	return ret;
}

/**
 * Attempt to add an item in guild storage, then refresh it
 * @param sd : player attempting to open the guild_storage
 * @param stor : guild_storage
 * @param item : item to add
 * @param amount : number of item to add
 * @return True : success, False : fail
 */
bool storage_guild_additem(map_session_data* sd, struct s_storage* stor, struct item* item_data, int32 amount)
{
	struct item_data *id;
	int32 i;

	nullpo_ret(sd);
	nullpo_ret(stor);
	nullpo_ret(item_data);

	if(item_data->nameid == 0 || amount <= 0)
		return false;

	id = itemdb_search(item_data->nameid);

	if( id->stack.guild_storage && amount > id->stack.amount ) // item stack limitation
		return false;

	if (!itemdb_canguildstore(item_data, pc_get_group_level(sd)) || item_data->expire_time) { // Check if item is storable. [Skotlex]
		clif_displaymessage (sd->fd, msg_txt(sd,264));
		return false;
	}

	if ((item_data->bound == BOUND_ACCOUNT || item_data->bound > BOUND_GUILD) && !pc_can_give_bounded_items(sd)) {
		clif_displaymessage(sd->fd, msg_txt(sd,294));
		return false;
	}

	if(itemdb_isstackable2(id)) { //Stackable
		for(i = 0; i < stor->max_amount; i++) {
			if(compare_item(&stor->u.items_guild[i], item_data)) {
				if( amount > MAX_AMOUNT - stor->u.items_guild[i].amount || ( id->stack.guild_storage && amount > id->stack.amount - stor->u.items_guild[i].amount ) )
					return false;

				stor->u.items_guild[i].amount += amount;
				clif_storageitemadded(sd,&stor->u.items_guild[i],i,amount);
				stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
				stor->dirty_when_saving = true;
#endif // Pandas_Fix_Storage_DirtyFlag_Override

				storage_guild_log( sd, &stor->u.items_guild[i], amount );

				return true;
			}
		}
	}

	//Add item
	for(i = 0; i < stor->max_amount && stor->u.items_guild[i].nameid; i++);
	if(i >= stor->max_amount)
		return false;

	memcpy(&stor->u.items_guild[i],item_data,sizeof(stor->u.items_guild[0]));
	stor->u.items_guild[i].amount = amount;
	stor->amount++;
	clif_storageitemadded(sd,&stor->u.items_guild[i],i,amount);
	clif_updatestorageamount(*sd, stor->amount, stor->max_amount);
	stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
	stor->dirty_when_saving = true;
#endif // Pandas_Fix_Storage_DirtyFlag_Override

	storage_guild_log( sd, &stor->u.items_guild[i], amount );

	return true;
}

/**
 * Attempt to add an item in guild storage, then refresh it
 * @param stor : guild_storage
 * @param item : item to add
 * @param amount : number of item to add
 * @return True : success, False : fail
 */
bool storage_guild_additem2(struct s_storage* stor, struct item* item, int32 amount) {
	int32 i;

	nullpo_ret(stor);
	nullpo_ret(item);

	if (item->nameid == 0 || amount <= 0)
		return false;

	std::shared_ptr<item_data> id = item_db.find(item->nameid);

	if (id == nullptr || item->expire_time)
		return false;

	if (itemdb_isstackable2(id.get())) { // Stackable
		for (i = 0; i < stor->max_amount; i++) {
			if (compare_item(&stor->u.items_guild[i], item)) {
				// Set the amount, make it fit with max amount
				amount = min(amount, ((id->stack.guild_storage) ? id->stack.amount : MAX_AMOUNT) - stor->u.items_guild[i].amount);
				if (amount != item->amount)
					ShowWarning("storage_guild_additem2: Stack limit reached! Altered amount of item \"" CL_WHITE "%s" CL_RESET "\" (%u). '" CL_WHITE "%d" CL_RESET "' -> '" CL_WHITE"%d" CL_RESET "'.\n", id->name.c_str(), id->nameid, item->amount, amount);
				stor->u.items_guild[i].amount += amount;
				stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
				stor->dirty_when_saving = true;
#endif // Pandas_Fix_Storage_DirtyFlag_Override
				return true;
			}
		}
	}

	// Add the item
	for (i = 0; i < stor->max_amount && stor->u.items_guild[i].nameid; i++);
	if (i >= stor->max_amount)
		return false;

	memcpy(&stor->u.items_guild[i], item, sizeof(stor->u.items_guild[0]));
	stor->u.items_guild[i].amount = amount;
	stor->amount++;
	stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
	stor->dirty_when_saving = true;
#endif // Pandas_Fix_Storage_DirtyFlag_Override
	return true;
}

/**
 * Attempt to delete an item in guild storage, then refresh it
 * @param sd : player
 * @param stor : guild_storage
 * @param n : index of item in guild storage
 * @param amount : number of item to delete
 * @return True : success, False : fail
 */
bool storage_guild_delitem(map_session_data* sd, struct s_storage* stor, int32 n, int32 amount)
{
	nullpo_retr(1, sd);
	nullpo_retr(1, stor);

	if(!stor->u.items_guild[n].nameid || stor->u.items_guild[n].amount < amount)
		return false;

	// Log before removing it
	storage_guild_log( sd, &stor->u.items_guild[n], -amount );

	stor->u.items_guild[n].amount -= amount;

	if(!stor->u.items_guild[n].amount) {
		memset(&stor->u.items_guild[n],0,sizeof(stor->u.items_guild[0]));
		stor->amount--;
		clif_updatestorageamount(*sd, stor->amount, stor->max_amount);
	}

	clif_storageitemremoved( *sd, n, amount );
	stor->dirty = true;
#ifdef Pandas_Fix_Storage_DirtyFlag_Override
	stor->dirty_when_saving = true;
#endif // Pandas_Fix_Storage_DirtyFlag_Override
	return true;
}

/**
 * Attempt to add an item in guild storage from inventory, then refresh it
 * @param sd : player
 * @param amount : number of item to delete
 */
void storage_guild_storageadd(map_session_data* sd, int32 index, int32 amount)
{
	struct s_storage *stor;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	if( !stor->status || stor->amount > stor->max_amount )
		return;

	if( index < 0 || index >= MAX_INVENTORY )
		return;

	if( sd->inventory.u.items_inventory[index].nameid == 0 )
		return;

	if( amount < 1 || amount > sd->inventory.u.items_inventory[index].amount )
		return;

	if (itemdb_ishatched_egg(&sd->inventory.u.items_inventory[index]))
		return;

	if( stor->lock ) {
		storage_guild_storageclose(sd);
		return;
	}

#ifdef Pandas_NpcFilter_STORAGE_ADD
	if (npc_event_aide_storage_add(sd, stor, index, amount, TABLE_INVENTORY)) {
		clif_storageitemremoved(*sd, index, 0);
		clif_dropitem(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_ADD

	if(storage_guild_additem(sd,stor,&sd->inventory.u.items_inventory[index],amount))
		pc_delitem(sd,index,amount,0,4,LOG_TYPE_GSTORAGE);
	else {
		clif_storageitemremoved( *sd, index, 0 );
		clif_dropitem( *sd, index, 0 );
	}
}

/**
 * Attempt to retrieve an item from guild storage to inventory, then refresh it
 * @param sd : player
 * @param index : index of item in storage
 * @param amount : number of item to get
 * @return 1:success, 0:fail
 */
void storage_guild_storageget(map_session_data* sd, int32 index, int32 amount, bool favorite)
{
	struct s_storage *stor;
	unsigned char flag = 0;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	if(!stor->status)
		return;

	if(index < 0 || index >= stor->max_amount)
		return;

	if(stor->u.items_guild[index].nameid == 0)
		return;

	if(amount < 1 || amount > stor->u.items_guild[index].amount)
		return;

	if( stor->lock ) {
		storage_guild_storageclose(sd);
		return;
	}

#ifdef Pandas_NpcFilter_STORAGE_DEL
	if (npc_event_aide_storage_del(sd, stor, index, amount, TABLE_INVENTORY)) {
		clif_storageitemremoved(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_DEL

	if((flag = pc_additem(sd,&stor->u.items_guild[index],amount,LOG_TYPE_GSTORAGE,favorite)) == 0)
		storage_guild_delitem(sd,stor,index,amount);
	else { // inform fail
		clif_storageitemremoved( *sd, index, 0 );
		clif_additem(sd,0,0,flag);
	}
}

/**
 * Attempt to add an item in guild storage from cart, then refresh it
 * @param sd : player
 * @param index : index of item in cart
 * @param amount : number of item to transfer
 */
void storage_guild_storageaddfromcart(map_session_data* sd, int32 index, int32 amount)
{
	struct s_storage *stor;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	if( !stor->status || stor->amount > stor->max_amount )
		return;

	if( index < 0 || index >= MAX_CART )
		return;

	if( sd->cart.u.items_cart[index].nameid == 0 )
		return;

	if( amount < 1 || amount > sd->cart.u.items_cart[index].amount )
		return;

#ifdef Pandas_NpcFilter_STORAGE_ADD
	if (npc_event_aide_storage_add(sd, stor, index, amount, TABLE_CART)) {
		clif_storageitemremoved(*sd, index, 0);
		clif_cart_delitem(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_ADD

	if(storage_guild_additem(sd,stor,&sd->cart.u.items_cart[index],amount))
		pc_cart_delitem(sd,index,amount,0,LOG_TYPE_GSTORAGE);
	else {
		clif_storageitemremoved( *sd, index, 0 );
		clif_dropitem( *sd, index, 0 );
	}
}

/**
 * Attempt to retrieve an item from guild storage to cart, then refresh it
 * @param sd : player
 * @param index : index of item in storage
 * @param amount : number of item to transfer
 * @return 1:fail, 0:success
 */
void storage_guild_storagegettocart(map_session_data* sd, int32 index, int32 amount)
{
	int16 flag;
	struct s_storage *stor;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	if(!stor->status)
		return;

	if(index < 0 || index >= stor->max_amount)
		return;

	if(stor->u.items_guild[index].nameid == 0)
		return;

	if(amount < 1 || amount > stor->u.items_guild[index].amount)
		return;

#ifdef Pandas_NpcFilter_STORAGE_DEL
	if (npc_event_aide_storage_del(sd, stor, index, amount, TABLE_CART)) {
		clif_storageitemremoved(*sd, index, 0);
		return;
	}
#endif // Pandas_NpcFilter_STORAGE_DEL

	if((flag = pc_cart_additem(sd,&stor->u.items_guild[index],amount,LOG_TYPE_GSTORAGE)) == 0)
		storage_guild_delitem(sd,stor,index,amount);
	else {
		clif_storageitemremoved( *sd, index, 0 );
		if (flag == ADDITEM_INVALID)
			clif_cart_additem_ack( *sd, ADDITEM_TO_CART_FAIL_WEIGHT );
		else
			clif_cart_additem_ack( *sd, ADDITEM_TO_CART_FAIL_COUNT );
	}
}

/**
 * Request to save guild storage
 * @param account_id : account requesting the save
 * @param guild_id : guild to take the guild_storage
 * @param flag : 1=char quitting, close the storage
 * @return False : fail (no storage), True : success (requested)
 */
bool storage_guild_storagesave(uint32 account_id, int32 guild_id, int32 flag)
{
	struct s_storage *stor = guild2storage2(guild_id);

	if (stor) {
		if (flag&CSAVE_QUIT) //Char quitting, close it.
			stor->status = false;

		if (stor->dirty)
			intif_send_guild_storage(account_id,stor);

		return true;
	}

	return false;
}

/**
 * ACK save of guild storage
 * @param guild_id : guild to use the storage
 */
void storage_guild_storagesaved(int32 guild_id)
{
	struct s_storage *stor;

	if ((stor = guild2storage2(guild_id)) != nullptr) {
		#ifndef Pandas_Fix_Storage_DirtyFlag_Override
		if (stor->dirty && !stor->status) // Storage has been correctly saved.
			stor->dirty = false;
		#else
		if (stor->dirty && !stor->status && !stor->dirty_when_saving) // Storage has been correctly saved.
			stor->dirty = false;
		#endif // Pandas_Fix_Storage_DirtyFlag_Override
	}
}

/**
 * Close storage for player then save it
 * @param sd : player
 */
void storage_guild_storageclose(map_session_data* sd)
{
	struct s_storage *stor;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	clif_storageclose( *sd );
	if (stor->status) {
		if (save_settings&CHARSAVE_STORAGE)
			chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART); //This one also saves the storage. [Skotlex]
		else
			storage_guild_storagesave(sd->status.account_id, sd->status.guild_id,0);

		stor->status = false;
	}

	sd->state.storage_flag = 0;
}

/**
 * Close storage for player then save it
 * @param sd
 * @param flag
 */
void storage_guild_storage_quit(map_session_data* sd, int32 flag)
{
	struct s_storage *stor;

	nullpo_retv(sd);
	nullpo_retv(stor = guild2storage2(sd->status.guild_id));

	if (flag) {	//Only during a guild break flag is 1 (don't save storage)
		clif_storageclose( *sd );

		if (save_settings&CHARSAVE_STORAGE)
			chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);

		sd->state.storage_flag = 0;
		stor->status = false;
		return;
	}

	if (stor->status) {
		if (save_settings&CHARSAVE_STORAGE)
			chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
		else
			storage_guild_storagesave(sd->status.account_id,sd->status.guild_id,1);
	}

	sd->state.storage_flag = 0;
	stor->status = false;
}

/**
 * Open premium storage
 * @param sd Player
 **/
void storage_premiumStorage_open(map_session_data *sd) {
	nullpo_retv(sd);

#ifdef Pandas_ScriptCommand_GetInventoryList
	if (sd->state.connect_new) {
		return;
	}
#endif // Pandas_ScriptCommand_GetInventoryList

#if PACKETVER < 20260916
#if defined(Pandas_ScriptCommand_GetInventoryList) || defined(Pandas_ScriptCommand_GetInventoryInfo)
	if (sd->st && sd->npc_id) {
		if (sd->st->waiting_premium_storage && sd->st->state == RERUNLINE) {
			return;
		}
	}
#endif
#endif

	sd->state.storage_flag = 3;
	storage_sortitem(sd->premiumStorage.u.items_storage, ARRAYLENGTH(sd->premiumStorage.u.items_storage));
#if PACKETVER >= 20260916
	storage_page_open(sd, sd->premiumStorage);
#endif
	clif_storagelist(sd, sd->premiumStorage.u.items_storage, ARRAYLENGTH(sd->premiumStorage.u.items_storage), storage_getName(sd->premiumStorage.stor_id));
	clif_updatestorageamount(*sd, sd->premiumStorage.amount, sd->premiumStorage.max_amount);
}

/**
 * Request to open premium storage
 * @param sd Player who request
 * @param num Storage number
 * @param mode Storage mode @see enum e_storage_mode
 * @return 1:Success to request, 0:Failed
 * @author [Cydh]
 **/
bool storage_premiumStorage_load(map_session_data *sd, uint8 num, uint8 mode) {
	nullpo_ret(sd);

	if (sd->state.storage_flag)
		return 0;

	if (sd->state.vending || sd->state.buyingstore || sd->state.prevend || sd->state.autotrade)
		return 0;

	if (sd->state.banking || sd->state.callshop)
		return 0;

	if (!pc_can_give_items(sd)) { // check is this GM level is allowed to put items to storage
		clif_displaymessage( sd->fd, msg_txt( sd, 246 ) ); // Your GM level doesn't authorize you to perform this action.
		return 0;
	}

#if PACKETVER >= 20260916
	if (sd->storage_page.timer != INVALID_TIMER)
		return false;
	if (num == 0) {
		if (sd->storage.type != TABLE_STORAGE)
			return false;
		sd->storage.state.put = (mode & STOR_MODE_PUT) != 0;
		sd->storage.state.get = (mode & STOR_MODE_GET) != 0;
		return storage_storageopen(sd) == 0;
	}
#endif
	if (sd->premiumStorage.stor_id != num)
#if PACKETVER >= 20260916
		return storage_page_begin(sd, num, 0, mode);
#else
		return intif_storage_request(sd, TABLE_STORAGE, num, mode);
#endif
	else {
		sd->premiumStorage.state.put = (mode&STOR_MODE_PUT) ? 1 : 0;
		sd->premiumStorage.state.get = (mode&STOR_MODE_GET) ? 1 : 0;
		storage_premiumStorage_open(sd);
	}
	return 1;
}

/**
 * Request to save premium storage
 * @param sd Player who has the storage
 * @author [Cydh]
 **/
void storage_premiumStorage_save(map_session_data *sd) {
	nullpo_retv(sd);

	intif_storage_save(sd, &sd->premiumStorage);
}

/**
 * Request to close premium storage
 * @param sd Player who has the storage
 * @author [Cydh]
 **/
void storage_premiumStorage_close(map_session_data *sd) {
	nullpo_retv(sd);

#if PACKETVER >= 20260916
	storage_page_cancel(sd);
#endif
	if (sd->premiumStorage.dirty) {
		if (save_settings&CHARSAVE_STORAGE)
			chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
		else
			storage_premiumStorage_save(sd);	
	}

	if( sd->state.storage_flag == 3 ){
		sd->state.storage_flag = 0;
		clif_storageclose( *sd );
	}
}

/**
 * Force save the premium storage
 * @param sd Player who has the storage
 * @author [Cydh]
 **/
void storage_premiumStorage_quit(map_session_data *sd) {
	nullpo_retv(sd);

	if (save_settings&CHARSAVE_STORAGE)
		chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
	else
		storage_premiumStorage_save(sd);
}
