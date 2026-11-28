//////////////////////////////////////////////////////////////////////
// [NGP] Weapon materials: run-time shader overrides on the material slots
// of the weapon models. See NGPWeaponMaterials.h and
// Mods/FarCryNGPlus/specs/WEAPON_MATERIALS_SPEC.md.
//
// A slot is one CMatInfo of a model's leaf buffer. Its shader item is set
// to the material's item and the original is kept for ngp_wmtl 0. An item
// this file puts on a slot gets as many references as the slot owns, so
// the editor may free the material it came from (it does on each edit)
// while the slot still draws with it, and the model's destruction drops
// exactly what was added; the references are dropped when the slot gets
// another item or its original back. A character instance's leaf buffer
// is a copy (CryModelSubmesh::CopyLeafBuffers, UNIQUE_VERT_BUFF_PER_INSTANCE)
// whose CLeafBuffer::CopyTo adds two references per item, and its
// destruction drops two (CryModelSubmesh::DeleteLeafBuffers, then
// ~CLeafBuffer for m_bMaterialsWasCreatedInRenderer): two per character
// slot. A static object's slot owns one (CStatObj::ShutDown); one more
// when its leaf buffer has m_bMaterialsWasCreatedInRenderer set. With one
// reference on a character slot, the cached item was freed at the first
// weapon-class reset (new game, load) and the next reset crashed in
// DeleteLeafBuffers (2026-10-14).
//
// The slot indices come from tools/weapon_materials.py, in the engine's
// indexation: a character (first-person model) counts the standard
// material chunks of the CGF (CryModelGeometryLoader), a static object
// (world model) the standard ones as well (CryStaticModel::LoadMaterials
// adds no multi material), found through
// CMatInfo::m_nCGFMaterialID because unused slots are dropped at load.
//
// The world models are held for the session, across level loads. A level
// load resets the game's surface manager (CXGame::Reset ->
// CXSurfaceMgr::Reset): in vanilla it forgets every physical material and
// learns them again as the new level's objects are physicalized
// (CStatObj::Physicalize -> EnumPhysMaterial); since [NGP] §66 it keeps the
// object surfaces, and what follows matters after Game:NGPResetSurfaces
// (the vanilla reset). A held object is not physicalized again; its
// surfaces keep their ids (stable: the order of Scripts/Materials), but an id
// nobody registered again maps to mat_default (GetMaterialBySurfaceID). Every
// pass therefore asks for the physical materials of a held object's file by
// name (NGPKeepSurfaces), which registers a missing one. The names come from
// the CGF's material chunks, not from the leaf buffer: the nodraw hull that
// carries a weapon's collision surface (s_m4hull(NoDraw)/mat_metal_plate_nd)
// is not a slot of the leaf buffer.
//
// Shader templates (CryVision, the mutated arms' TemplNull, ...) are kept
// per slot as an index into the slot shader's own template table
// (SShader::AddTemplate; CryModelSubmesh / CStatObj store the indices). An
// index made for one shader means nothing, or another template, on the
// next: a template set on a slot before its item changes stays wrong until
// the template is set again. Two things keep them right ([NGP] §54):
// a weapon class's new models get their items at once, in
// CWeaponClass::InitModels, before anything draws them or puts a template
// on them (NGP_WeaponMaterialsOnClassModels); and when a pass changes a
// slot of the first-person model in the player's hands, the player's
// shader effects are applied again (NGPReapplyPlayerEffects).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <I3DEngine.h>
#include <IShader.h>
#include <IStatObj.h>
#include <ICryAnimation.h>
#include <ICryPak.h>
#include <list2.h>
#include "WeaponClass.h"
#include "WeaponSystemEx.h"
#include "NGPWeaponMaterials.h"

namespace
{
	const char *NGP_WMTL_LIBRARY = "NGP_Weapons";
	const char *NGP_WMTL_SHIPPED = "Materials/WeaponMaterials.xml";
	const char *NGP_WMTL_SHIPPED_MOD = "Mods/FarCryNGPlus/Materials/WeaponMaterials.xml";
	const char *NGP_WMTL_DEV = "Editor/Materials/NGP_Weapons.xml";
	const DWORD NGP_WMTL_TICK_MS = 100;			// full pass at most every 100 ms (wall clock:
												// the engine timer restarts on every level load)
	const int NGP_WMTL_NEW_OBJECTS_PER_PASS = 2;	// world models taken per pass (no load spike)
	const int NGP_WMTL_MAX_SLOTS = 64;			// sanity bound on a leaf buffer's material count

	// CGF layout (CryHeaders.h): FILE_HEADER (signature "CryTek", version at
	// 12, chunk table offset at 16), the table (count, then CHUNK_HEADER_0744
	// entries: type, version, offset, id), a material chunk's name after its
	// own CHUNK_HEADER.
	const int NGP_CGF_VERSION = 0x0744;			// GeomFileVersion
	const unsigned int NGP_CGF_CHUNK_MTL = 0xCCCC000C;	// ChunkType_Mtl
	const int NGP_CGF_HEADER_SIZE = 20;			// sizeof(FILE_HEADER)
	const int NGP_CGF_CHUNK_ENTRY = 16;			// sizeof(CHUNK_HEADER_0744)
	const int NGP_CGF_MTL_NAME = 64;			// MTL_CHUNK_DESC::name
	const int NGP_CGF_MAX_CHUNKS = 4096;		// sanity bound on the chunk count
	const long NGP_CGF_MAX_BYTES = 16 * 1024 * 1024;	// a weapon CGF is well under 1 MB
	const int NGP_WMTL_MAX_LOD = 2;				// MAX_STATOBJ_LODS_NUM - 1
	const int NGP_WMTL_CHARACTER_SLOT_REFS = 2;	// copied leaf buffer: CopyTo adds 2, destruction drops 2
	const int NGP_WMTL_OBJECT_SLOT_REFS = 1;	// CStatObj::ShutDown drops 1, then deletes the list
	const int NGP_WMTL_MAX_TEMPLATES = 64;		// template indices the probe looks at (EFT_USER_FIRST is 30)
	const int NGP_WMTL_PLAYER_WEAPON_SLOT = 1;	// the player entity's character slot of the first-person weapon

	// Editor material flags (CMatMan EMtlFlagsFromXml) and the leaf buffer
	// resource flags they map to (CryHeaders.h MTLFLAG_*).
	const int NGP_MF_WIRE = 0x0001;
	const int NGP_MF_2SIDED = 0x0002;
	const int NGP_MF_ADDITIVE = 0x0004;
	const int NGP_MF_ADDITIVE_DECAL = 0x0008;
	const int NGP_MF_LIGHTING = 0x0010;
	const int NGP_MTLFLAG_WIRE = 0x001;
	const int NGP_MTLFLAG_2SIDED = 0x002;
	const int NGP_MTLFLAG_ADDITIVE = 0x010;
	const int NGP_MTLFLAG_ADDITIVEDECAL = 0x100;

	struct SNGPSlot
	{
		int nIndex;
		string sName;			// CGF material name before '(' (CMatInfo::sMaterialName)
		string sMaterial;		// empty: the slot only takes the preview
		bool bHdOnly;			// [NGP] a part the preset leaves alone: its material only with ngp_wmtl_hd
		SNGPSlot() : nIndex(0), bHdOnly(false) {}
	};

	struct SNGPModel
	{
		string sFile;			// normalized: lower case, forward slashes
		bool bCharacter;
		int nLod;
		std::vector<SNGPSlot> slots;
	};

