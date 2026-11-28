
//////////////////////////////////////////////////////////////////////
//
//	Crytek Source code 
//	Copyright (c) Crytek 2001-2004
//
//  File: StringTableMgr.cpp
//  Description: implementation of the CStringTableMgr class.
//
//  History:
//  - Aug 2002: File created 
//	- February 2005: Modified by Marco Corbetta for SDK release
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "StringTableMgr.h"
#include "ScriptObjectLanguage.h"
#include "IXMLDOM.h"
#include <StlUtils.h>
#include <IInput.h>
#include "NGPHeapCheck.h"	// [NGP] CrySystem free-list watchdog
#include "NGPKeyNames.h"	// [NGP] character keys: layout letter or US name
#include "NGPAnsiText.h"	// [NGP] a Lua byte string widened with the ANSI code page

// [NGP] NGPKeyNames.cpp lists the character keys by their XKEY values
typedef char NGP_XKeyValuesCheck[(XKEY_0 == 0x17 && XKEY_A == 0x21 && XKEY_W == 0x37
	&& XKEY_SLASH == 0x45 && XKEY_OEM_102 == 0x80) ? 1 : -1];

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
 
//////////////////////////////////////////////////////////////////////
CStringTableMgr::CStringTableMgr()
{
	m_pSystem=NULL;
	m_pLanguageStriptObject=NULL;
}

//////////////////////////////////////////////////////////////////////
CStringTableMgr::~CStringTableMgr()
{
}

//////////////////////////////////////////////////////////////////////
bool CStringTableMgr::Load(ISystem *pSystem,CScriptObjectLanguage &oLang, string sLanguage)
{
	m_pSystem=pSystem;
	m_sLanguage=sLanguage;
	m_pLanguageStriptObject=&oLang;
	m_vStrings.clear();
	
	// input localization

	// keyboard
	for (int i = 0; i <= 0x80; i++)
	{
		AddControl(i);
	}

	// [NGP] "[key]" of the character keys for the HUD prompts
	for (int i = 0; i <= 0x80; i++)
	{
		if (NGP_IsCharKey(i))
			NGPSetKeyTag(i, true);
	}
	NGPLogKeyNames("string table load");

	// mouse
	for (int i = 1; i <= 0x0f; i++)
	{
		AddControl(i*0x10000);
	}

	return (true);
}

//////////////////////////////////////////////////////////////////////
// [NGP] CryInput's GetOSKeyName copies DirectInput's ANSI key name into the
// wide string byte by byte (swprintf "%S" in the C locale), so a name in the
// ANSI code page came out as Latin-1 letters: under a Russian layout the W
// key, Cyrillic small tse (cp1251 0xF6), showed as o-umlaut in Options >
// Controls. Decode the bytes with the ANSI code page; a one-letter name is
// upper-cased like the Latin ones. A name that already holds real Unicode
// is kept.
static void NGP_DecodeOSKeyName(wchar_t *szwName, int nSize)
{
	char szBytes[256];
	int n = 0;
	while (szwName[n] && n < 255)
	{
		if (szwName[n] > 0xFF)
			return;
		szBytes[n] = (char)szwName[n];
		n++;
	}
	szBytes[n] = 0;

	wchar_t szwDecoded[256] = {0};
	if (MultiByteToWideChar(CP_ACP, 0, szBytes, -1, szwDecoded, 256) <= 0)
		return;
	if (szwDecoded[0] && !szwDecoded[1])
		CharUpperBuffW(szwDecoded, 1);
	wcsncpy(szwName, szwDecoded, nSize);
}

//////////////////////////////////////////////////////////////////////
// [NGP] The displayed name of a key (NGPKeyNames.h): a key that types a
// character is named after the character of the current layout, or by its
// US name where the game's fonts may not draw the layout's code page. Its
// name is not taken from DirectInput's ANSI bytes: decoded with the system's
// ANSI code page they lose every letter that code page lacks (a Cyrillic
// layout under a Western system locale). Other keys: DirectInput's name,
// decoded.
static void NGP_DisplayKeyName(int nKey, wchar_t *szwName, int nSize)
{
	wchar_t szwChar[2];
	if (NGP_KeyCharName(nKey, szwChar, NULL))
	{
		wcsncpy(szwName, szwChar, nSize);
		return;
	}
	NGP_DecodeOSKeyName(szwName, nSize);
}

