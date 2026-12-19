// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL

#include "vending.hpp"

#ifdef Pandas_Extended_Vending
#include <cstring>

#include <common/socket.hpp>
#include <common/timer.hpp>

#include "battle.hpp"
#include "clif.hpp"
#include "intif.hpp"
#include "map.hpp"
#include "pc.hpp"
#include "searchstore.hpp"

uint64 vending_balance(const map_session_data& sd, const s_vend_currency& currency) {
	if (currency.type == VEND_ZENY)
		return sd.status.zeny;
	if (currency.type == VEND_CASH)
		return sd.cashPoints;

	uint64 amount = 0;
	for (int32 i = 0; i < sd.status.inventory_slots && i < MAX_INVENTORY; ++i) {
		const item& it = sd.inventory.u.items_inventory[i];
		if (it.nameid == currency.item_id && vending_currency_item(it))
			amount += it.amount;
	}
	return amount;
}

namespace {
constexpr uint16 catalog_version = 2;
constexpr uint16 choice_seconds = 30;
// 目录加载失败时也要声明 V2，否则客户端无法接收 NPC 招牌和采购搜索结果。
uint32 catalog_revision = 1;
uint32 next_request = 0;

void choice_result(map_session_data& sd, uint8 result) {
	PACKET_ZC_VEND_RESULT packet{ HEADER_ZC_VEND_RESULT, sizeof(packet), sd.exvend.request, result };
	clif_send(&packet, sizeof(packet), &sd, SELF);
}

TIMER_FUNC(prepare_timeout) {
	map_session_data* sd = map_id2sd(id);
	if (sd && sd->exvend.timer == tid && sd->exvend.request == static_cast<uint32>(data)) {
		sd->exvend.timer = INVALID_TIMER;
		vending_cancel_prepare(*sd, 2);
	}
	return 0;
}

void stop_timeout(s_vend_session& state) {
	if (state.timer != INVALID_TIMER)
		delete_timer(state.timer, prepare_timeout);
	state.timer = INVALID_TIMER;
}

void start_timeout(map_session_data& sd) {
	auto& state = sd.exvend;
	state.deadline = gettick() + choice_seconds * 1000;
	state.timer = add_timer(state.deadline, prepare_timeout, sd.id, state.request);
}

template<class T>
void append(uint8* data, size_t& pos, const T& value) {
	memcpy(data + pos, &value, sizeof(T));
	pos += sizeof(T);
}
} // namespace

bool vending_ready(const map_session_data& sd) {
	return sd.exvend.revision == catalog_revision
		&& !vending_currencies().empty() && vending_schema_ready();
}

void vending_send_catalog(map_session_data& sd) {
	if (sd.state.autotrade || !session_isActive(sd.fd) || sd.exvend.sent_revision == catalog_revision)
		return;

	const auto& entries = vending_currencies();
	uint8 data[sizeof(PACKET_ZC_VEND_CATALOG) + 64 * (sizeof(PACKET_ZC_VEND_CATALOG_ENTRY) + 63)];
	PACKET_ZC_VEND_CATALOG header{};
	header.packetType = HEADER_ZC_VEND_CATALOG;
	header.version = catalog_version;
	header.revision = catalog_revision;
	header.count = vending_schema_ready() ? static_cast<uint16>(entries.size()) : 0;
	header.taxRate = battle_config.vending_tax;
	header.taxMin = battle_config.vending_tax_min;
	header.overMax = battle_config.vending_over_max;
	header.maxPrice = battle_config.vending_max_value;
	header.maxZeny = MAX_ZENY;
	header.maxCash = MAX_CASHPOINT;
	size_t pos = sizeof(header);
	for (size_t i = 0; i < header.count; ++i) {
		const auto& entry = entries[i];
		if (pos + sizeof(PACKET_ZC_VEND_CATALOG_ENTRY) + entry.name.size() > sizeof(data))
			return;
		PACKET_ZC_VEND_CATALOG_ENTRY row{ entry.currency.id, entry.currency.type, entry.currency.item_id,
			entry.icon, static_cast<uint8>(entry.name.size()) };
		append(data, pos, row);
		memcpy(data + pos, entry.name.data(), entry.name.size());
		pos += entry.name.size();
	}
	header.packetLength = static_cast<uint16>(pos);
	memcpy(data, &header, sizeof(header));
	sd.exvend.sent_revision = catalog_revision;
	clif_send(data, header.packetLength, &sd, SELF);
}

