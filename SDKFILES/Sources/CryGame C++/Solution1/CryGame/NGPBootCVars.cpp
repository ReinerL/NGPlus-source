//////////////////////////////////////////////////////////////////////
// [NGP] Boot-only settings -- see NGPBootCVars.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <string.h>
#include "NGPBootCVars.h"

// Scripts/MenuScreens/UISystemUtils.lua, UI.cvarsNeedingRelaunch.
const char *g_aNGPBootCVars[NGP_BOOT_CVAR_COUNT] =
{
	"e_beach",
	"e_use_global_fog_in_fog_volumes",
	"e_vegetation_min_size",
	"r_Quality_BumpMapping",
	"r_Vegetation_PerpixelLight",
	"e_light_maps_quality",
	"e_detail_texture_quality",
	"e_stencil_shadows",
	"e_shadow_maps",
	"e_cgf_load_lods",
	"es_EnableCloth",
	"r_Quality_Reflection",
	"sys_skiponlowspec",
	"s_MaxHWChannels",
	"s_CompatibleMode",
	"s_SpeakerConfig",
};

bool NGP_IsBootCVar(const char *szName)
{
	if (!szName)
		return false;
	for (int i = 0; i < NGP_BOOT_CVAR_COUNT; i++)
		if (g_aNGPBootCVars[i] && stricmp(szName, g_aNGPBootCVars[i]) == 0)
			return true;
	return false;
}

bool NGP_ParseCfgLine(const std::string &line, std::string &key, std::string &value, size_t &nValue, size_t &nValueEnd)
{
	if (line.compare(0, 2, "--") == 0)
		return false;
	size_t eq = line.find('=');
	if (eq == std::string::npos)
		return false;
	size_t a = 0;
	while (a < eq && (line[a] == ' ' || line[a] == '\t'))
		a++;
	size_t b = eq;
	while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t'))
		b--;
	size_t q1 = line.find('"', eq + 1);
	if (q1 == std::string::npos)
		return false;
	size_t q2 = line.find('"', q1 + 1);
	if (q2 == std::string::npos)
		return false;
	key = line.substr(a, b - a);
	value = line.substr(q1 + 1, q2 - q1 - 1);
	nValue = q1 + 1;
	nValueEnd = q2;
	return !key.empty();
}

// A value that fits between the quotes as it is: the cfg syntax has escapes,
// and a line end or control character would split the line.
static bool NGP_IsPlainCfgValue(const std::string &s)
{
	for (size_t i = 0; i < s.size(); i++)
	{
		unsigned char c = (unsigned char)s[i];
		if (c == '"' || c == '\\' || c < 0x20)
			return false;
	}
	return true;
}

// The line end of a cfg text: its first one, CRLF for a text without any
// (what the game writes).
static const char *NGP_CfgLineEnd(const std::string &text)
{
	size_t n = text.find('\n');
	if (n == std::string::npos)
		return "\r\n";
	return (n > 0 && text[n - 1] == '\r') ? "\r\n" : "\n";
}

bool NGP_SetCfgValues(std::string &text, const std::vector<std::string> &keys,
	const std::vector<std::string> &values, std::vector<std::string> &changed)
{
	changed.clear();
	size_t nKeys = keys.size() < values.size() ? keys.size() : values.size();
	if (nKeys == 0)
		return false;

	std::vector<int> found(nKeys, 0);		// a line names the key
	std::vector<int> written(nKeys, 0);		// its value was replaced
	std::string out;
	size_t pos = 0;
	while (pos < text.size())
	{
		size_t end = text.find('\n', pos);
		size_t next = (end == std::string::npos) ? text.size() : end + 1;
		std::string line = text.substr(pos, next - pos);
		pos = next;

		std::string key, value;
		size_t nValue, nValueEnd;
		if (NGP_ParseCfgLine(line, key, value, nValue, nValueEnd))
		{
			for (size_t i = 0; i < nKeys; i++)
			{
				if (stricmp(key.c_str(), keys[i].c_str()) != 0)
					continue;
				found[i] = 1;
				// A backslash in the line's value may be an escaped quote:
				// the span found would not be the value.
				if (value != values[i] && NGP_IsPlainCfgValue(values[i]) && value.find('\\') == std::string::npos)
				{
					line.replace(nValue, nValueEnd - nValue, values[i]);
					written[i] = 1;
				}
				break;
			}
		}
		out += line;
	}

	const char *szEol = NGP_CfgLineEnd(text);
	for (size_t i = 0; i < nKeys; i++)
	{
		if (found[i] || !NGP_IsPlainCfgValue(values[i]))
			continue;
		if (!out.empty() && out[out.size() - 1] != '\n')
			out += szEol;
		out += keys[i] + " = \"" + values[i] + "\"" + szEol;
		written[i] = 1;
	}

	for (size_t i = 0; i < nKeys; i++)
		if (written[i])
			changed.push_back(keys[i] + "=" + values[i]);
	if (changed.empty())
		return false;
	text = out;
	return true;
}
