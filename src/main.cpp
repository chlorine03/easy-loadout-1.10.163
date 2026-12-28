#include "Page.h"
#include "Wardrobe.h"

namespace
{
	void OnMessage(F4SE::MessagingInterface::Message* a_message)
	{
		if (a_message->type == F4SE::MessagingInterface::kPostPostLoad)
			wardrobe::page::Register();
	}
}

// F4SE 0.6.23 (Fallout 4 1.10.163) asks this before loading a plugin. Newer F4SE reads F4SEPlugin_Version instead.
F4SE_PLUGIN_QUERY(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
	if (!a_f4se || !a_info || a_f4se->IsEditor() || a_f4se->RuntimeVersion() < REL::Version(F4SE::RUNTIME_1_10_163))
		return false;
	const auto* data = F4SE::PluginVersionData::GetSingleton();
	if (!data)
		return false;
	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = data->GetPluginName().data();
	a_info->version = data->GetPluginVersion().pack();
	return true;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	wardrobe::Wardrobe::Get().RegisterSerialization();
	return F4SE::GetMessagingInterface()->RegisterListener(OnMessage);
}
