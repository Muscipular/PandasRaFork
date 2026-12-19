// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#ifndef	_VENDING_HPP_
#define	_VENDING_HPP_

#include <common/cbasetypes.hpp>
#include <common/db.hpp>
#include <common/mmo.hpp>

class map_session_data;
struct s_search_store_search;
struct s_autotrader;

struct s_vending {
	int16 index; /// cart index (return item data)
	int16 amount; ///amout of the item for vending
	uint32 value; ///at which price
#ifdef Pandas_Extended_Vending
	int32 cart_id;
	t_itemid nameid;
	uint16 db_index;
#endif
};

#ifdef Pandas_Extended_Vending
#include <string>
#include <vector>

enum e_vend_type : uint8 { VEND_ZENY = 1, VEND_CASH, VEND_ITEM };
enum class e_vend_phase : uint8 { idle, saving, loading, choosing, editing, open };
enum class e_vend_context : uint8 { prepare = 3, own = 4, refresh = 6 };

struct s_vend_currency {
	uint32 id;
	uint8 type;
	t_itemid item_id;
};

struct s_vend_definition {
	s_vend_currency currency;
	uint32 icon;
	std::string name;
};

struct s_vend_save {
	int32 store;
	uint32 seller, buyer;
};

struct s_vend_session {
	s_vend_currency currency;
	e_vend_phase phase;
	uint32 sent_revision, revision, request;
	int32 timer;
	int64 deadline;
	bool busy, frozen;
	s_vend_save saving;
	struct {
		uint32 owner, store, currency, revision;
	} view;
};

bool vending_schema_ready();
const std::vector<s_vend_definition>& vending_currencies();
const s_vend_definition* vending_currency_find(uint32 id);
bool vending_currency_restore(s_vend_currency& currency);
bool vending_currency_item(const struct item& it);
bool vending_currency_reload();
void vending_catalog_changed();
void vending_send_catalog(map_session_data& sd);
void vending_catalog_ack(map_session_data& sd, uint16 version, uint32 revision);
bool vending_ready(const map_session_data& sd);
bool vending_can_prepare(map_session_data& sd);
void vending_prepare(map_session_data& sd, uint16 skill_lv);
void vending_cart_ready(map_session_data& sd);
void vending_choose(map_session_data& sd, uint32 revision, uint32 request, uint32 currency);
void vending_cancel_prepare(map_session_data& sd, uint8 result = 4);
void vending_clear_view(map_session_data& sd);
void vending_leave(map_session_data& sd);
void vending_storage_disconnect();
void vending_track_save(int32 store);
void vending_finish_save(const s_vend_save& trade, uint8 type, uint32 aid, bool success);
void vending_freeze(uint32 seller, int32 store);
uint64 vending_balance(const map_session_data& sd, const s_vend_currency& currency);
void vending_context(const map_session_data& viewer, const map_session_data& owner, e_vend_context context);
double vending_calc_tax(map_session_data* sd, double zeny);
void vending_purchase_extended(map_session_data& buyer, map_session_data& seller, const uint8* data, int32 count);
#endif

DBMap * vending_getdb();
void do_final_vending(void);
void do_init_vending(void);
void do_init_vending_autotrade( void );
#ifdef Pandas_Fix_When_Relogin_Then_Clear_Autotrade_Store
void vending_autotrader_cleardb(map_session_data* sd);
#endif // Pandas_Fix_When_Relogin_Then_Clear_Autotrade_Store
 
void vending_reopen( map_session_data& sd );
void vending_closevending(map_session_data* sd);
int8 vending_openvending( map_session_data& sd, const char* message, const uint8* data, int32 count, struct s_autotrader *at );
void vending_vendinglistreq(map_session_data* sd, int32 id);
void vending_purchasereq(map_session_data* sd, int32 aid, int32 uid, const uint8* data, int32 count);
bool vending_search( const map_session_data* sd, t_itemid nameid );
bool vending_searchall( const map_session_data* sd, const s_search_store_search* s );
void vending_update(map_session_data &sd);

#endif /* _VENDING_HPP_ */