//////////////////////////////////////////////////////////////////////
void CStringTableMgr::AddControl(int nKey)
{
	IInput *pInput = m_pSystem->GetIInput();

	if (!pInput)
	{
		return;
	}

	wchar_t szwKeyName[256] = {0};
	char		szKey[256] = {0};

	if (!IS_MOUSE_KEY(nKey))
	{
		if (pInput->GetOSKeyName(nKey, szwKeyName, 255))
		{
			sprintf(szKey, "control%d", nKey);

			int nID = (int)m_vStrings.size();

			m_keysMap[szKey] = nID;
			m_pLanguageStriptObject->AddString(szKey,nID);

			// [NGP] the narrow (English) string keeps the ANSI bytes as they
			// were; the displayed wide string is the display name
			sprintf(szKey, "%S", szwKeyName);
			m_vEnglishStrings.push_back(szKey);

			NGP_DisplayKeyName(nKey, szwKeyName, 255);
			m_vStrings.push_back(szwKeyName);
		}
	}
}

//////////////////////////////////////////////////////////////////////
// [NGP] DirectInput names a key after the character it gives in the
// thread's current layout, at every GetObjectInfo (measured on Windows 11:
// the W key "ц" under Russian, "W" right after a switch to English). The
// strings are set in place: a key without a name at Load keeps none, so the
// vectors never grow (no reallocation under a caller's EnumString result).
void CStringTableMgr::NGPRefreshControls()
{
	IInput *pInput = m_pSystem ? m_pSystem->GetIInput() : NULL;
	if (!pInput)
		return;

	for (int nKey = 0; nKey <= 0x80; nKey++)
	{
		char szKey[32];
		sprintf(szKey, "control%d", nKey);
		StringsKeyMap::iterator it = m_keysMap.find(szKey);
		if (it == m_keysMap.end())
			continue;
		int nID = it->second;
		wchar_t szwKeyName[256] = {0};
		if (nID < 0 || nID >= (int)m_vStrings.size() || !pInput->GetOSKeyName(nKey, szwKeyName, 255))
			continue;
		if (nID < (int)m_vEnglishStrings.size())
		{
			char szName[256] = {0};
			sprintf(szName, "%S", szwKeyName);
			m_vEnglishStrings[nID] = szName;
		}
		NGP_DisplayKeyName(nKey, szwKeyName, 255);
		m_vStrings[nID] = szwKeyName;
	}

	for (int nKey = 0; nKey <= 0x80; nKey++)
	{
		if (NGP_IsCharKey(nKey))
			NGPSetKeyTag(nKey, false);
	}
	NGPLogKeyNames("layout switch");
}

//////////////////////////////////////////////////////////////////////
// [NGP] ngp_keytag<key>: "[" + the key's display name + "]" (NGPKeyNames.h).
// The HUD prompts draw it as a "@" token: WriteHudString localizes tokens
// into wide strings, while a plain string reaches the font byte by byte
// (byte N as U+00N), so a Cyrillic letter could not show. The brackets are
// in the string because a token ends only at a space or the string's end.
// English column: the key's US name.
void CStringTableMgr::NGPSetKeyTag(int nKey, bool bAdd)
{
	wchar_t szwChar[2];
	if (!NGP_KeyCharName(nKey, szwChar, NULL))
		return;
	wstring sTag(L"[");
	sTag += szwChar;
	sTag += L"]";
	char szKey[32];
	sprintf(szKey, "ngp_keytag%d", nKey);
	if (!bAdd)
	{
		// in place, as NGPRefreshControls sets the control<key> strings
		StringsKeyMap::iterator it = m_keysMap.find(szKey);
		if (it != m_keysMap.end() && it->second >= 0 && it->second < (int)m_vStrings.size())
			m_vStrings[it->second] = sTag;
		return;
	}
	if (!m_pLanguageStriptObject)
		return;
	char szEnglish[8];
	sprintf(szEnglish, "[%c]", NGP_KeyUSName(nKey));
	int nID = (int)m_vStrings.size();
	m_keysMap[szKey] = nID;
	m_pLanguageStriptObject->AddString(szKey, nID);
	m_vEnglishStrings.push_back(szEnglish);
	m_vStrings.push_back(sTag);
}

