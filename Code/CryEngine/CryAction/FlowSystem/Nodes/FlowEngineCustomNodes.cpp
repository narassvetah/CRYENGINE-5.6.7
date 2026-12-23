// Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.

// Custom nodes relating to general engine features for this game.

#include "StdAfx.h"

#include <CryFlowGraph/IFlowBaseNode.h>
#include <CrySandbox/IEditorGame.h>
#include <CryString/CryPath.h>
#include <CrySystem/File/ICryPak.h>
#include <ILevelSystem.h>

#define LAYERSWITCHNODE_UICONFIG_NAME "LayerSet"
#define LAYERSWITCHNODE_UICONFIG      "enum_global_def:" LAYERSWITCHNODE_UICONFIG_NAME
#define LAYERSWITCHNODE_SEP           CRY_NATIVE_PATH_SEPSTR
#define LAYERSWITCHNODE_ROOT_FOLDER   "libs" LAYERSWITCHNODE_SEP "LayerSets" // Designers would have preferred this to be next to each level, but it wouldn't be automatically be picked up by the pak system in that case

class CLayerSetSwitchNode
	: public CFlowBaseNode<eNCT_Singleton>
	, ILevelSystemListener
	, IEntityLayerSetUpdateListener
{
	enum INPUTS
	{
		eIP_Set = 0,
		eIP_LayerSetName,
		eIP_LayerSetScopeName,
		eIP_Serialize,
	};

	enum OUTPUTS
	{
		eOP_Done = 0,
		eOP_Failed,
	};

	typedef std::vector<string>        TStringNames;
	typedef std::vector<const char*>   TSzNames;
	typedef CryStackStringT<char, 256> TPathString;

public:
	CLayerSetSwitchNode(SActivationInfo* pActInfo)
		: m_bRegistered(false)
	{
		TryRegister();
	}

	virtual ~CLayerSetSwitchNode()
	{
		if (gEnv->IsEditor() && m_bRegistered)
		{
			if (CCryAction* pCryAction = CCryAction::GetCryAction())
			{
				ILevelSystem* pLevelSystem = pCryAction->GetILevelSystem();
				pLevelSystem->RemoveListener(this);
			}
		}
	}

private:
	virtual void GetMemoryUsage(ICrySizer * s) const override
	{
		s->Add(*this);
	}

	virtual void GetConfiguration(SFlowNodeConfig &config) override
	{
		static const SInputPortConfig in_config[] = {
			InputPortConfig_Void   ("Set",                   _HELP("Apply the selected configuration.")),
			InputPortConfig<string>("LayerSetName",      "", _HELP("LayerSet that defines which layers will be unhidden."), nullptr, _UICONFIG(LAYERSWITCHNODE_UICONFIG)),
			InputPortConfig<string>("LayerSetScopeName", "", _HELP("LayerSet scope definition (to limit the number of layers that will hidden). Leave empty for affecting all layers."), nullptr, _UICONFIG(LAYERSWITCHNODE_UICONFIG)),
			InputPortConfig<bool>  ("Serialize",      false, _HELP("Enables objects in this layer being saved/loaded.")),
			{0}
		};
		static const SOutputPortConfig out_config[] = {
			OutputPortConfig_AnyType("Done",   _HELP("Triggered when the layer switching has been done.")),
			OutputPortConfig_AnyType("Failed", _HELP("Triggered when something went wrong (couldn't find the specified layer set ?).")),
			{0}
		};
		config.sDescription = _HELP( "This node lets you easily switch to a different set of layers instead of having to manually maintain each one individually." );
		config.pInputPorts = in_config;
		config.pOutputPorts = out_config;
		config.SetCategory(EFLN_APPROVED);
	}

	void UpdateOutput(SActivationInfo* pActInfo, const bool bSuccess)
	{
		if (bSuccess)
		{
			ActivateOutput(pActInfo, eOP_Done, true);
		}
		else
		{
			ActivateOutput(pActInfo, eOP_Failed, true);
		}
	}

	virtual void ProcessEvent(EFlowEvent event, SActivationInfo* pActInfo) override
	{
		switch (event)
		{
		case eFE_Initialize:
			{
				if (!m_bRegistered)
				{
					TryRegister();
				}
			}
			break;
		case eFE_Activate:
			{
				if (IsPortActive(pActInfo, eIP_Set))
				{
					CRY_PROFILE_FUNCTION(PROFILE_GAME);

					bool bSuccess = false;
					const string& layerSetName = GetPortString(pActInfo, eIP_LayerSetName);
					if (!layerSetName.empty())
					{
						const bool bIsSerialized = GetPortBool(pActInfo, eIP_Serialize);

						TStringNames    layerSetStringNamesCache;
						TSzNames        layerSetSzNamesCache;
						const TSzNames* pLayerSetSzNames = nullptr;

						TStringNames    layerSetScopeStringNamesCache;
						TSzNames        layerSetScopeSzNamesCache;
						const TSzNames* pLayerSetScopeSzNames = nullptr;

						if(GetLayerSet(layerSetStringNamesCache, layerSetSzNamesCache, layerSetName, pLayerSetSzNames))
						{
							const string& layerSetScopeName = GetPortString(pActInfo, eIP_LayerSetScopeName);
							if (!layerSetName.empty() && GetLayerSet(layerSetScopeStringNamesCache, layerSetScopeSzNamesCache, layerSetScopeName, pLayerSetScopeSzNames))
							{
								gEnv->pEntitySystem->EnableScopedLayerSet(pLayerSetSzNames->data(), pLayerSetSzNames->size(), pLayerSetScopeSzNames->data(), pLayerSetScopeSzNames->size(), bIsSerialized, this);
							}
							else
							{
								gEnv->pEntitySystem->EnableLayerSet(pLayerSetSzNames->data(), pLayerSetSzNames->size(), bIsSerialized, this);
							}
						}
					}
					else
					{
						GameWarning("!layerSetName.empty() : Trying to select an invalid layer set (empty name).");
					}
					UpdateOutput(pActInfo, bSuccess);
				}
			}
		}
	}

	bool GetLayerSet(TStringNames& stringNamesCache, TSzNames& szNamesCache, const string& layerSetName, const TSzNames*& pResultSzNames)
	{
		bool hasSucceeded = false;
		if (!layerSetName.empty())
		{
			TLayerSetNameToContent::const_iterator cacheIt = m_layerSetCache.find(layerSetName);
			if (cacheIt != m_layerSetCache.end())
			{
				const SCacheEntry& cacheEntry = cacheIt->second;
				pResultSzNames = &cacheEntry.szNames;
				hasSucceeded = true;
			}
			else
			{
				if (!gEnv->IsEditor())
				{
					GameWarning("[LayerSetSwitchNode] layer set %s wasn't found in the cache. Trying to parse the XML at runtime !", layerSetName.c_str());
				}

				if (ParseXml(stringNamesCache, layerSetName))
				{
					if (!stringNamesCache.empty())
					{
						UpdateSzNamesFromStringNames(szNamesCache, stringNamesCache);
						pResultSzNames = &szNamesCache;
						hasSucceeded = true;
					}
					else
					{
						GameWarning("!layerStringNames.empty() : Selected layer \"%s\" set definition was read properly but seems to contain no visible layer. Are you sure this file is still valid ?", layerSetName.c_str());
					}
				}
				else
				{
					GameWarning("ParseXml(layerSetName) : Failed to read the selected layer set definition \"%s\". Are you sure this file still exists ?", layerSetName.c_str());
				}
			}
		}
		return hasSucceeded;
	}

	// ILevelSystemListener
	virtual void OnLoadingComplete(ILevelInfo* pLevel) override { m_currentLevelName = pLevel->GetName(); RefreshLayerSetsUIEnum(); Preload(); };
	// ~ILevelSystemListener

	// IEntityLayerSetUpdateListener
	virtual void LayerEnablingEvent(const char* szLayerName, bool bEnabled, bool bSerialized) override
	{
		if (bEnabled && gEnv->pAISystem)
		{
			gEnv->pAISystem->LayerEnabled(szLayerName, bEnabled, bSerialized);
		}
	}
	// ~IEntityLayerSetUpdateListener


	void TryRegister()
	{
		if (CCryAction* pCryAction = CCryAction::GetCryAction())
		{
			ILevelSystem* pLevelSystem = pCryAction->GetILevelSystem();
			pLevelSystem->AddListener(this);
			if (ILevelInfo* pCurrentLevelInfo = pLevelSystem->GetCurrentLevel())
			{
				m_currentLevelName = pCurrentLevelInfo->GetName();
			}

			m_bRegistered = true;
		}
	}

	bool ParseXml(TStringNames& outStringNames, const string& layerSetName) const
	{
		bool bSuccess = false;
		outStringNames.clear();

		TPathString fileName;
		MakeLayerSetPathFromLayerSetName(fileName, layerSetName);

		//We'll need to rethink how to cache these files. Maybe we could store them in this singleton FG node directly ?
		//CGameCache& gameCache = g_pGame->GetGameCache();
		//XmlNodeRef xmlRoot = gameCache.LoadXml(fileName.c_str());

		XmlNodeRef xmlRoot = gEnv->pSystem->LoadXmlFromFile(fileName.c_str());
		if (xmlRoot)
		{
			const int childCount = xmlRoot->getChildCount();
			for (int i = 0; i < childCount; ++i)
			{
				XmlNodeRef childNode = xmlRoot->getChild(i);
				bool bVisible = false;
				if(childNode->getAttr("Visible", bVisible) && bVisible)
				{
					const char* const szName = childNode->getAttr("Name");
					if (szName && *szName)
					{
						outStringNames.push_back(szName);
					}
				}
			}
			bSuccess = true;
		}
		else
		{
			GameWarning(string().Format("Failed to load the selected XML (\"%s\"). Does the file still exist ? Has it been tampered with since last export ?", fileName.c_str()).c_str());
		}

		return bSuccess;
	}

	static void UpdateSzNamesFromStringNames(TSzNames& outSzNames, const TStringNames& stringNames)
	{
		outSzNames.clear();
		outSzNames.reserve(stringNames.size());
		for (const string& layerName : stringNames)
		{
			outSzNames.push_back(layerName.c_str());
		}
	}

	static void FindAllFilesInFolder(TStringNames& outNames, const char* szFolderName)
	{
		TPathString search = szFolderName;
		search += LAYERSWITCHNODE_SEP "*.lvp";

		ICryPak *pPak = gEnv->pCryPak;

		_finddata_t fd;
		intptr_t handle = pPak->FindFirst(search.c_str(), &fd);

		if (handle > -1)
		{
			do
			{
				if (!strcmp(fd.name, ".") || !strcmp(fd.name, ".."))
					continue;

				if (fd.attrib & _A_SUBDIR)
					continue;

				outNames.push_back(fd.name);

			} while (pPak->FindNext(handle, &fd) >= 0);
		}
	}

	void RefreshLayerSetsUIEnum() const
	{
		if (CCryAction* pCryAction = CCryAction::GetCryAction())
		{
			if (gEnv->IsEditor() && !m_currentLevelName.empty())
			{
				if (IGameToEditorInterface* pGameToEditor = pCryAction->GetIGameToEditor())
				{
					TPathString folderName;
					GetLayerSetFolder(folderName);

					TStringNames fileNames;
					fileNames.reserve(16);
					fileNames.push_back("");
					FindAllFilesInFolder(fileNames, folderName.c_str());

					// remove extensions
					for(string& fileName : fileNames)
					{
						fileName = PathUtil::GetFileName(fileName);
					}

					TSzNames fileSzNames;
					UpdateSzNamesFromStringNames(fileSzNames, fileNames);

					pGameToEditor->SetUIEnums(LAYERSWITCHNODE_UICONFIG_NAME, &fileSzNames[0], static_cast<int>(fileSzNames.size()));
				}
			}
		}
	}

	/* Somehow, we'll need to find a way to listen to these sort of events later on. Still, this node is usable without them.
	void OnEditorReloadScripts(const SEditorReloadScriptsEvent& evt) const
	{
		RefreshLayerSetsUIEnum();
	}

	void OnGameCachePreloadEvent(const SGameCachePreloadEvent& evt)
	{
	}
	*/

	void Preload()
	{
		if (!gEnv->IsEditor())
		{
			m_layerSetCache.clear();

			TPathString folderName;
			GetLayerSetFolder(folderName);

			TStringNames fileNames;
			fileNames.reserve(16);
			FindAllFilesInFolder(fileNames, folderName.c_str());

			for(const string& fileName : fileNames)
			{
				const string& fileNameNoExtension = PathUtil::RemoveExtension(fileName);
				SCacheEntry& cacheEntry = m_layerSetCache[fileNameNoExtension];
				ParseXml(cacheEntry.stringNames, fileNameNoExtension);
				UpdateSzNamesFromStringNames(cacheEntry.szNames, cacheEntry.stringNames);
			}
		}
	}

	void GetLayerSetFolder(TPathString& out) const
	{
		out.Format("%s" LAYERSWITCHNODE_SEP "%s", LAYERSWITCHNODE_ROOT_FOLDER, m_currentLevelName.c_str());
	}

	void MakeLayerSetPathFromLayerSetName(TPathString& out, const string& layerSetName) const
	{
		TPathString layerSetFolder;
		GetLayerSetFolder(layerSetFolder);
		out.Format("%s" LAYERSWITCHNODE_SEP "%s.lvp", layerSetFolder.c_str(), layerSetName.c_str());
	}

	struct SCacheEntry
	{
		TStringNames stringNames;
		TSzNames     szNames;
	};

	typedef std::map<string, SCacheEntry> TLayerSetNameToContent;

	TLayerSetNameToContent m_layerSetCache;
	TPathString            m_currentLevelName;
	bool                   m_bRegistered;
};