void vending_catalog_ack(map_session_data& sd, uint16 version, uint32 revision) {
	if (version == catalog_version && revision == catalog_revision
		&& revision == sd.exvend.sent_revision)
		sd.exvend.revision = revision;
}

void vending_context(const map_session_data& viewer, const map_session_data& owner, e_vend_context context) {
	const auto& currency = owner.exvend.currency;
	const auto* entry = vending_currency_find(currency.id);
	if (!entry || entry->currency.type != currency.type || entry->currency.item_id != currency.item_id)
		return;
	PACKET_ZC_VEND_CURRENCY p{};
	p.packetType = HEADER_ZC_VEND_CURRENCY;
	p.packetLength = sizeof(p);
	p.ownerAid = owner.status.account_id;
	p.storeId = context == e_vend_context::prepare ? 0 : owner.vender_id;
	p.currencyId = currency.id;
	p.iconItemId = entry->icon;
	p.type = currency.type;
	p.context = static_cast<uint8>(context);
	p.balance = vending_balance(viewer, currency);
	clif_send(&p, sizeof(p), &viewer, SELF);
}

void vending_clear_view(map_session_data& sd) {
	if (sd.exvend.view.store)
		searchstore_clearremote(sd);
	sd.exvend.view = {};
	sd.vended_id = 0;
}

void vending_cancel_prepare(map_session_data& sd, uint8 result) {
	auto& state = sd.exvend;
	if (state.phase == e_vend_phase::idle || state.phase == e_vend_phase::open)
		return;
	if (state.phase == e_vend_phase::choosing)
		choice_result(sd, result);
	stop_timeout(state);
	state.request = 0;
	state.phase = e_vend_phase::idle;
	state.currency = {};
	sd.state.prevend = 0;
	sd.state.pending_vending_ui = false;
	sd.state.workinprogress = WIP_DISABLE_NONE;
}

void vending_leave(map_session_data& sd) {
	vending_cancel_prepare(sd);
	if (sd.exvend.view.store)
		vending_clear_view(sd);
}

void vending_catalog_changed() {
	if (++catalog_revision == 0)
		++catalog_revision;
	// 首次物品库加载早于玩家和露店数据库初始化。
	if (!vending_getdb())
		return;
	std::vector<int32> offline;
	map_foreachpc([](map_session_data* sd, va_list args) -> int32 {
		vending_cancel_prepare(*sd, 3);
		vending_clear_view(*sd);
		if (sd->searchstore.type == SEARCHTYPE_VENDING)
			searchstore_clear(*sd);
		sd->exvend.revision = sd->exvend.sent_revision = 0;
		if (sd->state.vending && (!sd->exvend.currency.id || !vending_currency_restore(sd->exvend.currency))) {
			vending_closevending(sd);
			if (sd->state.autotrade)
				va_arg(args, std::vector<int32>*)->push_back(sd->id);
			else
				clif_displaymessage(sd->fd, msg_txt(sd, 3140));
		}
		if (sd->prev)
			vending_send_catalog(*sd);
		return 0;
	}, &offline);
	for (int32 id : offline) {
		if (auto* sd = map_id2sd(id))
			map_quit(sd);
	}
	// 所有观察者先拿到新目录，再刷新摊牌。
	map_foreachpc([](map_session_data* sd, va_list) -> int32 {
		if (sd->state.vending && sd->prev) {
			if (!sd->state.autotrade)
				vending_context(*sd, *sd, e_vend_context::own);
			clif_showvendingboard(*sd);
		}
		return 0;
	});
}