//////////////////////////////////////////////////////////////////////
// [NGP] "[NGP] KEYNAMES <when>: layout 04190419, code page 1251 (fonts
// draw it), ACP 1251, W = U+0426 (layout letter)": what the character keys
// are named after. \001: verbosity 1, the line reaches log.txt.
void CStringTableMgr::NGPLogKeyNames(const char *szWhen)
{
	if (!m_pSystem || !m_pSystem->GetILog())
		return;
	unsigned int nHKL = (unsigned int)(UINT_PTR)GetKeyboardLayout(0);
	unsigned int nCP = NGP_LayoutCodePage(nHKL);
	wchar_t szwW[2] = {0, 0};
	bool bLetter = false;
	NGP_KeyCharName(XKEY_W, szwW, &bLetter);
	m_pSystem->GetILog()->Log("\001[NGP] KEYNAMES %s: layout %08X, code page %u (%s), ACP %u, W = U+%04X (%s)",
		szWhen, nHKL, nCP, NGP_FontsDrawCodePage(nCP) ? "fonts draw it" : "fonts may not draw it",
		(unsigned int)GetACP(), (unsigned int)szwW[0], bLetter ? "layout letter" : "US name");
}

//////////////////////////////////////////////////////////////////////
// Retrieve a string by ID from the string-table.
const wstring & CStringTableMgr::EnumString(int nID) const
{
	static wstring unknown (L"???");

	if( nID<0 || nID>=int(m_vStrings.size()) )
		return (unknown);// string doesnt exist, return "???"

	return (m_vStrings[nID]);
}

//////////////////////////////////////////////////////////////////////
// Loads a string-table from a Excel XML Spreadsheet file.
bool CStringTableMgr::LoadExcelXmlSpreadsheet( const string &sFileName )
{ 	
	string sPath="LANGUAGES/"+sFileName;

	// check if this table has already been loaded
	FileNamesMapItor nit = m_mapLoadedTables.find(sPath);		
	if (nit!=m_mapLoadedTables.end())
		return (true);

	// [NGP] Are CrySystem's free lists sound before this parse? (NGPHeapCheck.h)
	NGP_HeapCheckAt(m_pSystem, ("before " + sPath).c_str());

	XDOM::IXMLDOMDocumentPtr pDoc=m_pSystem->CreateXMLDocument();
	
	// load xml-file	
	if (!pDoc->load(sPath.c_str()))
		return (false);

	m_mapLoadedTables[sFileName] = NULL;

	XDOM::IXMLDOMNodeListPtr pNodeList;

	XDOM::IXMLDOMNodePtr pString;
	XDOM::IXMLDOMNodePtr pEnum;
	XDOM::IXMLDOMNodePtr pValue;

	XDOM::IXMLDOMNodeListPtr pWorksheetList = pDoc->getElementsByTagName("Worksheet");
	pWorksheetList->reset();
	XDOM::IXMLDOMNodePtr pWorksheetNode = pWorksheetList->nextNode();
	if (!pWorksheetNode)
		return false;

	XDOM::IXMLDOMNodeListPtr pTableList = pWorksheetNode->getElementsByTagName("Table");
	pTableList->reset();
	XDOM::IXMLDOMNodePtr pTableNode = pTableList->nextNode();
	if (!pTableNode)
		return false;

	XDOM::IXMLDOMNodeListPtr pRowsList = pTableNode->getElementsByTagName("Row");

	XDOM::IXMLDOMNodePtr pRowNode;
	XDOM::IXMLDOMNodePtr pCellNode;
	
	int nRow = 0;
	pRowsList->reset();
	// get all strings in table
	while (pRowNode = pRowsList->nextNode())
	{
		XDOM::IXMLDOMNodeListPtr pCellList = pRowNode->getElementsByTagName("Cell");
		
		nRow++;

		if (nRow == 1) // Skip first row, it only have description.
			continue;
		
		const char* sKeyString = "";
		const char* sEnglishString = "";
		const char* sLanguageString = "";

		int nCell = 0;
		pCellList->reset();
		while (pCellNode = pCellList->nextNode())
		{
			XDOM::IXMLDOMNodeListPtr pDataList = pCellNode->getElementsByTagName("Data");
			if (pDataList==NULL)
				continue;

			pDataList->reset();
			XDOM::IXMLDOMNodePtr pDataNode = pDataList->nextNode();
			if (!pDataNode)
				continue;

			//CellNode->getTex
			switch (nCell)
			{
			// First cell is message key.
			case 0:
				sKeyString = pDataNode->getText();
				break;
			// Second cell is english message.
			case 1:
				sEnglishString = pDataNode->getText();
				break;
			// Third cell is local language.
			case 2:
				sLanguageString = pDataNode->getText();
				break;
			};
			nCell++;
		}

		const char *sUTF_8_Str = sLanguageString;
		if (strlen(sUTF_8_Str) == 0)
		{
			sUTF_8_Str = sEnglishString;
		}

		int nUTF_8_Len = strlen(sUTF_8_Str);
		int nUnicodeLen = nUTF_8_Len + 16; // + 16 just for safety.
		wchar_t *sUnicodeStr = new wchar_t[ nUnicodeLen*sizeof(wchar_t) + 16 ];
		// Use UTF-8 multibyte unicode decoding to convert to wide string.
		// This is potentially not portable, so for different platforms, alternative function must be used.
#if defined(LINUX)
		mbstowcs( sUnicodeStr, sUTF_8_Str, nUTF_8_Len );
		sUnicodeStr[ nUTF_8_Len ] = 0;
#else
		MultiByteToWideChar( CP_UTF8,0,sUTF_8_Str,-1,sUnicodeStr,nUnicodeLen );
#endif
		wstring unicodeStr = sUnicodeStr;
		wstring::size_type nPos;
		while ((nPos = unicodeStr.find(L"\\n",0,2))!=wstring::npos)
		{
			unicodeStr.replace(nPos,2,L"\n");
		}

		SAFE_DELETE_ARRAY(sUnicodeStr);

		if (m_keysMap.find(sKeyString) != m_keysMap.end())
		{
			//m_pSystem->GetILog()->Log("\003$6Localized String '%s' Already Loaded!", sKeyString);
		}
		else
		{
			int nID = (int)m_vStrings.size();

			char szLowerCaseKey[1024];
			strcpy(szLowerCaseKey,sKeyString);
			strlwr(szLowerCaseKey);
			m_vStrings.push_back( unicodeStr );
			m_vEnglishStrings.push_back( sEnglishString );
			m_keysMap[szLowerCaseKey] = nID;
			m_pLanguageStriptObject->AddString( sKeyString,nID );
		}
	}
	return (true);
}