#undef LAYERSWITCHNODE_ROOT_FOLDER
#undef LAYERSWITCHNODE_SEP
#undef LAYERSWITCHNODE_UICONFIG
#undef LAYERSWITCHNODE_UICONFIG_NAME

REGISTER_FLOW_NODE("Engine:LayerSetSwitch", CLayerSetSwitchNode);

// Rain drops on the camera lens.
// Drives the LensRain post effect (engine renderer + technique LensRain in PostEffectsGame.cfx).
// Every setting has an input and an output with the same name, so gameplay can read what is applied.
class CFlowNode_LensRaindrops : public CFlowBaseNode<eNCT_Instanced>
{
public:
	CFlowNode_LensRaindrops(SActivationInfo* pActInfo) : m_bEnabled(false) {}

	enum EInputPorts
	{
		eIP_Enable = 0,
		eIP_Disable,
		eIP_Amount,     // first setting, the settings go in the order of Setting() below
		eIP_DropSize,
		eIP_Blur,
		eIP_Density,
		eIP_DripRate,
		eIP_HangTime,
		eIP_DryTime,
		eIP_Refraction,
		eIP_Highlight,
		eIP_Chroma,
		eIP_Light,
		eIP_Distortion,
		eIP_BgBlur,
		eIP_SizeVar,
		eIP_Glass,
		eIP_CenterClear,
	};

