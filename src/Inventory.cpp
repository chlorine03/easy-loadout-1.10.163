#include "Inventory.h"

namespace wardrobe::inventory
{
	namespace
	{
		using Stack = RE::BGSInventoryItem::Stack;

		constexpr std::uint32_t kNonPlayable = 1u << 2;
		constexpr std::uint32_t kPipboySlot = 1u << std::to_underlying(RE::BIPED_OBJECT::kPipboy);

		// The Pip-Boy and hidden effect pieces are armour records, but not clothes.
		[[nodiscard]] bool IsClothing(const RE::TESObjectARMO& a_armor)
		{
			return (a_armor.GetFormFlags() & kNonPlayable) == 0 &&
			       a_armor.bipedModelData.bipedObjectSlots != kPipboySlot;
		}

		[[nodiscard]] std::vector<std::uint32_t> ReadMods(const Stack& a_stack)
		{
			std::vector<std::uint32_t> mods;
			const auto* extra = a_stack.extra ? a_stack.extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
			if (!extra)
				return mods;
			for (const auto& entry : extra->GetIndexData()) {
				if (!entry.disabled)
					mods.push_back(entry.objectID);
			}
			std::ranges::sort(mods);
			return mods;
		}

		[[nodiscard]] Owned Describe(const RE::BGSInventoryItem& a_entry, const RE::TESObjectARMO& a_armor, const Stack& a_stack, std::uint32_t a_stackID)
		{
			const char* name = a_entry.GetDisplayFullName(a_stackID);
			if (!name || !*name)
				name = a_armor.GetFullName();
			return {
				.item = {
					.formID = a_armor.GetFormID(),
					.mods = ReadMods(a_stack),
					.name = name ? name : "" },
				.stackID = a_stackID,
				.worn = a_stack.IsEquipped(),
				.locked = a_stack.flags.any(Stack::Flag::kEquipStateLocked)
			};
		}

		// Calls a_visit(entry, owned) under the inventory's read lock until it returns false.
		template <class Visit>
		void ForEachClothing(Visit&& a_visit)
		{
			const auto* player = RE::PlayerCharacter::GetSingleton();
			auto* list = player ? player->inventoryList : nullptr;
			if (!list)
				return;
			const RE::BSAutoReadLock lock{ list->rwLock };
			for (const auto& entry : list->data) {
				const auto* armor = entry.object ? entry.object->As<RE::TESObjectARMO>() : nullptr;
				if (!armor || !IsClothing(*armor))
					continue;
				std::uint32_t stackID = 0;
				for (const auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID) {
					if (!a_visit(entry, Describe(entry, *armor, *stack, stackID)))
						return;
				}
			}
		}

		struct Target
		{
			RE::BGSObjectInstance object;
			std::uint32_t stackID;
		};

		// Stack numbers shift whenever something is equipped, so look the piece up afresh.
		[[nodiscard]] std::optional<Target> Locate(const Item& a_item, bool a_worn)
		{
			std::optional<Target> target;
			ForEachClothing([&](const RE::BGSInventoryItem& a_entry, const Owned& a_owned) {
				if (a_owned.worn != a_worn || a_owned.item != a_item)
					return true;
				target.emplace(RE::BGSObjectInstance{ a_entry.object, a_entry.GetInstanceData(a_owned.stackID) }, a_owned.stackID);
				return false;
			});
			if (!target)
				REX::WARN("{} ({:08X}) is no longer {}", a_item.name, a_item.formID, a_worn ? "worn" : "carried");
			return target;
		}
	}