//////////////////////////////////////////////////////////////////////////
// Loads a string-table from a XML-file.
bool CStringTableMgr::LoadStringTable(string sFileName)
{
	return LoadExcelXmlSpreadsheet( sFileName );
}

//////////////////////////////////////////////////////////////////////////
bool CStringTableMgr::LookupString( const char *sKey,wstring &sLocalizedString )
{
	assert(sKey);

	// Label sign.
	if (sKey[0] == '@')
	{
		char szLowKey[512];
		strcpy(szLowKey,sKey);
		strlwr(szLowKey);

		int nId = stl::find_in_map( m_keysMap,szLowKey,-1 );
		if (nId >= 0)
		{
			sLocalizedString = m_vStrings[nId];
			return true;
		}
		else 
		{
			nId = stl::find_in_map( m_keysMap,szLowKey+1,-1 );
			if (nId >= 0)
			{
				sLocalizedString = m_vStrings[nId];
				return true;
			}
			else
			{
				//GameWarning( "Localized string for Label <%s> not found",sKey );
				AppendToUnicodeString(sKey, sLocalizedString);

				return false;
			}
		}
	}
	else
	{
		//GameWarning( "Not a valid localized string Label <%s>, must start with @ symbol",sKey );
	}

	AppendToUnicodeString(sKey, sLocalizedString);

	return false;
}

//////////////////////////////////////////////////////////////////////////
bool CStringTableMgr::LookupEnglishString( const char *sKey, string &sLocalizedString )
{
	assert(sKey);

	// Label sign.
	if (sKey[0] == '@') 
	{
		char szLowKey[512];
		strcpy(szLowKey,sKey);
		strlwr(szLowKey);

		int nId = stl::find_in_map( m_keysMap,szLowKey,-1 );
		if (nId >= 0)
		{
			sLocalizedString = m_vEnglishStrings[nId];
			return true;
		}
		else 
		{
			nId = stl::find_in_map( m_keysMap,szLowKey+1,-1 );
			if (nId >= 0)
			{
				sLocalizedString = m_vEnglishStrings[nId];
				return true;
			}
			else
			{				
				AppendToAsciiString(sKey, sLocalizedString);
				return false;
			}
		}
	}
	else
	{
		//GameWarning( "Not a valid localized string Label <%s>, must start with @ symbol",sKey );
	}

	AppendToAsciiString(sKey, sLocalizedString);

	return false;
}