	struct SNGPMaterialDef
	{
		XmlNodeRef node;
		SShaderItem item;		// built on first use; holds one reference
		bool bBuilt;
		bool bHd;				// [NGP] built with a FileHD texture (ngp_wmtl_hd on)
		SNGPMaterialDef() : bBuilt(false), bHd(false) {}
	};
	typedef std::map<string, SNGPMaterialDef> NGPMaterialMap;	// key: lower-case name

	struct SNGPSlotState
	{
		SShaderItem original;
		SShaderItem applied;
		int nRefs;				// references the slot owns (and ours on applied)
		int nPass;
		bool bHd;				// [NGP] applied was built with HD textures (the probe's count)
	};
	typedef std::map<CMatInfo*, SNGPSlotState> NGPSlotStates;

	ICVar *g_pNGPOn = NULL;
	ICVar *g_pNGPPreview = NULL;
	ICVar *g_pNGPPreviewWeapon = NULL;
	ICVar *g_pNGPReload = NULL;
	ICVar *g_pNGPSync = NULL;
	ICVar *g_pNGPHd = NULL;		// [NGP] ngp_wmtl_hd

	std::vector<SNGPModel> g_vNGPModels;
	NGPMaterialMap g_mNGPShipped;
	NGPMaterialMap g_mNGPDev;
	std::vector<string> g_vNGPDevOrder;
	bool g_bNGPShippedLoaded = false;
	bool g_bNGPShippedHd = false;	// [NGP] ngp_wmtl_hd when the shipped file was read: its items use it
	bool g_bNGPDevLoaded = false;
	string g_sNGPLastPreview;
	std::map<string, IStatObj*> g_mNGPObjects;	// held for the session, never released
	NGPSlotStates g_mNGPStates;
	int g_nNGPPass = 0;
	int g_nNGPApplied = 0;
	DWORD g_dwNGPLastTick = 0;
	bool g_bNGPTicked = false;
	std::set<string> g_sNGPWarned;			// models already reported as skipped
	std::set<string> g_sNGPUnknownSurfaces;	// [NGP] physical materials with no script (asked once)
	std::map<string, std::vector<string> > g_mNGPPhysMaterials;	// [NGP] CGF file -> its physical materials

	//////////////////////////////////////////////////////////////////////
	string NGPLower(const char *psz)
	{
		string s = psz ? psz : "";
		for (size_t i = 0; i < s.size(); i++)
		{
			char c = s[i];
			if (c == '\\')
				c = '/';
			else if (c >= 'A' && c <= 'Z')
				c = (char)(c - 'A' + 'a');
			s[i] = c;
		}
		return s;
	}

	const char *NGPAttr(XmlNodeRef node, const char *pszKey)
	{
		const char *psz = node ? node->getAttr(pszKey) : NULL;
		return psz ? psz : "";
	}

	float NGPAttrFloat(XmlNodeRef node, const char *pszKey, float fDefault)
	{
		const char *psz = NGPAttr(node, pszKey);
		return *psz ? (float)atof(psz) : fDefault;
	}

	bool NGPAttrColor(XmlNodeRef node, const char *pszKey, CFColor &col)
	{
		float v[3];
		if (sscanf(NGPAttr(node, pszKey), "%f,%f,%f", &v[0], &v[1], &v[2]) != 3)
			return false;
		col = CFColor(v[0], v[1], v[2], 1.0f);
		return true;
	}

	void NGPAddRef(const SShaderItem &si, int nRefs = 1)
	{
		for (int i = 0; i < nRefs; i++)
		{
			if (si.m_pShader)
				si.m_pShader->AddRef();
			if (si.m_pShaderResources)
				si.m_pShaderResources->AddRef();
		}
	}

	void NGPRelease(const SShaderItem &si, int nRefs = 1)
	{
		for (int i = 0; i < nRefs; i++)
		{
			if (si.m_pShader)
				si.m_pShader->Release();
			if (si.m_pShaderResources)
				si.m_pShaderResources->Release();
		}
	}

	bool NGPSameItem(const SShaderItem &a, const SShaderItem &b)
	{
		return a.m_pShader == b.m_pShader && a.m_pShaderResources == b.m_pShaderResources;
	}

	const char *NGPShaderName(const SShaderItem &si)
	{
		return si.m_pShader ? si.m_pShader->GetName() : "(none)";
	}

