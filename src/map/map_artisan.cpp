#include "map_artisan.hpp"

#include <algorithm>
#include <exception>
#include <regex>

#include <common/assistant.hpp>
#include <common/showmsg.hpp>
#include <common/utilities.hpp>

using namespace rathena;

// Method:      hasCatchPet
// Description: 提取 pet 的诱饵道具编号或 mpet 的魔物编号列表
// Parameter:   const std::string& script
// Parameter:   uint32& lure_id 默认使用当前道具编号
// Parameter:   std::vector<uint32> & pet_mobid
// Returns:     bool
// Author:      Sola丶小克(CairoLee)  2019/10/13 15:59
bool hasCatchPet(const std::string& script, uint32& lure_id, std::vector<uint32>& pet_mobid) {
	pet_mobid.clear();
	if (!strContain("pet", script))
		return false;

	try {
		static const std::regex pattern(R"(\b(multicatchpet|catchpet|mpet|pet)\b\s*\(?([\d,\s]*)\)?\s*;)", std::regex::icase);
		std::smatch match_result;
		if (!std::regex_search(script, match_result, pattern))
			return false;

		std::string cmd = util::tolower_copy(match_result[1].str());
		std::string params = util::trim_copy(match_result[2].str());
		if (cmd == "pet" || cmd == "catchpet") {
			if (!params.empty())
				lure_id = static_cast<uint32>(std::stoul(params.substr(0, params.find(','))));
			return true;
		}
		if (params.empty())
			return false;

		lure_id = 0;
		for (const std::string& it : strExplode(params, ',')) {
			pet_mobid.push_back(std::stoi(util::trim_copy(it)));
		}

		std::sort(pet_mobid.begin(), pet_mobid.end());
		pet_mobid.erase(std::unique(pet_mobid.begin(), pet_mobid.end()), pet_mobid.end());
	}
	catch (const std::regex_error& e) {
		ShowWarning("%s throw regex_error : %s\n", __func__, e.what());
		return false;
	}
	catch (const std::exception& e) {
		ShowWarning("%s throw exception : %s\n", __func__, e.what());
		pet_mobid.clear();
		return false;
	}

	return true;
}

// Method:      hasCallfunc
// Description: 判断一个脚本是否调用了 callfunc 指令
// Parameter:   const std::string& script
// Returns:     bool
// Author:      Sola丶小克(CairoLee)  2019/10/13 15:59
bool hasCallfunc(const std::string& script) {
	if (!strContain("callfunc", script))
		return false;

	return isRegexMatched(script, R"(.*?callfunc(\s.*|\(\s*)\"(.*?)\".*?)");
}
