// Copyright (c) Pandas Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "vending.hpp"

#ifdef Pandas_Extended_Vending
#include <algorithm>
#include <charconv>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include <common/database.hpp>
#include <common/showmsg.hpp>

#include "battle.hpp"
#include "itemdb.hpp"

namespace {
std::vector<s_vend_definition> catalog;
std::unordered_map<uint32, s_vend_currency> issued;

bool valid_currency_item(const item_data* data) {
	if (!data || !data->flag.available || !data->isStackable() || data->flag.guid ||
		data->flag.autoequip || data->flag.trade_restriction.trade || !itemdb_cantrade_sub(data, 0, 0))
		return false;
#ifdef Pandas_Struct_Item_Data_Properties
	if (data->pandas.properties.special_mask)
		return false;
#endif
	return true;
}

bool valid_currency_name(const std::string& name) {
	if (name.empty() || name.size() > 63 || name.find_first_of("%^<>") != std::string::npos)
		return false;

	// 名称原样写入 UTF-8 封包, 排除控制字符、过长编码、代理区和越界码点.
	for (size_t i = 0; i < name.size();) {
		const uint8 first = name[i++];
		if (first < 0x20 || first == 0x7f)
			return false;
		if (first < 0x80)
			continue;
		const size_t extra = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
		if (first < 0xc2 || first > 0xf4 || i + extra > name.size())
			return false;
		const uint8 second = name[i];
		if ((first == 0xc2 && second < 0xa0) || (first == 0xe0 && second < 0xa0) ||
			(first == 0xed && second >= 0xa0) || (first == 0xf0 && second < 0x90) ||
			(first == 0xf4 && second >= 0x90))
			return false;
		for (size_t j = 0; j < extra; ++j)
			if ((name[i++] & 0xc0) != 0x80)
				return false;
	}
	return true;
}

void check_fields(const ryml::NodeRef& node, std::initializer_list<c4::csubstr> allowed) {
	if (!node.is_map())
		throw std::runtime_error("Expected a YAML mapping");
	for (const auto& field : node) {
		if (!field.has_key() || std::find(allowed.begin(), allowed.end(), field.key()) == allowed.end() ||
			node.find_child(field.key()).id() != field.id())
			throw std::runtime_error("Unexpected or duplicate field");
	}
}

std::string scalar(const ryml::NodeRef& node, const char* key) {
	const auto field = c4::to_csubstr(key);
	if (!node.is_map() || !node.has_child(field) || !node[field].has_val() || node[field].val_is_null())
		throw std::runtime_error(std::string("Missing or invalid field ") + key);
	const auto value = node[field].val();
	if (value.empty() || value.find('\0') != c4::csubstr::npos)
		throw std::runtime_error(std::string("Empty or invalid field ") + key);
	return std::string(value.str, value.len);
}

uint32 number(const ryml::NodeRef& node, const char* key) {
	const std::string text = scalar(node, key);
	uint32 value = 0;
	const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
	if (result.ec != std::errc() || result.ptr != text.data() + text.size())
		throw std::runtime_error(std::string("Invalid unsigned integer in ") + key);
	return value;
}

bool boolean(const ryml::NodeRef& node, const char* key) {
	std::string value = scalar(node, key);
	rathena::util::tolower(value);
	if (value != "true" && value != "false")
		throw std::runtime_error(std::string("Invalid boolean in ") + key);
	return value == "true";
}

s_vend_definition read_currency(const ryml::NodeRef& row) {
	check_fields(row, {"Id", "Type", "Name", "Item", "Icon"});
	s_vend_definition entry{};
	auto& currency = entry.currency;
	currency.id = number(row, "Id");
	if (!currency.id)
		throw std::runtime_error("Currency Id 0 is reserved");
	entry.name = scalar(row, "Name");
	if (!valid_currency_name(entry.name))
		throw std::runtime_error("Name must be 1-63 bytes of plain UTF-8 text");

	const std::string type = scalar(row, "Type");
	if (type == "Zeny") {
		currency.type = VEND_ZENY;
	} else if (type == "Cash") {
		currency.type = VEND_CASH;
	} else if (type == "Item") {
		const std::string item_name = scalar(row, "Item");
		const auto data = item_db.search_aegisname(item_name.c_str());
		if (!valid_currency_item(data.get()))
			throw std::runtime_error("Unknown or ineligible currency item " + item_name);
		currency.type = VEND_ITEM;
		currency.item_id = data->nameid;
		entry.icon = data->view_id ? data->view_id : data->nameid;
	} else {
		throw std::runtime_error("Unknown currency Type " + type);
	}
	if (currency.type != VEND_ITEM && row.has_child("Item"))
		throw std::runtime_error("Only Item currencies can specify Item");
	if (row.has_child("Icon"))
		entry.icon = number(row, "Icon");

	auto previous = issued.find(currency.id);
	if (previous != issued.end() && (previous->second.type != currency.type || previous->second.item_id != currency.item_id))
		throw std::runtime_error("Cannot reassign currency Id " + std::to_string(currency.id));
	return entry;
}

// 通用 YamlDatabase 会转换本地编码并忽略子文件导入失败. 直接用相同的
// ryml 解析 UTF-8 原文, 让任一导入或条目出错时整份目录都不生效.
void read_catalog(const std::string& path, std::vector<s_vend_definition>& entries, int depth) {
	if (depth > 16)
		throw std::runtime_error("Too many nested imports at " + path);
	std::ifstream file(path, std::ios::binary);
	if (!file)
		throw std::runtime_error("Cannot open " + path);
	const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad() || source.empty() || source.find('\0') != std::string::npos)
		throw std::runtime_error("Invalid file " + path);