	//////////////////////////////////////////////////////////////////////
	// One <Material> of the editor's library format, as CMatMan::LoadMaterial
	// and LoadMaterialShader read it. Sub-materials are not used here.
	// [NGP] With bHd a texture's FileHD (the HD weapon textures,
	// tools/weapon_materials.py) is taken instead of its File; bUsedHd tells
	// whether one was.
	SShaderItem NGPBuildItem(ISystem *pSystem, XmlNodeRef node, bool bHd, bool &bUsedHd)
	{
		bUsedHd = false;
		SShaderItem none;
		IRenderer *pRenderer = pSystem->GetIRenderer();
		if (!pRenderer || !node)
			return none;

		const char *pszShader = NGPAttr(node, "Shader");
		if (!*pszShader)
			pszShader = "NoDraw";
		int nMtlFlags = atoi(NGPAttr(node, "MtlFlags"));
		unsigned int nGenMask = (unsigned int)strtoul(NGPAttr(node, "GenMask"), NULL, 10);

		SInputShaderResources sr;
		SLightMaterial lm;
		NGPAttrColor(node, "Ambient", lm.Front.m_Ambient);
		NGPAttrColor(node, "Diffuse", lm.Front.m_Diffuse);
		NGPAttrColor(node, "Specular", lm.Front.m_Specular);
		NGPAttrColor(node, "Emissive", lm.Front.m_Emission);
		lm.Front.m_SpecShininess = NGPAttrFloat(node, "Shininess", lm.Front.m_SpecShininess);
		sr.m_Opacity = NGPAttrFloat(node, "Opacity", 1.0f);
		sr.m_AlphaRef = NGPAttrFloat(node, "AlphaTest", 0.0f);
		sr.m_LMaterial = (nMtlFlags & NGP_MF_LIGHTING) ? &lm : NULL;
		sr.m_ResFlags = 0;
		if (nMtlFlags & NGP_MF_WIRE)
			sr.m_ResFlags |= NGP_MTLFLAG_WIRE;
		if (nMtlFlags & NGP_MF_2SIDED)
			sr.m_ResFlags |= NGP_MTLFLAG_2SIDED;
		if (nMtlFlags & NGP_MF_ADDITIVE)
			sr.m_ResFlags |= NGP_MTLFLAG_ADDITIVE;
		if (nMtlFlags & NGP_MF_ADDITIVE_DECAL)
			sr.m_ResFlags |= NGP_MTLFLAG_ADDITIVEDECAL;

		static const struct { int nTexId; const char *pszMap; } s_maps[] =
		{
			{ EFTT_DIFFUSE, "Diffuse" }, { EFTT_GLOSS, "Specular" }, { EFTT_BUMP, "Bumpmap" },
			{ EFTT_NORMALMAP, "Normalmap" }, { EFTT_CUBEMAP, "Cubemap" }, { EFTT_DETAIL_OVERLAY, "Detail" },
			{ EFTT_OPACITY, "Opacity" }, { EFTT_DECAL_OVERLAY, "Decal" }, { EFTT_SUBSURFACE, "SubSurface" },
		};
		XmlNodeRef texRoot = node->findChild("Textures");
		for (int i = 0; (texRoot != 0) && i < texRoot->getChildCount(); i++)
		{
			XmlNodeRef tex = texRoot->getChild(i);
			const char *pszMap = NGPAttr(tex, "Map");
			int nTexId = -1;
			for (int m = 0; m < sizeof(s_maps) / sizeof(s_maps[0]); m++)
				if (stricmp(s_maps[m].pszMap, pszMap) == 0)
					nTexId = s_maps[m].nTexId;
			if (nTexId < 0)
				continue;
			SEfResTexture &t = sr.m_Textures[nTexId];
			const char *pszHd = NGPAttr(tex, "FileHD");
			if (bHd && *pszHd)
			{
				t.m_Name = pszHd;
				bUsedHd = true;
			}
			else
				t.m_Name = NGPAttr(tex, "File");
			if (*NGPAttr(tex, "Amount"))
				t.m_Amount = (byte)atoi(NGPAttr(tex, "Amount"));
			if (*NGPAttr(tex, "IsTileU"))
				t.m_bUTile = atoi(NGPAttr(tex, "IsTileU")) != 0;
			if (*NGPAttr(tex, "IsTileV"))
				t.m_bVTile = atoi(NGPAttr(tex, "IsTileV")) != 0;
			if (*NGPAttr(tex, "TexType"))	// the editor writes it when it differs from the shader's
				t.m_TU.m_eTexType = (ETexType)atoi(NGPAttr(tex, "TexType"));
			XmlNodeRef mod = tex->findChild("TexMod");
			if (mod)
			{
				if (*NGPAttr(mod, "TexType"))
					t.m_TU.m_eTexType = (ETexType)atoi(NGPAttr(mod, "TexType"));
				t.m_TexModificator.m_Tiling[0] = NGPAttrFloat(mod, "TileU", t.m_TexModificator.m_Tiling[0]);
				t.m_TexModificator.m_Tiling[1] = NGPAttrFloat(mod, "TileV", t.m_TexModificator.m_Tiling[1]);
				t.m_TexModificator.m_Offs[0] = NGPAttrFloat(mod, "OffsetU", t.m_TexModificator.m_Offs[0]);
				t.m_TexModificator.m_Offs[1] = NGPAttrFloat(mod, "OffsetV", t.m_TexModificator.m_Offs[1]);
			}
		}

		// Public parameters: the editor writes them lower case, as the
		// shaders match them (NGPSetupShockwave uses the same form).
		XmlNodeRef pub = node->findChild("PublicParams");
		for (int i = 0; (pub != 0) && i < pub->getNumAttributes(); i++)
		{
			const char *pszKey = NULL;
			const char *pszValue = NULL;
			if (!pub->getAttributeByIndex(i, &pszKey, &pszValue) || !pszKey || !pszValue)
				continue;
			SShaderParam p;
			memset(&p, 0, sizeof(p));
			strncpy(p.m_Name, NGPLower(pszKey).c_str(), sizeof(p.m_Name) - 1);
			p.m_Type = eType_FLOAT;
			p.m_Value.m_Float = (float)atof(pszValue);
			p.m_nMaterial = -1;
			sr.m_ShaderParams.AddElem(p);
		}

		return pRenderer->EF_LoadShaderItem("MaterialContainer", eSH_Misc, true, pszShader, 0, &sr, nGenMask);
	}

	//////////////////////////////////////////////////////////////////////
	void NGPReleaseMaterials(NGPMaterialMap &mtls)
	{
		for (NGPMaterialMap::iterator it = mtls.begin(); it != mtls.end(); ++it)
			if (it->second.bBuilt)
				NGPRelease(it->second.item);
		mtls.clear();
	}

	void NGPReadLibrary(XmlNodeRef lib, NGPMaterialMap &mtls, std::vector<string> *pOrder)
	{
		for (int i = 0; (lib != 0) && i < lib->getChildCount(); i++)
		{
			XmlNodeRef node = lib->getChild(i);
			if (!node->isTag("Material"))
				continue;
			const char *pszName = NGPAttr(node, "Name");
			if (!*pszName)
				continue;
			mtls[NGPLower(pszName)].node = node;
			if (pOrder)
				pOrder->push_back(pszName);
		}
	}

	XmlNodeRef NGPLoadXml(ISystem *pSystem, const char *pszFirst, const char *pszSecond, string &sLoaded)
	{
		XmlNodeRef root = pSystem->LoadXmlFile(pszFirst);
		sLoaded = pszFirst;
		if (!root && pszSecond)
		{
			root = pSystem->LoadXmlFile(pszSecond);
			sLoaded = pszSecond;
		}
		return root;
	}

	void NGPLoadShipped(ISystem *pSystem)
	{
		g_bNGPShippedLoaded = true;
		g_bNGPShippedHd = g_pNGPHd && g_pNGPHd->GetIVal() != 0;
		g_vNGPModels.clear();
		NGPReleaseMaterials(g_mNGPShipped);

		string sFile;
		XmlNodeRef root = NGPLoadXml(pSystem, NGP_WMTL_SHIPPED, NGP_WMTL_SHIPPED_MOD, sFile);
		if (!root)
		{
			pSystem->GetILog()->Log("\001[NGP] WMTL no %s: weapons keep their CGF materials", NGP_WMTL_SHIPPED);
			return;
		}
		XmlNodeRef models = root->findChild("Models");
		for (int i = 0; (models != 0) && i < models->getChildCount(); i++)
		{
			XmlNodeRef mnode = models->getChild(i);
			if (!mnode->isTag("Model"))
				continue;
			SNGPModel model;
			model.sFile = NGPLower(NGPAttr(mnode, "File"));
			model.bCharacter = stricmp(NGPAttr(mnode, "Type"), "Character") == 0;
			model.nLod = atoi(NGPAttr(mnode, "Lod"));
			for (int s = 0; s < mnode->getChildCount(); s++)
			{
				XmlNodeRef snode = mnode->getChild(s);
				if (!snode->isTag("Slot"))
					continue;
				SNGPSlot slot;
				slot.nIndex = atoi(NGPAttr(snode, "Index"));
				slot.sName = NGPAttr(snode, "Name");
				slot.sMaterial = NGPAttr(snode, "Material");
				slot.bHdOnly = atoi(NGPAttr(snode, "HdOnly")) != 0;
				model.slots.push_back(slot);
			}
			g_vNGPModels.push_back(model);
		}
		NGPReadLibrary(root->findChild("Library"), g_mNGPShipped, NULL);
		pSystem->GetILog()->Log("\001[NGP] WMTL %s: %d models, %d materials, preset '%s', HD textures %s",
			sFile.c_str(), (int)g_vNGPModels.size(), (int)g_mNGPShipped.size(), NGPAttr(root, "Preset"),
			g_bNGPShippedHd ? "on" : "off");
	}

	// The editor's working library. The copy in the game folder is the one
	// the editor saves; the mod's tracked copy is the fallback.
	void NGPLoadDev(ISystem *pSystem)
	{
		g_bNGPDevLoaded = true;
		NGPReleaseMaterials(g_mNGPDev);
		g_vNGPDevOrder.clear();

		char szCwd[MAX_PATH] = "";
		GetCurrentDirectory(sizeof(szCwd), szCwd);
		string sAbsolute = string(szCwd) + "\\Editor\\Materials\\NGP_Weapons.xml";
		string sFile;
		XmlNodeRef root = NGPLoadXml(pSystem, sAbsolute.c_str(), NGP_WMTL_DEV, sFile);
		if (!root)
		{
			pSystem->GetILog()->Log("\001[NGP] WMTL no %s: preview only finds materials the engine knows", NGP_WMTL_DEV);
			return;
		}
		NGPReadLibrary(root, g_mNGPDev, &g_vNGPDevOrder);
		pSystem->GetILog()->Log("\001[NGP] WMTL %s: %d preview materials", sFile.c_str(), (int)g_vNGPDevOrder.size());
	}

