//////////////////////////////////////////////////////////////////////
// [NGP] Names of the keys that type a character (CRYGAME_DLL_SPEC.md,
// section 55; KEYBOARD_LAYOUT_SPEC.md, "Key names: layout letter or US
// name").
//
// Options > Controls ("@control<key>") and the HUD prompts
// ("@ngp_keytag<key>", "[W]") name the digit, letter and punctuation keys
// after the character the key types in the keyboard layout of the moment,
// upper-cased: Cyrillic tse for W under Russian, O umlaut for the umlaut key
// under German.
// The game's fonts (the same files in every language pak: ARIALNB, HATTEN,
// impact, lucon) draw every character of the ANSI code pages 1250, 1251,
// 1252, 1253, 1254 and 1257 (WGL4) and none of the Hebrew, Arabic, Thai,
// Vietnamese or CJK ones. A layout whose code page is not one of those, or a
// character its own code page lacks, is named by the key's US name instead.
//
// The names are wide strings drawn through the string table: a plain Lua
// string is a byte string of the system's ANSI code page (NGPAnsiText.h;
// byte N as U+00N before 2026-11-20), so a layout's letter that the ANSI
// code page lacks could never show that way, in any language.
//
// No engine calls: the choice (NGP_ChooseKeyName) is checked on the desktop
// by tools/key_names_check.py.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_KEY_NAMES_H
#define NGP_KEY_NAMES_H

// True for the keys that type a character: XKEY_0 .. XKEY_SLASH and
// XKEY_OEM_102 (CryCommon/IInput.h).
bool NGP_IsCharKey(int nXKey);

// The key's name in the US layout ("W", "1", ";"), 0 for another key.
char NGP_KeyUSName(int nXKey);

// True when the game's fonts draw every character of ANSI code page nCP.
bool NGP_FontsDrawCodePage(unsigned int nCP);

// The ANSI code page of the language of keyboard layout nHKL (the layout's
// low word); 0 for a language without one (Unicode only: Georgian, Hindi).
unsigned int NGP_LayoutCodePage(unsigned int nHKL);

// The choice. szwTyped: what the key types in the layout with no modifier,
// nTyped its ToUnicodeEx result (characters; -1 a dead key, whose own
// character is in szwTyped). nLangID: the layout's language (its casing
// rules: Turkish i). nLayoutCP: the layout's ANSI code page. cUS: the key's
// US name. Writes one character and the terminating 0 to szwName. Returns
// true for the layout's character, upper-cased (the small letter when only
// it can be drawn), false for the US name: no single character, a control
// character, or one outside ASCII that the fonts may not draw (the layout's
// code page is not one of theirs, or lacks it; no best-fit substitute
// counts).
bool NGP_ChooseKeyName(const wchar_t *szwTyped, int nTyped, unsigned int nLangID, unsigned int nLayoutCP, char cUS,
	wchar_t szwName[2]);

// The name of key nXKey in the calling thread's keyboard layout (the game
// thread: CStringTableMgr). False for a key that types no character
// (!NGP_IsCharKey). *pbLetter (may be NULL): the layout's character (true) or
// the US name (false).
bool NGP_KeyCharName(int nXKey, wchar_t szwName[2], bool *pbLetter);

#endif // NGP_KEY_NAMES_H
