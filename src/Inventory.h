#pragma once

#include "Outfit.h"

// Reads and changes what the player wears. Main thread only.
namespace wardrobe::inventory
{
	enum class Readiness
	{
		kReady,
		kNoPlayer,
		kPowerArmor
	};

	enum class EquipMode
	{
		kNormal,    // as the Pip-Boy does it
		kImmediate  // skips the game's own queue, and with it the visible change
	};

	enum class ModelRefresh
	{
		kReset,   // rebuild the body, as F4SE's Actor.QueueUpdate does
		kUpdate,  // flag the model and skin as out of date
	};

	[[nodiscard]] Readiness GetReadiness();
	[[nodiscard]] std::vector<Owned> Snapshot();

	void PutOn(const Item& a_item, EquipMode a_mode, bool a_playSound);
	void TakeOff(const Item& a_item, EquipMode a_mode, bool a_playSound);

	// Whether the character's body shows what the inventory says is worn. The game tracks the two
	// separately. a_putOn lists the form IDs just put on.
	[[nodiscard]] bool ModelMatches(std::span<const Owned> a_owned, std::span<const std::uint32_t> a_putOn);
	void RefreshModel(ModelRefresh a_how);
}