	//////////////////////////////////////////////////////////////////////
	// The item of material sName: the 3D engine's NGP_Weapons.<name> first
	// (editor library, live edits), then the XML file. [NGP] *pHd: the item
	// was built with HD textures (shipped file read with ngp_wmtl_hd on).
	bool NGPResolve(ISystem *pSystem, const string &sName, bool bDev, SShaderItem &out, bool *pHd = NULL)
	{
		if (pHd)
			*pHd = false;
		if (sName.empty())
			return false;
		I3DEngine *p3DEngine = pSystem->GetI3DEngine();
		if (p3DEngine)
		{
			string sFull = string(NGP_WMTL_LIBRARY) + "." + sName;
			IMatInfo *pMtl = p3DEngine->FindMaterial(sFull.c_str());
			// MIF_INVALID: the editor is between two shader loads, or one failed.
			if (pMtl && !(pMtl->GetFlags() & MIF_INVALID) && pMtl->GetShaderItem().m_pShader)
			{
				out = pMtl->GetShaderItem();
				return true;
			}
		}
		NGPMaterialMap &mtls = bDev ? g_mNGPDev : g_mNGPShipped;
		NGPMaterialMap::iterator it = mtls.find(NGPLower(sName.c_str()));
		if (it == mtls.end())
			return false;
		if (!it->second.bBuilt)
		{
			it->second.bBuilt = true;
			it->second.item = NGPBuildItem(pSystem, it->second.node, !bDev && g_bNGPShippedHd, it->second.bHd);
			if (!it->second.item.m_pShader)
				pSystem->GetILog()->LogError("[NGP] WMTL material %s: shader %s did not load", sName.c_str(),
					NGPAttr(it->second.node, "Shader"));
		}
		out = it->second.item;
		if (pHd)
			*pHd = it->second.bHd;
		return out.m_pShader != NULL;
	}

	// ngp_wmtl_preview as a material name: a number picks that material of
	// the editor library file (1-based, file order).
	string NGPPreviewName()
	{
		const char *psz = g_pNGPPreview->GetString();
		if (!psz || !*psz)
			return "";
		bool bNumber = true;
		for (const char *p = psz; *p; p++)
			if (*p < '0' || *p > '9')
				bNumber = false;
		if (!bNumber)
			return psz;
		int n = atoi(psz);
		if (n >= 1 && n <= (int)g_vNGPDevOrder.size())
			return g_vNGPDevOrder[n - 1];
		return "";
	}

	bool NGPIsPreviewModel(const SNGPModel &model)
	{
		string sFolder = string("/weapons/") + NGPLower(g_pNGPPreviewWeapon->GetString()) + "/";
		return strstr(model.sFile.c_str(), sFolder.c_str()) != NULL;
	}

	//////////////////////////////////////////////////////////////////////
	// Puts want (or, with bWant false, the original) on one slot that owns
	// nRefs references to its item (see the file comment). True when the
	// slot's item changed.
	bool NGPApplySlot(ISystem *pSystem, CMatInfo *pSlot, bool bWant, const SShaderItem &want, bool bHd,
		const SNGPModel &model, int nIndex, int nRefs)
	{
		SShaderItem cur = pSlot->shaderItem;
		NGPSlotStates::iterator it = g_mNGPStates.find(pSlot);
		bool bOurs = it != g_mNGPStates.end() && NGPSameItem(cur, it->second.applied);

		if (bOurs)
		{
			it->second.nPass = g_nNGPPass;
			if (!bWant)
			{
				pSlot->shaderItem = it->second.original;
				NGPRelease(it->second.applied, it->second.nRefs);
				g_mNGPStates.erase(it);
				pSystem->GetILog()->Log("\001[NGP] WMTL %s slot %d back to %s", model.sFile.c_str(), nIndex,
					NGPShaderName(pSlot->shaderItem));
				return true;
			}
			g_nNGPApplied++;
			if (NGPSameItem(want, it->second.applied))
				return false;
			NGPAddRef(want, it->second.nRefs);
			pSlot->shaderItem = want;
			NGPRelease(it->second.applied, it->second.nRefs);
			it->second.applied = want;
			it->second.bHd = bHd;
			pSystem->GetILog()->Log("\001[NGP] WMTL %s slot %d now %s", model.sFile.c_str(), nIndex, NGPShaderName(want));
			return true;
		}

		// The slot holds the model's own item (first time, or the model was
		// created again at the address of an old one).
		if (it != g_mNGPStates.end())
			g_mNGPStates.erase(it);
		if (!bWant)
			return false;
		SNGPSlotState st;
		st.original = cur;
		st.applied = want;
		st.nRefs = nRefs;
		st.nPass = g_nNGPPass;
		st.bHd = bHd;
		NGPAddRef(want, nRefs);
		pSlot->shaderItem = want;
		g_mNGPStates[pSlot] = st;
		g_nNGPApplied++;
		pSystem->GetILog()->Log("\001[NGP] WMTL %s slot %d: %s -> %s", model.sFile.c_str(), nIndex,
			NGPShaderName(cur), NGPShaderName(want));
		return true;
	}

	bool NGPWanted(ISystem *pSystem, const SNGPModel &model, const SNGPSlot &slot, bool bOn,
		bool bPreview, const SShaderItem &preview, SShaderItem &want, bool &bHd)
	{
		bHd = false;
		if (!bOn)
			return false;
		// [NGP] A part the preset leaves alone (alpha-tested, lens) takes its
		// HD copy only with the HD textures, and never the preview: it keeps
		// its CGF material otherwise, as before the HD textures.
		if (slot.bHdOnly)
			return g_bNGPShippedHd && NGPResolve(pSystem, slot.sMaterial, false, want, &bHd);
		if (bPreview && NGPIsPreviewModel(model))
		{
			want = preview;
			return true;
		}
		return NGPResolve(pSystem, slot.sMaterial, false, want, &bHd);
	}

	// Once per model file: why its slots were left alone.
	void NGPWarnModel(ISystem *pSystem, const SNGPModel &model, const char *pszWhy, int nValue)
	{
		if (g_sNGPWarned.find(model.sFile) != g_sNGPWarned.end())
			return;
		g_sNGPWarned.insert(model.sFile);
		pSystem->GetILog()->LogError("[NGP] WMTL %s skipped: %s %d", model.sFile.c_str(), pszWhy, nValue);
	}

	// A leaf buffer's material list, checked against the SDK layout.
	bool NGPCheckList(ISystem *pSystem, list2<CMatInfo> *pMats, const SNGPModel &model)
	{
		if (!pMats)
			return false;
		int n = pMats->Count();
		if (n > 0 && n <= NGP_WMTL_MAX_SLOTS)
			return true;
		NGPWarnModel(pSystem, model, "material slots (leaf buffer layout?):", n);
		return false;
	}

