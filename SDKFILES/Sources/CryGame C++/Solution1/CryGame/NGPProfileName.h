// [NGP] Profile name guard shared by the save, config and profile-delete
// paths. A profile name becomes a folder under Mods/FarCryNGPlus/profiles/,
// so it must not be able to leave that folder or alias another one.
//
// Allowed: whatever the Profiles input box lets the player type (the box is
// path-safe), so spaces and letters of the player's codepage (e.g. Cyrillic)
// work. Rejected:
//  - path and wildcard characters \ / : * ? " < > |, the characters the
//    input box also refuses (@ # %), control characters and DEL;
//  - more than 64 bytes;
//  - a leading or trailing space or dot: Windows drops trailing ones ("Bob."
//    would open the folder "Bob"); a leading dot covers "." and "..";
//  - a leading $: the Profiles list shows "$...$" as an unselectable header;
//  - names whose part before the first dot is a Windows device name (CON,
//    PRN, AUX, NUL, COM1-9, LPT1-9: no such folder can exist) or "defaults"
//    (the shipped Mods/FarCryNGPlus/profiles/defaults/ language cfgs, which
//    removing that profile would delete). Case-insensitive.
// The Lua mirror is NGP_Profile:IsValidName (Scripts/NGPlus/Profile.lua).
#ifndef NGP_PROFILE_NAME_H
#define NGP_PROFILE_NAME_H

#include <ctype.h>
#include <string.h>

inline bool NGP_IsValidProfileName(const char *name)
{
	if (!name || !*name) return false;
	int n = 0;
	for (const char *p = name; *p; ++p, ++n)
	{
		if (n >= 64) return false;
		unsigned char c = (unsigned char)*p;
		if (c < 0x20 || c == 0x7F) return false;
		switch (c)
		{
		case '\\': case '/': case ':': case '*': case '?':
		case '"': case '<': case '>': case '|':
		case '@': case '#': case '%':
			return false;
		}
	}
	unsigned char first = (unsigned char)name[0];
	unsigned char last = (unsigned char)name[n - 1];
	if (first == ' ' || first == '.' || first == '$' || last == ' ' || last == '.') return false;

	char base[65];
	int b = 0;
	for (const char *p = name; *p && *p != '.' && b < 64; ++p)
		base[b++] = (char)tolower((unsigned char)*p);
	base[b] = 0;
	static const char *s_reserved[] = {
		"defaults", "con", "prn", "aux", "nul",
		"com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
		"lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
	};
	for (unsigned int i = 0; i < sizeof(s_reserved) / sizeof(s_reserved[0]); ++i)
		if (!strcmp(base, s_reserved[i])) return false;
	return true;
}

#endif // NGP_PROFILE_NAME_H