bool vending_can_prepare(map_session_data& sd) {
	const auto* mute = sd.sc.getSCE(SC_NOCHAT);
	return vending_ready(sd) && sd.prev && !pc_isdead(&sd) && !pc_istrading(&sd) && !sd.chatID
		&& !sd.state.storage_flag && !sd.state.autotrade && pc_can_give_items(&sd)
		&& pc_iscarton(&sd) && pc_checkskill(&sd, MC_VENDING)
		&& !(mute && (mute->val1 & MANNER_NOROOM)) && !map_getmapflag(sd.m, MF_NOVENDING)
		&& !map_getcell(sd.m, sd.x, sd.y, CELL_CHKNOVENDING);
}

void vending_prepare(map_session_data& sd, uint16 skill_lv) {
	auto& state = sd.exvend;
	if (state.phase != e_vend_phase::idle || state.busy || state.frozen || pc_cant_act(&sd) || !vending_can_prepare(sd)) {
		clif_skill_fail(sd, MC_VENDING);
		return;
	}
	vending_clear_view(sd);
	if (++next_request == 0)
		++next_request;
	state.request = next_request;
	state.phase = e_vend_phase::saving;
	state.timer = INVALID_TIMER;
	sd.state.prevend = 1;
	sd.state.workinprogress = WIP_DISABLE_ALL;
	sd.vend_skill_lv = skill_lv;
	for (const auto& it : sd.cart.u.items_cart) {
		if (it.nameid && !it.id) {
			sd.state.pending_vending_ui = true;
			start_timeout(sd);
			if (!intif_storage_save(&sd, &sd.cart))
				vending_cancel_prepare(sd);
			return;
		}
	}
	state.phase = e_vend_phase::loading;
	vending_cart_ready(sd);
}

void vending_cart_ready(map_session_data& sd) {
	auto& state = sd.exvend;
	if (state.phase != e_vend_phase::loading)
		return;
	if (!sd.state.prevend || !vending_can_prepare(sd)) {
		vending_cancel_prepare(sd);
		return;
	}
	for (const auto& it : sd.cart.u.items_cart) {
		if (it.nameid && !it.id) {
			vending_cancel_prepare(sd);
			return;
		}
	}
	sd.state.pending_vending_ui = false;
	stop_timeout(state);
	const auto& entries = vending_currencies();
	uint8 data[sizeof(PACKET_ZC_VEND_CHOICES) + 64 * sizeof(PACKET_ZC_VEND_CHOICE)];
	PACKET_ZC_VEND_CHOICES header{ HEADER_ZC_VEND_CHOICES,
		static_cast<uint16>(sizeof(header) + entries.size() * sizeof(PACKET_ZC_VEND_CHOICE)),
		catalog_revision, state.request, choice_seconds, static_cast<uint16>(entries.size()) };
	size_t pos = 0;
	append(data, pos, header);
	for (const auto& entry : entries)
		append(data, pos, PACKET_ZC_VEND_CHOICE{ entry.currency.id, vending_balance(sd, entry.currency) });
	state.phase = e_vend_phase::choosing;
	start_timeout(sd);
	clif_send(data, header.packetLength, &sd, SELF);
}

void vending_choose(map_session_data& sd, uint32 revision, uint32 request, uint32 currency) {
	auto& state = sd.exvend;
	if (state.phase != e_vend_phase::choosing || request != state.request)
		return;
	if (DIFF_TICK(gettick(), state.deadline) >= 0)
		return vending_cancel_prepare(sd, 2);
	if (revision != catalog_revision)
		return vending_cancel_prepare(sd, 3);
	if (!currency)
		return vending_cancel_prepare(sd, 1);
	if (!sd.state.prevend || !vending_can_prepare(sd))
		return vending_cancel_prepare(sd);
	// 本版选择集合等于整份目录，版本变更会主动撤销未完成的请求。
	const auto* entry = vending_currency_find(currency);
	if (!entry)
		return vending_cancel_prepare(sd, 5);
	state.currency = entry->currency;
	if (!vending_currency_restore(state.currency))
		return vending_cancel_prepare(sd, 5);
	stop_timeout(state);
	state.phase = e_vend_phase::editing;
	choice_result(sd, 0);
	state.request = 0;
	vending_context(sd, sd, e_vend_context::prepare);
	clif_openvendingreq(sd, 2 + sd.vend_skill_lv);
}
#endif