	enum EOutputPorts
	{
		eOP_OnEnabled = 0,
		eOP_OnDisabled,
		eOP_IsEnabled,
		eOP_Amount,     // first setting, same order as the inputs
		eOP_DropSize,
		eOP_Blur,
		eOP_Density,
		eOP_DripRate,
		eOP_HangTime,
		eOP_DryTime,
		eOP_Refraction,
		eOP_Highlight,
		eOP_Chroma,
		eOP_Light,
		eOP_Distortion,
		eOP_BgBlur,
		eOP_SizeVar,
		eOP_Glass,
		eOP_CenterClear,
	};

	virtual IFlowNodePtr Clone(SActivationInfo* pActInfo) override
	{
		return new CFlowNode_LensRaindrops(pActInfo);
	}

	virtual void GetConfiguration(SFlowNodeConfig& config) override
	{
		// shows in Editor.log / Game.log which version of the node is really loaded
		static bool bLogged = false;
		if (!bLogged)
		{
			bLogged = true;
			CryLogAlways("[LensRaindrops] node version 10 loaded: 16 settings (DripRate, HangTime, DryTime, CenterClear)");
		}

		static const SInputPortConfig inputs[] = {
			InputPortConfig_Void("Enable", _HELP("Enable rain drops on the lens")),
			InputPortConfig_Void("Disable", _HELP("Disable rain drops")),
			InputPortConfig<float>("Amount", 1.0f, _HELP("Overall opacity of all drops (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("DropSize", 1.0f, _HELP("Size of the drops (0.5..2)"), nullptr, _UICONFIG("v_min=0.5,v_max=2")),
			InputPortConfig<float>("Blur", 0.7f, _HELP("How blurred the picture inside the drops is (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("Density", 0.5f, _HELP("Most drops on the glass at once (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("DripRate", 1.0f, _HELP("How fast new drops fall on the screen, drops per second (0..5)"), nullptr, _UICONFIG("v_min=0,v_max=5")),
			InputPortConfig<float>("HangTime", 20.0f, _HELP("How long a drop stays on the glass before it starts to dry, seconds (0..120)"), nullptr, _UICONFIG("v_min=0,v_max=120")),
			InputPortConfig<float>("DryTime", 12.0f, _HELP("How long a drop takes to dry up, seconds (0.5..60)"), nullptr, _UICONFIG("v_min=0.5,v_max=60")),
			InputPortConfig<float>("Refraction", 1.0f, _HELP("How strongly the drops bend the picture inside them (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("Highlight", 0.6f, _HELP("Brightness of the soft light edge of the drops (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("Chroma", 0.6f, _HELP("Soft color fringe on the drops (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("Light", 0.6f, _HELP("Brightness of the drops, a little lighter and milky (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("Distortion", 0.6f, _HELP("How irregular the shape of the drops is (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("BgBlur", 0.0f, _HELP("Blur of the whole picture, 0 = only the drops (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("SizeVar", 1.0f, _HELP("Difference in size between the drops (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("Glass", 0.5f, _HELP("Softness of the drop edge, more = softer (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("CenterClear", 0.0f, _HELP("Size of the clear zone in the middle of the screen where no drops appear, 0 = off (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			{0}
		};

		static const SOutputPortConfig outputs[] = {
			OutputPortConfig_AnyType("OnEnabled",  _HELP("Triggered when the effect is switched on")),
			OutputPortConfig_AnyType("OnDisabled", _HELP("Triggered when the effect is switched off")),
			OutputPortConfig<bool>("IsEnabled",    _HELP("true while the effect is on")),
			OutputPortConfig<float>("Amount", _HELP("Applied value")),
			OutputPortConfig<float>("DropSize", _HELP("Applied value")),
			OutputPortConfig<float>("Blur", _HELP("Applied value")),
			OutputPortConfig<float>("Density", _HELP("Applied value")),
			OutputPortConfig<float>("DripRate", _HELP("Applied value")),
			OutputPortConfig<float>("HangTime", _HELP("Applied value")),
			OutputPortConfig<float>("DryTime", _HELP("Applied value")),
			OutputPortConfig<float>("Refraction", _HELP("Applied value")),
			OutputPortConfig<float>("Highlight", _HELP("Applied value")),
			OutputPortConfig<float>("Chroma", _HELP("Applied value")),
			OutputPortConfig<float>("Light", _HELP("Applied value")),
			OutputPortConfig<float>("Distortion", _HELP("Applied value")),
			OutputPortConfig<float>("BgBlur", _HELP("Applied value")),
			OutputPortConfig<float>("SizeVar", _HELP("Applied value")),
			OutputPortConfig<float>("Glass", _HELP("Applied value")),
			OutputPortConfig<float>("CenterClear", _HELP("Applied value")),
			{0}
		};

		config.pInputPorts = inputs;
		config.pOutputPorts = outputs;
		config.nFlags |= EFLN_TARGET_ENTITY; // "Choose Entity" in the node
		config.sDescription = _HELP("Soft rain drops on camera lens (image effect)");
		config.SetCategory(EFLN_APPROVED);
	}

	virtual void ProcessEvent(EFlowEvent event, SActivationInfo* pActInfo) override
	{
		if (event == eFE_Initialize)
		{
			m_bEnabled = false;
			SetParam("LensRain_Amount", 0.0f, true);
		}
		else if (event == eFE_Activate)
		{
			if (IsPortActive(pActInfo, eIP_Disable))
			{
				m_bEnabled = false;
				SetParam("LensRain_Amount", 0.0f, false); // smooth fade out
				ActivateOutput(pActInfo, eOP_IsEnabled, false);
				ActivateOutput(pActInfo, eOP_OnDisabled, true);
				return;
			}

			const bool bSwitchedOn = IsPortActive(pActInfo, eIP_Enable);
			if (bSwitchedOn)
			{
				m_bEnabled = true;
			}

			// settings can be changed on the fly while the effect is enabled
			if (m_bEnabled)
			{
				for (int i = 0; i < SETTINGS_COUNT; ++i)
				{
					const float value = clamp_tpl(GetPortFloat(pActInfo, eIP_Amount + i), Setting(i).minValue, Setting(i).maxValue);
					SetParam(Setting(i).szParam, value, i != 0); // Amount fades smoothly, the rest is set at once
					ActivateOutput(pActInfo, eOP_Amount + i, value);
				}

				if (bSwitchedOn)
				{
					ActivateOutput(pActInfo, eOP_IsEnabled, true);
					ActivateOutput(pActInfo, eOP_OnEnabled, true);
				}
			}
		}
	}

	virtual void GetMemoryUsage(ICrySizer* s) const override
	{
		s->Add(*this);
	}

private:
	struct SSetting
	{
		const char* szParam;
		float       minValue;
		float       maxValue;
	};

	// same order as the input ports starting from eIP_Amount
	enum { SETTINGS_COUNT = 16 };

	static const SSetting& Setting(int i)
	{
		static const SSetting settings[SETTINGS_COUNT] = {
				{ "LensRain_Amount", 0.0f, 1.0f },
				{ "LensRain_Size", 0.5f, 2.0f },
				{ "LensRain_Blur", 0.0f, 1.0f },
				{ "LensRain_Density", 0.0f, 1.0f },
				{ "LensRain_DripRate", 0.0f, 5.0f },
				{ "LensRain_HangTime", 0.0f, 120.0f },
				{ "LensRain_DryTime", 0.5f, 60.0f },
				{ "LensRain_Refraction", 0.0f, 2.0f },
				{ "LensRain_Highlight", 0.0f, 2.0f },
				{ "LensRain_Chroma", 0.0f, 2.0f },
				{ "LensRain_Light", 0.0f, 2.0f },
				{ "LensRain_Distortion", 0.0f, 2.0f },
				{ "LensRain_BgBlur", 0.0f, 1.0f },
				{ "LensRain_SizeVar", 0.0f, 2.0f },
				{ "LensRain_Glass", 0.0f, 1.0f },
				{ "LensRain_CenterClear", 0.0f, 1.0f },
		};
		return settings[i];
	}

	static void SetParam(const char* szName, float value, bool bForce)
	{
		gEnv->p3DEngine->SetPostEffectParam(szName, value, bForce);
	}

	bool m_bEnabled;
};

REGISTER_FLOW_NODE("Image:LensRaindrops", CFlowNode_LensRaindrops);

// Blood on the screen after a hit.
// Drives the BloodHit post effect (engine renderer + technique BloodHit in PostEffectsGame.cfx).
// Every setting has an input and an output with the same name, so gameplay can read what is applied.
class CFlowNode_BloodHit : public CFlowBaseNode<eNCT_Instanced>
{
public:
	CFlowNode_BloodHit(SActivationInfo* pActInfo) : m_bEnabled(false) {}

	enum EInputPorts
	{
		eIP_Enable = 0,
		eIP_Disable,
		eIP_BloodLevel,     // first setting, the settings go in the order of Setting() below
		eIP_BWLevel,
		eIP_Contrast,
		eIP_Distortion,
		eIP_EyeDarkening,
	};

	enum EOutputPorts
	{
		eOP_OnEnabled = 0,
		eOP_OnDisabled,
		eOP_IsEnabled,
		eOP_BloodLevel,     // first setting, same order as the inputs
		eOP_BWLevel,
		eOP_Contrast,
		eOP_Distortion,
		eOP_EyeDarkening,
	};

	virtual IFlowNodePtr Clone(SActivationInfo* pActInfo) override
	{
		return new CFlowNode_BloodHit(pActInfo);
	}

	virtual void GetConfiguration(SFlowNodeConfig& config) override
	{
		// shows in Editor.log / Game.log which version of the node is really loaded
		static bool bLogged = false;
		if (!bLogged)
		{
			bLogged = true;
			CryLogAlways("[BloodHit] node version 1 loaded: 5 settings (BloodLevel, BWLevel, Contrast, Distortion, EyeDarkening)");
		}

		static const SInputPortConfig inputs[] = {
			InputPortConfig_Void("Enable", _HELP("Hit: new blood on the screen (every Enable makes a new pattern)")),
			InputPortConfig_Void("Disable", _HELP("Blood fades away smoothly")),
			InputPortConfig<float>("BloodLevel", 0.6f, _HELP("How much blood is on the screen (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("BWLevel", 0.5f, _HELP("Black and white level of the picture, the blood stays red (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			InputPortConfig<float>("Contrast", 1.2f, _HELP("Contrast of the picture, 1 = no change (0.5..2)"), nullptr, _UICONFIG("v_min=0.5,v_max=2")),
			InputPortConfig<float>("Distortion", 0.6f, _HELP("Wave distortion of the picture (0..2)"), nullptr, _UICONFIG("v_min=0,v_max=2")),
			InputPortConfig<float>("EyeDarkening", 0.5f, _HELP("Darkening in the eyes, closes in from the screen edges (0..1)"), nullptr, _UICONFIG("v_min=0,v_max=1")),
			{0}
		};

		static const SOutputPortConfig outputs[] = {
			OutputPortConfig_AnyType("OnEnabled",  _HELP("Triggered when the effect is switched on")),
			OutputPortConfig_AnyType("OnDisabled", _HELP("Triggered when the effect is switched off")),
			OutputPortConfig<bool>("IsEnabled",    _HELP("true while the effect is on")),
			OutputPortConfig<float>("BloodLevel", _HELP("Applied value")),
			OutputPortConfig<float>("BWLevel", _HELP("Applied value")),
			OutputPortConfig<float>("Contrast", _HELP("Applied value")),
			OutputPortConfig<float>("Distortion", _HELP("Applied value")),
			OutputPortConfig<float>("EyeDarkening", _HELP("Applied value")),
			{0}
		};

		config.pInputPorts = inputs;
		config.pOutputPorts = outputs;
		config.nFlags |= EFLN_TARGET_ENTITY; // "Choose Entity" in the node
		config.sDescription = _HELP("Blood on the screen after a hit (image effect)");
		config.SetCategory(EFLN_APPROVED);
	}

	virtual void ProcessEvent(EFlowEvent event, SActivationInfo* pActInfo) override
	{
		if (event == eFE_Initialize)
		{
			m_bEnabled = false;
			SetParam("BloodHit_Amount", 0.0f, true);
		}
		else if (event == eFE_Activate)
		{
			if (IsPortActive(pActInfo, eIP_Disable))
			{
				m_bEnabled = false;
				SetParam("BloodHit_Amount", 0.0f, false); // smooth fade out
				ActivateOutput(pActInfo, eOP_IsEnabled, false);
				ActivateOutput(pActInfo, eOP_OnDisabled, true);
				return;
			}

			const bool bSwitchedOn = IsPortActive(pActInfo, eIP_Enable);
			if (bSwitchedOn)
			{
				m_bEnabled = true;
				// new hit: new pattern of the blood, the renderer restarts the run of the drips
				SetParam("BloodHit_Seed", cry_random(0.0f, 1.0f), true);
				SetParam("BloodHit_Amount", 1.0f, true);
			}

			// settings can be changed on the fly while the effect is enabled
			if (m_bEnabled)
			{
				for (int i = 0; i < SETTINGS_COUNT; ++i)
				{
					const float value = clamp_tpl(GetPortFloat(pActInfo, eIP_BloodLevel + i), Setting(i).minValue, Setting(i).maxValue);
					SetParam(Setting(i).szParam, value, true);
					ActivateOutput(pActInfo, eOP_BloodLevel + i, value);
				}

				if (bSwitchedOn)
				{
					ActivateOutput(pActInfo, eOP_IsEnabled, true);
					ActivateOutput(pActInfo, eOP_OnEnabled, true);
				}
			}
		}
	}

	virtual void GetMemoryUsage(ICrySizer* s) const override
	{
		s->Add(*this);
	}

private:
	struct SSetting
	{
		const char* szParam;
		float       minValue;
		float       maxValue;
	};

	// same order as the input ports starting from eIP_BloodLevel
	enum { SETTINGS_COUNT = 5 };

	static const SSetting& Setting(int i)
	{
		static const SSetting settings[SETTINGS_COUNT] = {
				{ "BloodHit_Blood", 0.0f, 1.0f },
				{ "BloodHit_BW", 0.0f, 1.0f },
				{ "BloodHit_Contrast", 0.5f, 2.0f },
				{ "BloodHit_Distortion", 0.0f, 2.0f },
				{ "BloodHit_EyeDark", 0.0f, 1.0f },
		};
		return settings[i];
	}

	static void SetParam(const char* szName, float value, bool bForce)
	{
		gEnv->p3DEngine->SetPostEffectParam(szName, value, bForce);
	}

	bool m_bEnabled;
};

REGISTER_FLOW_NODE("Image:BloodHit", CFlowNode_BloodHit);