//////////////////////////////////////////////////////////////////////////
void CStringTableMgr::Localize(const string &sString, wstring &sLocalizedString, bool bEnglish )
{ 	
	// scan the string
	bool done = false;

	int len = sString.length();
	int curpos = 0;
	while (!done)
	{
		int pos = sString.find_first_of("@", curpos);
		if (pos == string::npos)
		{
			// did not find anymore, so we are done
			done = true;
			pos = len;
		}
    // found an occurence

		// we have skipped a few characters, so copy them over
		if (pos > curpos)
		{
			// skip
			AppendToUnicodeString(sString.substr(curpos, pos - curpos), sLocalizedString);
			curpos = pos;
		}

		if (curpos == pos)
		{
			// find the end of the label
			int endpos = sString.find_first_of(" ", curpos);
			if (endpos == string::npos)
			{
				// have reached the end
				done = true;
				endpos = len;
			}

			if (endpos > curpos)
			{
				// localize token		
				if (bEnglish)
				{
					string sLocalizedToken;

					LookupEnglishString(sString.substr(curpos, endpos - curpos).c_str(), sLocalizedToken);

					AppendToUnicodeString(sLocalizedToken, sLocalizedString);
				}
				else
				{
					wstring sLocalizedToken;

					LookupString(sString.substr(curpos, endpos - curpos).c_str(), sLocalizedToken);

					// append
					sLocalizedString+=sLocalizedToken;
				}			

				curpos = endpos;
			}
		}
	}
}

//////////////////////////////////////////////////////////////////////////
bool CStringTableMgr::GetSubtitleLabel(const char *_szFilename,char *szLabel)
{		
	if (!_szFilename || !szLabel)
		return (false);
	
	char szFilename[512];
	strcpy(szFilename,_szFilename);
	strlwr(szFilename);

  ptrdiff_t len = strlen(szFilename)-1;
  if (len<=1)    
    return (false);  

	char szFilenameCopy[512];
	strcpy(szFilenameCopy,szFilename);
	char *szIn=&szFilenameCopy[len];

	// remove path
	while ((len>0) && (*szIn) && (*szIn!='/') && (*szIn!='\\'))
	{
		szIn--;
    len--;
	}

	szIn++;
  len = strlen(szIn)-1;
  if (len<=1)      
    return (false);  

	// strip extension
  while (szIn[len])
  {
    if (szIn[len]=='.')
    {
      break;
    }
    len--;
    if (!len)
    {      
      return (false);
    }
  }
  
  char szTemp[256];
  strncpy(szTemp, szIn, len);
  szTemp[len] = 0;		

	int nId = stl::find_in_map( m_keysMap,szTemp,-1 );

	if (nId>=0)		
	{        

    // changed this, was copying szIn (original filename) into szLabel
		sprintf(szLabel,"@%s",szTemp);
		return (true);	
	}

	return (false);
} 

//////////////////////////////////////////////////////////////////////////
void CStringTableMgr::AppendToUnicodeString(const string& sSource, wstring &sDest)
{
	std::vector<wchar_t> swTemp;
	swTemp.resize(sSource.size()+1);

#if defined(LINUX)
	swprintf (&swTemp[0], swTemp.size(), L"%S", sSource.c_str());
#else
	// [NGP] a plain Lua string is a byte string of the system's ANSI code
	// page: its letters, not byte N as U+00N (swprintf's %S in the C locale).
	// A folder named in Cyrillic (a profile) drew as Latin-1 letters
	// otherwise. NGPAnsiText.h
	NGP_AnsiToWide(sSource.c_str(), (int)strlen(sSource.c_str()), &swTemp[0], (int)swTemp.size(), CP_ACP);
#endif
	wstring tmp(&swTemp[0]);
	sDest += tmp;
}

//////////////////////////////////////////////////////////////////////////
void CStringTableMgr::AppendToAsciiString(const string& sSource, string &sDest)
{
	std::vector<char> sTemp;
	sTemp.resize(sSource.size()+1);

	sprintf (&sTemp[0], "%S", sSource.c_str());
	string tmp(&sTemp[0]);
	sDest += tmp;
}