	// The CGF loader stores the material name before '(' in the slot
	// (CIndexedMesh__LoadMaterial): a different name means the slot index or
	// the CMatInfo layout is off, and the slot is not written.
	bool NGPSlotMatches(ISystem *pSystem, CMatInfo *pSlot, const SNGPSlot &slot, const SNGPModel &model)
	{
		if (!pSlot->sMaterialName[0] || slot.sName.empty() || stricmp(pSlot->sMaterialName, slot.sName.c_str()) == 0)
			return true;
		NGPWarnModel(pSystem, model, "slot name differs from the file at index", slot.nIndex);
		return false;
	}

	// The slot of a character's leaf buffer that `slot` names, or NULL (out
	// of range, not drawn, or another material: see NGPSlotMatches).
	CMatInfo *NGPCharacterSlot(ISystem *pSystem, list2<CMatInfo> *pMats, const SNGPSlot &slot, const SNGPModel &model)
	{
		if (slot.nIndex < 0 || slot.nIndex >= pMats->Count())
			return NULL;
		CMatInfo *pSlot = &(*pMats)[slot.nIndex];
		if (!pSlot->pRE || !pSlot->shaderItem.m_pShader || !NGPSlotMatches(pSystem, pSlot, slot, model))
			return NULL;
		return pSlot;
	}

	// The slot of a static object's leaf buffer that `slot` names, or NULL.
	CMatInfo *NGPObjectSlot(ISystem *pSystem, list2<CMatInfo> &mats, const SNGPSlot &slot, const SNGPModel &model)
	{
		for (int i = 0; i < mats.Count(); i++)
		{
			CMatInfo *pSlot = &mats[i];
			if (pSlot->m_nCGFMaterialID != slot.nIndex || !pSlot->shaderItem.m_pShader)
				continue;
			return NGPSlotMatches(pSystem, pSlot, slot, model) ? pSlot : NULL;
		}
		return NULL;
	}

	// True when a slot's item changed.
	bool NGPApplyCharacter(ISystem *pSystem, ICryCharInstance *pChar, const SNGPModel &model, bool bOn,
		bool bPreview, const SShaderItem &preview)
	{
		list2<CMatInfo> *pMats = (list2<CMatInfo> *)pChar->getLeafBufferMaterials();
		if (!NGPCheckList(pSystem, pMats, model))
			return false;
		bool bChanged = false;
		for (size_t s = 0; s < model.slots.size(); s++)
		{
			const SNGPSlot &slot = model.slots[s];
			CMatInfo *pSlot = NGPCharacterSlot(pSystem, pMats, slot, model);
			if (!pSlot)
				continue;
			SShaderItem want;
			bool bHd = false;
			bool bWant = NGPWanted(pSystem, model, slot, bOn, bPreview, preview, want, bHd);
			if (NGPApplySlot(pSystem, pSlot, bWant, want, bHd, model, slot.nIndex, NGP_WMTL_CHARACTER_SLOT_REFS))
				bChanged = true;
		}
		return bChanged;
	}

	void NGPApplyObject(ISystem *pSystem, IStatObj *pObj, const SNGPModel &model, bool bOn,
		bool bPreview, const SShaderItem &preview)
	{
		CLeafBuffer *pLB = pObj->GetLeafBuffer();
		if (!pLB || !NGPCheckList(pSystem, pLB->m_pMats, model))
			return;
		list2<CMatInfo> &mats = *pLB->m_pMats;
		for (size_t s = 0; s < model.slots.size(); s++)
		{
			const SNGPSlot &slot = model.slots[s];
			CMatInfo *pSlot = NGPObjectSlot(pSystem, mats, slot, model);
			if (!pSlot)
				continue;
			SShaderItem want;
			bool bHd = false;
			bool bWant = NGPWanted(pSystem, model, slot, bOn, bPreview, preview, want, bHd);
			NGPApplySlot(pSystem, pSlot, bWant, want, bHd, model, slot.nIndex, NGP_WMTL_OBJECT_SLOT_REFS);
		}
	}

	const SNGPModel *NGPFindModel(const string &sFile, bool bCharacter, int nLod)
	{
		for (size_t i = 0; i < g_vNGPModels.size(); i++)
		{
			const SNGPModel &m = g_vNGPModels[i];
			if (m.bCharacter == bCharacter && m.nLod == nLod && m.sFile == sFile)
				return &m;
		}
		return NULL;
	}

	// A world model needs its object only when a slot of it (or of its
	// LODs) has a material, or it is the preview weapon.
	bool NGPModelUsed(const SNGPModel &model, bool bPreview)
	{
		if (bPreview && NGPIsPreviewModel(model))
			return true;
		string sStem = model.sFile.substr(0, model.sFile.size() >= 4 ? model.sFile.size() - 4 : 0);
		for (size_t i = 0; i < g_vNGPModels.size(); i++)
		{
			const SNGPModel &m = g_vNGPModels[i];
			if (m.bCharacter || (m.sFile != model.sFile && m.sFile.find(sStem + "_lod") != 0))
				continue;
			for (size_t s = 0; s < m.slots.size(); s++)
				if (!m.slots[s].sMaterial.empty())
					return true;
		}
		return false;
	}

	// The shared world-model object: the one weapon classes and pickups get
	// from I3DEngine::MakeObject with the default flags. Held for the session
	// by the user MakeObject registers here, never released: CObjManager::
	// ReleaseObject deletes an object when its last user lets it go (unless
	// the CGF resources are locked, as during a level load), so a level load
	// that releases the weapon classes' and the pickups' references keeps it
	// alive for our one. NULL while this pass's budget of new loads is spent.
	IStatObj *NGPHeldObject(ISystem *pSystem, const SNGPModel &model, int &nBudget)
	{
		std::map<string, IStatObj*>::iterator it = g_mNGPObjects.find(model.sFile);
		if (it != g_mNGPObjects.end())
			return it->second;
		if (nBudget <= 0)
			return NULL;
		nBudget--;
		IStatObj *pObj = pSystem->GetI3DEngine()->MakeObject(model.sFile.c_str());
		if (pObj && pObj->IsDefaultObject())
			pObj = NULL;
		g_mNGPObjects[model.sFile] = pObj;
		return pObj;
	}

	// Little-endian int at nAt, or -1 outside the data.
	int NGPCgfInt(const std::vector<unsigned char> &data, int nAt)
	{
		if (nAt < 0 || nAt + 4 > (int)data.size())
			return -1;
		return (int)(data[nAt] | (data[nAt + 1] << 8) | (data[nAt + 2] << 16) | ((unsigned int)data[nAt + 3] << 24));
	}