	Readiness GetReadiness()
	{
		const auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->inventoryList || !player->Is3DLoaded() || player->GetLifeState() != RE::ACTOR_LIFE_STATE::kAlive)
			return Readiness::kNoPlayer;
		return RE::PowerArmor::ActorInPowerArmor(*player) ? Readiness::kPowerArmor : Readiness::kReady;
	}

	std::vector<Owned> Snapshot()
	{
		std::vector<Owned> owned;
		ForEachClothing([&](const RE::BGSInventoryItem&, Owned a_owned) {
			owned.push_back(std::move(a_owned));
			return true;
		});
		return owned;
	}

	void PutOn(const Item& a_item, EquipMode a_mode, bool a_playSound)
	{
		const auto target = Locate(a_item, false);
		auto* manager = RE::ActorEquipManager::GetSingleton();
		if (!target || !manager)
			return;
		const bool normal = a_mode == EquipMode::kNormal;
		const bool accepted = manager->EquipObject(RE::PlayerCharacter::GetSingleton(), target->object, target->stackID, 1, nullptr,
			normal, false, a_playSound, !normal, false);
		REX::INFO("Asked to put on {} ({:08X}, stack {}, {}), returned {}", a_item.name, a_item.formID, target->stackID,
			normal ? "normal" : "immediate", accepted ? "yes" : "no");
	}

	void TakeOff(const Item& a_item, EquipMode a_mode, bool a_playSound)
	{
		const auto target = Locate(a_item, true);
		auto* manager = RE::ActorEquipManager::GetSingleton();
		if (!target || !manager)
			return;
		const bool normal = a_mode == EquipMode::kNormal;
		// Returns false for a queued change that still goes through, so only a later look at the inventory counts.
		const bool accepted = manager->UnequipObject(RE::PlayerCharacter::GetSingleton(), &target->object, 1, nullptr, target->stackID,
			normal, false, a_playSound, !normal, nullptr);
		REX::INFO("Asked to take off {} ({:08X}, stack {}, {}), returned {}", a_item.name, a_item.formID, target->stackID,
			normal ? "normal" : "immediate", accepted ? "yes" : "no");
	}

	bool ModelMatches(std::span<const Owned> a_owned, std::span<const std::uint32_t> a_putOn)
	{
		const auto* player = RE::PlayerCharacter::GetSingleton();
		const auto* biped = player ? player->biped.get() : nullptr;
		if (!biped)
			return false;

		std::vector<std::uint32_t> shown;
		for (std::int32_t slot = 0; slot < std::to_underlying(RE::BIPED_OBJECT::kEditorTotal); ++slot) {
			const auto* form = biped->GetBipObject(static_cast<RE::BIPED_OBJECT>(slot))->parent.object;
			if (form && form->Is(RE::ENUM_FORM_ID::kARMO))
				shown.push_back(form->GetFormID());
		}
		const auto isShown = [&](std::uint32_t a_form) { return std::ranges::contains(shown, a_form); };
		const auto isWorn = [&](std::uint32_t a_form) {
			return std::ranges::any_of(a_owned, [&](const Owned& a_entry) { return a_entry.worn && a_entry.item.formID == a_form; });
		};

		bool matches = true;
		for (const auto& entry : a_owned) {
			if (isShown(entry.item.formID) && !isWorn(entry.item.formID)) {
				REX::INFO("Still showing {} ({:08X})", entry.item.name, entry.item.formID);
				matches = false;
			}
		}
		// One piece can hide another, so a hidden piece alone is no fault.
		if (!a_putOn.empty() && std::ranges::none_of(a_putOn, isShown)) {
			REX::INFO("None of the {} new pieces are showing", a_putOn.size());
			matches = false;
		}
		return matches;
	}

	void RefreshModel(ModelRefresh a_how)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		if (a_how == ModelRefresh::kReset) {
			// The body-only mask documented in F4SE's Actor.psc.
			constexpr std::uint32_t kBodyOnly = 0xC;
			REX::INFO("Rebuilding the body");
			player->Reset3D(false, 0, true, kBodyOnly);
		} else if (player->currentProcess) {
			REX::INFO("Updating the model and skin");
			player->currentProcess->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kModel);
			player->currentProcess->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kSkin);
			player->currentProcess->Update3DModel(player, true);
		}
	}
}
