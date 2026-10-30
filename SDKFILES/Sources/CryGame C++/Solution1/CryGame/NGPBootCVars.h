//////////////////////////////////////////////////////////////////////
// [NGP] Boot-only graphics and sound settings reach the boot
// (VANILLA_ISOLATION_SPEC.md, "Boot-only settings").
//
// CrySystem reads some cvars only while it boots (vanilla's
// UI.cvarsNeedingRelaunch: the options page asks for a relaunch after
// them). It boots from the root system.cfg, which NGPlus no longer writes,
// so a change the player applied in NGPlus never reached the next boot.
// NGP_SyncBootCVars (NGPVanillaIsolation.cpp) puts the current values of
// these cvars into the root file, and NGPlus's own cfgs leave them out
// (CCVarSaveDump skips NGP_IsBootCVar names): the root file is their one
// store, so a stale copy never loads over the booted values. The text work
// is here, with no engine calls, so CryGame and the desktop test
// (Mods/FarCryNGPlus/tools/boot_cvars_check.py) share this file.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_BOOT_CVARS_H
#define NGP_BOOT_CVARS_H

#include <string>
#include <vector>

// The cvars the engine applies only when it boots, as the vanilla script
// UI.cvarsNeedingRelaunch (Scripts/MenuScreens/UISystemUtils.lua) lists them.
#define NGP_BOOT_CVAR_COUNT 16
extern const char *g_aNGPBootCVars[NGP_BOOT_CVAR_COUNT];

// Whether a cvar is one of the boot-only list (case-insensitive). NGPlus's
// own cfgs leave these out: the root system.cfg is their one store.
bool NGP_IsBootCVar(const char *szName);

// key = "value", the syntax CSystemConfiguration::ParseSystemConfig reads;
// false for "--" comments and other lines. nValue / nValueEnd: the value's
// span inside the line.
bool NGP_ParseCfgLine(const std::string &line, std::string &key, std::string &value, size_t &nValue, size_t &nValueEnd);

// Sets keys[i] = "values[i]" in a cfg text: the value of every line that
// names the key (case-insensitive, "--" comments do not count) is replaced;
// a key no line names is appended as key = "value" at the end. Every other
// byte stays; new lines use the file's line end (the first one: CRLF or LF,
// CRLF for a file without any). A value with a quote, a backslash or a
// control character is not written (no escaping of the engine's cfg
// syntax), and a line whose own value holds a backslash is left alone.
// changed: "key=value" per key that was replaced or appended. Returns
// whether the text changed; text stays as it is when not.
bool NGP_SetCfgValues(std::string &text, const std::vector<std::string> &keys,
	const std::vector<std::string> &values, std::vector<std::string> &changed);

#endif // NGP_BOOT_CVARS_H