	// [NGP] The physical materials of a CGF file, read once: the part after
	// '/' of every material chunk's name ("s_m4hull(NoDraw)/mat_metal_plate_nd"),
	// cut like CMatInfo::sScriptMaterial (MakMatInfoFromMAT_ENTITY). These are
	// the names CStatObj::Physicalize registers when it loads the file, the
	// nodraw collision hull among them. Empty when the file cannot be read
	// or is not a version 0x0744 geometry file.
	const std::vector<string> &NGPPhysMaterials(ISystem *pSystem, const string &sFile)
	{
		std::map<string, std::vector<string> >::iterator it = g_mNGPPhysMaterials.find(sFile);
		if (it != g_mNGPPhysMaterials.end())
			return it->second;
		std::vector<string> &names = g_mNGPPhysMaterials[sFile];
		ICryPak *pPak = pSystem->GetIPak();
		FILE *f = pPak ? pPak->FOpen(sFile.c_str(), "rb") : NULL;
		if (!f)
			return names;
		std::vector<unsigned char> data;
		pPak->FSeek(f, 0, SEEK_END);
		long nSize = pPak->FTell(f);
		pPak->FSeek(f, 0, SEEK_SET);
		if (nSize > NGP_CGF_HEADER_SIZE && nSize < NGP_CGF_MAX_BYTES)
		{
			data.resize(nSize);
			if (pPak->FRead(&data[0], nSize, 1, f) != 1)
				data.clear();
		}
		pPak->FClose(f);
		if (data.empty() || memcmp(&data[0], "CryTek", 6) != 0 || NGPCgfInt(data, 12) != NGP_CGF_VERSION)
		{
			pSystem->GetILog()->LogWarning("[NGP] WMTL %s: no version 0x%x geometry file, its physical materials are not kept",
				sFile.c_str(), NGP_CGF_VERSION);
			return names;
		}
		int nTable = NGPCgfInt(data, 16);
		int nChunks = NGPCgfInt(data, nTable);
		for (int i = 0; i < nChunks && i < NGP_CGF_MAX_CHUNKS; i++)
		{
			int nEntry = nTable + 4 + i * NGP_CGF_CHUNK_ENTRY;
			if (nEntry + NGP_CGF_CHUNK_ENTRY > (int)data.size())
				break;
			if ((unsigned int)NGPCgfInt(data, nEntry) != NGP_CGF_CHUNK_MTL)
				continue;
			int nName = NGPCgfInt(data, nEntry + 8) + NGP_CGF_CHUNK_ENTRY;
			if (nName < NGP_CGF_HEADER_SIZE || nName + NGP_CGF_MTL_NAME > (int)data.size())
				continue;
			char szName[NGP_CGF_MTL_NAME + 1];
			memcpy(szName, &data[nName], NGP_CGF_MTL_NAME);
			szName[NGP_CGF_MTL_NAME] = 0;
			const char *pszSlash = strchr(szName, '/');
			if (!pszSlash || !pszSlash[1])
				continue;
			size_t nLen = strlen(pszSlash + 1);
			size_t nMax = sizeof(((CMatInfo*)0)->sScriptMaterial) - 1;	// the loader's strncpy cut
			string sPhys(pszSlash + 1, nLen < nMax ? nLen : nMax);
			if (std::find(names.begin(), names.end(), sPhys) == names.end())
				names.push_back(sPhys);
		}
		return names;
	}

	// [NGP] Registers the physical materials of a held object's file with the
	// game's surface manager when a level load made it forget them (see the
	// file comment): a map lookup when one is registered, the material's
	// script otherwise. A name without a script is asked for once.
	void NGPKeepSurfaces(ISystem *pSystem, CWeaponSystemEx *pWeapons, const string &sFile)
	{
		CXGame *pGame = pWeapons ? pWeapons->GetGame() : NULL;
		if (!pGame)
			return;
		const std::vector<string> &names = NGPPhysMaterials(pSystem, sFile);
		CXSurfaceMgr &surfaces = pGame->m_XSurfaceMgr;
		int nDefault = surfaces.GetSurfaceIDByMaterialName("mat_default");
		for (size_t i = 0; i < names.size(); i++)
		{
			const char *pszName = names[i].c_str();
			if (g_sNGPUnknownSurfaces.find(names[i]) != g_sNGPUnknownSurfaces.end())
				continue;
			bool bMissing = surfaces.GetMaterialByName(pszName) == NULL;
			int nId = surfaces.GetSurfaceIDByMaterialName(pszName);
			if (nId == nDefault && stricmp(pszName, "mat_default") != 0)
				g_sNGPUnknownSurfaces.insert(names[i]);
			else if (bMissing && surfaces.GetMaterialByName(pszName))
				pSystem->GetILog()->Log("\001[NGP] WMTL surface %s (%d) registered again for %s", pszName, nId, sFile.c_str());
		}
	}

	bool NGPLevelRunning(CWeaponSystemEx *pWeapons)
	{
		for (unsigned int i = 0; pWeapons && i < pWeapons->GetNumWeaponClasses(); i++)
		{
			CWeaponClass *pWC = pWeapons->GetWeaponClass(i);
			if (pWC && pWC->IsLoaded())
				return true;
		}
		return false;
	}

	bool NGPSyncOn()
	{
		return g_pNGPSync && g_pNGPSync->GetIVal() != 0;
	}

	// [NGP] The player's shader effects (BasicPlayer.ProcessPlayerEffects:
	// SetShader / SetSecondShader on the player entity, which put CryVision,
	// the mutated arms' TemplNull, ... on the first-person weapon) keep a
	// template index per slot made for the slot's shader of that moment (see
	// the file comment). After the item of a slot of the weapon in the
	// player's hands changed, they are applied again: ProcessPlayerEffects
	// does so when entity.iLastWeaponID differs from the weapon id (its
	// weapon-switch path: SetShader("", 4) and SetSecondShader("", 4), then
	// the effect, every index made anew). BasicPlayer.lua is loaded by the
	// engine from the game's pak; the mod cannot replace it, so the field
	// stays as it is.
	void NGPReapplyPlayerEffects(ISystem *pSystem, CWeaponSystemEx *pWeapons, ICryCharInstance *pChar)
	{
		CXGame *pGame = pWeapons ? pWeapons->GetGame() : NULL;
		IEntity *pPlayer = pGame ? pGame->GetMyPlayer() : NULL;
		IEntityCharacter *pChars = pPlayer ? pPlayer->GetCharInterface() : NULL;
		if (!pChars || pChars->GetCharacter(NGP_WMTL_PLAYER_WEAPON_SLOT) != pChar || !pPlayer->GetScriptObject())
			return;
		pPlayer->GetScriptObject()->SetValue("iLastWeaponID", -1);
		pSystem->GetILog()->Log("\001[NGP] WMTL the player's shader effects applied again (weapon in hand changed material)");
	}

	// A world model and its loaded LODs: the held object takes the wanted
	// items; with bLevel its physical materials are asked for (NGPKeepSurfaces).
	void NGPApplyWorldModel(ISystem *pSystem, CWeaponSystemEx *pWeapons, const SNGPModel &model, bool bOn,
		bool bPreview, const SShaderItem &preview, int &nBudget, bool bLevel)
	{
		IStatObj *pObj = NGPHeldObject(pSystem, model, nBudget);
		if (!pObj)
			return;
		if (bLevel)
			NGPKeepSurfaces(pSystem, pWeapons, model.sFile);
		NGPApplyObject(pSystem, pObj, model, bOn, bPreview, preview);
		string sStem = model.sFile.substr(0, model.sFile.size() - 4);
		for (int nLod = 1; nLod <= NGP_WMTL_MAX_LOD; nLod++)
		{
			IStatObj *pLod = pObj->GetLodObject(nLod);
			if (!pLod)
				break;
			char szLod[16];
			sprintf(szLod, "_lod%d.cgf", nLod);
			if (bLevel)
				NGPKeepSurfaces(pSystem, pWeapons, sStem + szLod);
			const SNGPModel *pLodModel = NGPFindModel(sStem + szLod, false, nLod);
			if (pLodModel)
				NGPApplyObject(pSystem, pLod, *pLodModel, bOn, bPreview, preview);
		}
	}

