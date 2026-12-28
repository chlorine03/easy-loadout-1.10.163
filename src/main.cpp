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

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	wardrobe::Wardrobe::Get().RegisterSerialization();
	return F4SE::GetMessagingInterface()->RegisterListener(OnMessage);
}