	ryml::Parser parser;
	const size_t start = source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
	const auto tree = parser.parse_in_arena(c4::to_csubstr(path), c4::to_csubstr(source).sub(start));
	const auto root = tree.rootref();
	check_fields(root, {"Header", "Body", "Footer"});
	if (!root.has_child("Header") || (!root.has_child("Body") && !root.has_child("Footer")))
		throw std::runtime_error("Missing Header, Body or Footer in " + path);
	check_fields(root["Header"], {"Type", "Version", "Clear"});
	if (scalar(root["Header"], "Type") != "VENDING_CURRENCY_DB" || number(root["Header"], "Version") != 1)
		throw std::runtime_error("Invalid database header in " + path);
	if (root["Header"].has_child("Clear") && boolean(root["Header"], "Clear"))
		entries.clear();
	if (root.has_child("Body")) {
		if (!root["Body"].is_seq())
			throw std::runtime_error("Body must be a sequence in " + path);
		size_t index = 0;
		for (const auto& row : root["Body"]) {
			++index;
			try {
				if (entries.size() >= 64)
					throw std::runtime_error("Too many currencies (maximum 64)");
				auto entry = read_currency(row);
				for (const auto& existing : entries) {
					if (existing.currency.id == entry.currency.id)
						throw std::runtime_error("Duplicate currency Id");
					if (existing.currency.type == entry.currency.type && existing.currency.item_id == entry.currency.item_id)
						throw std::runtime_error("Duplicate currency asset");
				}
				entries.push_back(std::move(entry));
			} catch (const std::runtime_error& error) {
				throw std::runtime_error(path + " entry " + std::to_string(index) + ": " + error.what());
			}
		}
	}
	if (root.has_child("Footer")) {
		const auto footer = root["Footer"];
		check_fields(footer, {"Imports"});
		if (!footer.has_child("Imports") || !footer["Imports"].is_seq())
			throw std::runtime_error("Invalid Footer.Imports in " + path);
		for (const auto& import_node : footer["Imports"]) {
			check_fields(import_node, {"Path", "Mode", "Generator"});
			const std::string import_path = scalar(import_node, "Path");
			if (import_node.has_child("Mode")) {
				const auto mode = scalar(import_node, "Mode");
				if (mode != "Renewal" && mode != "Prerenewal")
					throw std::runtime_error("Invalid import Mode in " + path);
#ifdef RENEWAL
				if (mode != "Renewal")
#else
				if (mode != "Prerenewal")
#endif
					continue;
			}
			if (import_node.has_child("Generator")) {
				boolean(import_node, "Generator");
				continue;
			}
			read_catalog(import_path, entries, depth + 1);
		}
	}
}
} // namespace

const std::vector<s_vend_definition>& vending_currencies() {
	return catalog;
}

const s_vend_definition* vending_currency_find(uint32 id) {
	for (const auto& entry : catalog)
		if (entry.currency.id == id)
			return &entry;
	return nullptr;
}

bool vending_currency_restore(s_vend_currency& currency) {
	const bool legacy = !currency.id && !currency.type && !currency.item_id;
	if (legacy) {
		for (const auto& entry : catalog) {
			if (entry.currency.type == VEND_ZENY) {
				currency = entry.currency;
				return true;
			}
		}
		return false;
	}
	const auto* entry = vending_currency_find(currency.id);
	return entry && entry->currency.type == currency.type && entry->currency.item_id == currency.item_id &&
		(currency.type != VEND_ITEM || valid_currency_item(item_db.find(currency.item_id).get()));
}

bool vending_currency_item(const struct item& it) {
	if (!it.nameid || it.amount <= 0 || it.amount > MAX_AMOUNT || it.identify != 1 || it.bound ||
		it.expire_time || it.unique_id || it.equip || it.equipSwitch || it.refine || it.attribute || it.enchantgrade)
		return false;
	for (int i = 0; i < MAX_SLOTS; ++i)
		if (it.card[i])
			return false;
	for (int i = 0; i < MAX_ITEM_RDM_OPT; ++i)
		if (it.option[i].id || it.option[i].value || it.option[i].param)
			return false;

	const auto data = item_db.find(it.nameid);
	return valid_currency_item(data.get()) && (!data->stack.inventory || it.amount <= data->stack.amount) &&
		itemdb_cantrade(&it, 0, 0);
}

bool vending_currency_reload() {
	std::vector<s_vend_definition> fresh;
	try {
		read_catalog(std::string(db_path) + "/pandas/vending_currency.yml", fresh, 0);
	} catch (const std::exception& error) {
		ShowError("vending_currency_reload: %s. Currency catalog unchanged.\n", error.what());
		return false;
	}
	for (const auto& entry : fresh)
		issued.emplace(entry.currency.id, entry.currency);
	catalog.swap(fresh);
	vending_catalog_changed();
	return true;
}
#endif // Pandas_Extended_Vending