	// One pass over the models of g_vNGPModels: every listed slot gets its
	// wanted item, or its original when bOn is false.
	void NGPPass(ISystem *pSystem, CWeaponSystemEx *pWeapons, bool bOn, bool bPreview, const SShaderItem &preview)
	{
		g_nNGPPass++;
		g_nNGPApplied = 0;

		// First-person models: the weapon classes' characters.
		for (unsigned int i = 0; pWeapons && i < pWeapons->GetNumWeaponClasses(); i++)
		{
			CWeaponClass *pWC = pWeapons->GetWeaponClass(i);
			if (!pWC || !pWC->IsLoaded() || !pWC->GetCharacter())
				continue;
			const SNGPModel *pModel = NGPFindModel(NGPLower(pWC->GetNGPCharacterFile()), true, 0);
			if (pModel && NGPApplyCharacter(pSystem, pWC->GetCharacter(), *pModel, bOn, bPreview, preview) && NGPSyncOn())
				NGPReapplyPlayerEffects(pSystem, pWeapons, pWC->GetCharacter());
		}

		// World models and their LODs: taken once a level runs (weapon
		// classes loaded), a few per pass.
		bool bLevel = NGPLevelRunning(pWeapons);
		int nBudget = (bOn && bLevel) ? NGP_WMTL_NEW_OBJECTS_PER_PASS : 0;
		for (size_t m = 0; m < g_vNGPModels.size(); m++)
		{
			const SNGPModel &model = g_vNGPModels[m];
			if (model.bCharacter || model.nLod != 0)
				continue;
			if (g_mNGPObjects.find(model.sFile) == g_mNGPObjects.end() && !NGPModelUsed(model, bPreview))
				continue;
			NGPApplyWorldModel(pSystem, pWeapons, model, bOn, bPreview, preview, nBudget, bLevel);
		}

		// Slots not seen this pass belong to models that are gone (a weapon
		// class reloaded): forget them without touching their memory. The
		// engine released the item on the slot (ours) with the model; the
		// original's reference stays with us (one reference per such slot).
		for (NGPSlotStates::iterator it = g_mNGPStates.begin(); it != g_mNGPStates.end(); )
		{
			if (it->second.nPass != g_nNGPPass)
				g_mNGPStates.erase(it++);
			else
				++it;
		}
	}

	bool NGPReady(ISystem *pSystem)
	{
		if (!g_pNGPOn || !g_pNGPPreview || !g_pNGPPreviewWeapon || !g_pNGPReload)
			return false;
		return pSystem && pSystem->GetI3DEngine() && pSystem->GetIRenderer();
	}

	// What the slots want now: presets on (bOn), the preview item. Reads the
	// files when they are not loaded yet.
	void NGPWantedState(ISystem *pSystem, bool &bOn, bool &bPreview, SShaderItem &preview)
	{
		if (!g_bNGPShippedLoaded)
			NGPLoadShipped(pSystem);
		const char *pszPreview = g_pNGPPreview->GetString();
		if (pszPreview && *pszPreview && !g_bNGPDevLoaded)
			NGPLoadDev(pSystem);
		bOn = g_pNGPOn->GetIVal() != 0;
		string sPreview = NGPPreviewName();
		bPreview = bOn && !sPreview.empty() && NGPResolve(pSystem, sPreview, true, preview);
	}

	// [NGP] The probe (Game:NGPWeaponMaterialProbe): does the slot carry the
	// model's own CGF item? The CGF loader names a slot's shader after the
	// material (a container per material name, "s_m4", or "s_m4_1" when
	// that name is taken with another template, CShader::mfShaderItemForName),
	// the items built here are "materialcontainer_<n>".
	bool NGPIsCgfShader(const char *pszShader, const char *pszSlot)
	{
		size_t n = strlen(pszSlot);
		if (!n || strnicmp(pszShader, pszSlot, n) != 0)
			return false;
		const char *p = pszShader + n;
		if (!*p)
			return true;
		if (*p++ != '_' || !*p)
			return false;
		for (; *p; p++)
			if (*p < '0' || *p > '9')
				return false;
		return true;
	}

	// Whether template pszTemplate is registered with the shader: at some
	// index of its template table (SShader::mfGetTemplate gives the
	// preferred template or the shader itself for an empty index). A
	// registration stays for the session: it tells that an effect was set
	// while a slot had this shader, not which slot's index points at it.
	bool NGPHasTemplate(IShader *pShader, const char *pszTemplate)
	{
		if (!pShader || !pszTemplate || !*pszTemplate)
			return false;
		for (int t = 0; t < NGP_WMTL_MAX_TEMPLATES; t++)
		{
			IShader *pTempl = pShader->GetTemplate(t);
			if (!pTempl)
				continue;
			// CShader::mfAddTemplate names a copy made for the container's
			// alpha test / blend / vertex colours "<container>#<template>".
			const char *pszName = pTempl->GetName();
			const char *pszHash = strchr(pszName, '#');
			if (stricmp(pszHash ? pszHash + 1 : pszName, pszTemplate) == 0)
				return true;
		}
		return false;
	}

	void NGPProbeSlot(CMatInfo *pSlot, const SNGPSlot &slot, const char *pszTemplate, SNGPWeaponMaterialProbe &out)
	{
		const SShaderItem &cur = pSlot->shaderItem;
		if (out.nSlots == 0)
		{
			strncpy(out.szShader, NGPShaderName(cur), sizeof(out.szShader) - 1);
			out.szShader[sizeof(out.szShader) - 1] = 0;
		}
		out.nSlots++;
		NGPSlotStates::const_iterator it = g_mNGPStates.find(pSlot);
		if (it != g_mNGPStates.end() && NGPSameItem(cur, it->second.applied))
		{
			out.nOurs++;
			if (it->second.bHd)
				out.nHd++;
		}
		if (cur.m_pShader && NGPIsCgfShader(cur.m_pShader->GetName(), slot.sName.c_str()))
			out.nCgf++;
		if (NGPHasTemplate(cur.m_pShader, pszTemplate))
			out.nTempl++;
	}
}

//////////////////////////////////////////////////////////////////////
SNGPWeaponMaterialProbe::SNGPWeaponMaterialProbe()
{
	nSlots = nOurs = nCgf = nTempl = nHd = 0;
	szShader[0] = 0;
}

//////////////////////////////////////////////////////////////////////
void NGP_WeaponMaterialsOnClassModels(ISystem *pSystem, CWeaponSystemEx *pWeapons, CWeaponClass *pWC)
{
	if (!NGPSyncOn() || !pWC || !NGPReady(pSystem))
		return;
	CXGame *pGame = pWeapons ? pWeapons->GetGame() : NULL;
	if (!pGame || pGame->m_bDedicatedServer)
		return;		// as the tick (CXGame::Update): nothing draws there
	bool bOn = false;
	bool bPreview = false;
	SShaderItem preview;
	NGPWantedState(pSystem, bOn, bPreview, preview);
	if (!bOn)
		return;		// a new model's own items are the ones it should wear
	int nApplied = g_nNGPApplied;	// the count stays the last pass's (Game:NGPWeaponMaterialSlots)
	ICryCharInstance *pChar = pWC->GetCharacter();
	const SNGPModel *pModel = pChar ? NGPFindModel(NGPLower(pWC->GetNGPCharacterFile()), true, 0) : NULL;
	if (pModel)
		NGPApplyCharacter(pSystem, pChar, *pModel, bOn, bPreview, preview);
	// The class's world model is the shared object the runtime holds (same
	// file, same MakeObject flags); held now when a preset covers it.
	pModel = *pWC->GetNGPObjectFile() ? NGPFindModel(NGPLower(pWC->GetNGPObjectFile()), false, 0) : NULL;
	if (pModel && (g_mNGPObjects.find(pModel->sFile) != g_mNGPObjects.end() || NGPModelUsed(*pModel, bPreview)))
	{
		int nBudget = 1;
		NGPApplyWorldModel(pSystem, pWeapons, *pModel, bOn, bPreview, preview, nBudget, false);
	}
	g_nNGPApplied = nApplied;
}

//////////////////////////////////////////////////////////////////////
bool NGP_WeaponMaterialsProbeClass(ISystem *pSystem, CWeaponSystemEx *pWeapons, const char *pszClass,
	const char *pszTemplate, SNGPWeaponMaterialProbe &out)
{
	CWeaponClass *pWC = (pWeapons && pszClass) ? pWeapons->GetWeaponClassByName(pszClass) : NULL;
	ICryCharInstance *pChar = (pWC && pWC->IsLoaded()) ? pWC->GetCharacter() : NULL;
	if (!pChar)
		return false;
	const SNGPModel *pModel = NGPFindModel(NGPLower(pWC->GetNGPCharacterFile()), true, 0);
	list2<CMatInfo> *pMats = (list2<CMatInfo> *)pChar->getLeafBufferMaterials();
	if (!pModel || !NGPCheckList(pSystem, pMats, *pModel))
		return true;
	for (size_t s = 0; s < pModel->slots.size(); s++)
	{
		CMatInfo *pSlot = NGPCharacterSlot(pSystem, pMats, pModel->slots[s], *pModel);
		if (pSlot)
			NGPProbeSlot(pSlot, pModel->slots[s], pszTemplate, out);
	}
	return true;
}

//////////////////////////////////////////////////////////////////////
bool NGP_WeaponMaterialsProbeObject(ISystem *pSystem, const char *pszFile, const char *pszTemplate,
	SNGPWeaponMaterialProbe &out)
{
	string sFile = NGPLower(pszFile);
	std::map<string, IStatObj*>::iterator it = g_mNGPObjects.find(sFile);
	IStatObj *pObject = it != g_mNGPObjects.end() ? it->second : NULL;
	const SNGPModel *pModel = NGPFindModel(sFile, false, 0);
	if (!pObject || !pModel)
		return false;
	CLeafBuffer *pLB = pObject->GetLeafBuffer();
	if (!pLB || !NGPCheckList(pSystem, pLB->m_pMats, *pModel))
		return true;
	for (size_t s = 0; s < pModel->slots.size(); s++)
	{
		CMatInfo *pSlot = NGPObjectSlot(pSystem, *pLB->m_pMats, pModel->slots[s], *pModel);
		if (pSlot)
			NGPProbeSlot(pSlot, pModel->slots[s], pszTemplate, out);
	}
	return true;
}

//////////////////////////////////////////////////////////////////////
void NGP_WeaponMaterialsInit(ISystem *pSystem)
{
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	if (!pConsole)
		return;
	g_pNGPOn = pConsole->CreateVariable("ngp_wmtl", "1", 0,
		"Weapon material presets (Materials/WeaponMaterials.xml): 1 on, 0 = CGF materials");
	g_pNGPPreview = pConsole->CreateVariable("ngp_wmtl_preview", "", 0,
		"Material of the NGP_Weapons editor library (name or 1-based number) shown on the preview weapon");
	g_pNGPPreviewWeapon = pConsole->CreateVariable("ngp_wmtl_preview_weapon", "M4", 0,
		"Folder under Objects/Weapons of the weapon ngp_wmtl_preview applies to");
	g_pNGPReload = pConsole->CreateVariable("ngp_wmtl_reload", "0", 0,
		"1 = read the weapon material files again");
	g_pNGPSync = pConsole->CreateVariable("ngp_wmtl_sync", "1", 0,
		"1 = a weapon class's new models get their materials when they are made, and the player's shader "
		"effects are applied again when the weapon in hand changes material; 0 = only the next pass (autotest control)");
	// [NGP] §95 the HD weapon textures. A string default: Lua writes it
	// (setglobal), and an int CVar would keep its value apart from the
	// string Lua sets (§35).
	g_pNGPHd = pConsole->CreateVariable("ngp_wmtl_hd", "1", 0,
		"1 = HD weapon textures (FileHD of Materials/WeaponMaterials.xml), 0 = the game's textures (Options > Graphics)");
}

//////////////////////////////////////////////////////////////////////
void NGP_WeaponMaterialsTick(ISystem *pSystem, CWeaponSystemEx *pWeapons)
{
	if (!NGPReady(pSystem))
		return;
	DWORD dwNow = GetTickCount();
	bool bReload = g_pNGPReload->GetIVal() != 0;
	// [NGP] The HD textures switched: the items are built with the texture
	// set of the moment the file was read, so read it again (every slot back
	// to its original first, as for ngp_wmtl_reload).
	bool bHdNow = g_pNGPHd && g_pNGPHd->GetIVal() != 0;
	if (g_bNGPShippedLoaded && bHdNow != g_bNGPShippedHd)
	{
		pSystem->GetILog()->Log("\001[NGP] WMTL HD weapon textures %s", bHdNow ? "on" : "off");
		bReload = true;
	}
	const char *pszPreview = g_pNGPPreview->GetString();
	string sPreviewCVar = pszPreview ? pszPreview : "";
	bool bPreviewChanged = sPreviewCVar != g_sNGPLastPreview;
	if (!bReload && !bPreviewChanged && g_bNGPTicked && dwNow - g_dwNGPLastTick < NGP_WMTL_TICK_MS)
		return;
	g_dwNGPLastTick = dwNow;
	g_bNGPTicked = true;

	if (bReload)
	{
		g_pNGPReload->Set(0);
		// Every slot of the old lists back to its original first: a slot the
		// new file no longer lists would keep the override otherwise.
		if (g_bNGPShippedLoaded)
			NGPPass(pSystem, pWeapons, false, false, SShaderItem());
		g_bNGPShippedLoaded = false;
		g_bNGPDevLoaded = false;
	}
	if (bPreviewChanged)
	{
		g_sNGPLastPreview = sPreviewCVar;
		g_bNGPDevLoaded = false;		// pick up a library the editor saved since
	}
	bool bOn = false;
	bool bPreview = false;
	SShaderItem preview;
	NGPWantedState(pSystem, bOn, bPreview, preview);
	if (bPreviewChanged && !sPreviewCVar.empty())
	{
		string sPreview = NGPPreviewName();
		if (bPreview)
			pSystem->GetILog()->Log("\001[NGP] WMTL preview %s (%s) on Objects/Weapons/%s", sPreview.c_str(),
				NGPShaderName(preview), g_pNGPPreviewWeapon->GetString());
		else
			pSystem->GetILog()->LogWarning("[NGP] WMTL preview '%s': no such material", sPreviewCVar.c_str());
	}

	NGPPass(pSystem, pWeapons, bOn, bPreview, preview);
}

//////////////////////////////////////////////////////////////////////
int NGP_WeaponMaterialsAppliedSlots()
{
	return g_nNGPApplied;
}

//////////////////////////////////////////////////////////////////////
void NGP_WeaponMaterialsShutdown()
{
	// The XML nodes go back to CrySystem while it is still there. The built
	// shader items and the held objects stay: the renderer and the 3D
	// engine free everything after the game.
	g_mNGPShipped.clear();
	g_mNGPDev.clear();
	g_vNGPModels.clear();
	g_mNGPStates.clear();
}
