#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Outfit rules with no game dependencies, so they can be tested off-game.
namespace wardrobe
{
	// What makes one piece of clothing recognisable after a save and reload.
	struct Item
	{
		std::uint32_t formID{ 0 };        // 0 when the item's mod is no longer installed
		std::vector<std::uint32_t> mods;  // sorted object mod form IDs
		std::string name;

		bool operator==(const Item&) const = default;
	};

	struct Outfit
	{
		std::uint32_t id{ 0 };
		std::string name;
		bool inCycle{ true };
		std::vector<Item> items;

		bool operator==(const Outfit&) const = default;
	};

	// One stack of armour the player is carrying.
	struct Owned
	{
		Item item;
		std::uint32_t stackID{ 0 };
		bool worn{ false };
		bool locked{ false };  // the game or a quest is holding it on
	};

	struct Plan
	{
		static constexpr std::size_t kMissing = static_cast<std::size_t>(-1);

		std::vector<std::size_t> match;    // per outfit item, an index into the owned list or kMissing
		std::vector<std::size_t> takeOff;  // owned indices
		std::vector<std::size_t> putOn;    // owned indices
		std::size_t missing{ 0 };

		// Nothing left to change: everything that can be on is on.
		[[nodiscard]] bool IsSettled() const noexcept { return takeOff.empty() && putOn.empty(); }
		[[nodiscard]] bool IsWorn() const noexcept { return missing == 0 && IsSettled(); }
		// As much of the outfit as the player still carries is on, and nothing else.
		[[nodiscard]] bool IsWornInPart() const noexcept { return missing != 0 && missing < match.size() && IsSettled(); }
	};

	[[nodiscard]] Plan MakePlan(const Outfit& a_outfit, std::span<const Owned> a_owned);

	class OutfitStore
	{
	public:
		static constexpr std::size_t kMaxOutfits = 64;
		static constexpr std::size_t kMaxNameBytes = 63;

		using ResolveForm = std::function<std::optional<std::uint32_t>(std::uint32_t)>;

		[[nodiscard]] const std::vector<Outfit>& All() const noexcept { return _outfits; }
		[[nodiscard]] const Outfit* Find(std::uint32_t a_id) const noexcept;
		// The first outfit holding exactly these pieces, in any order, or null.
		[[nodiscard]] const Outfit* FindSame(std::span<const Item> a_items) const;

		// Returns the new outfit's ID, or 0 when the wardrobe is full.
		std::uint32_t Add(std::vector<Item> a_items);
		bool Replace(std::uint32_t a_id, std::vector<Item> a_items);
		bool Rename(std::uint32_t a_id, std::string_view a_name);
		bool SetInCycle(std::uint32_t a_id, bool a_inCycle);
		bool Move(std::uint32_t a_id, int a_offset);
		bool Remove(std::uint32_t a_id);
		void Clear() noexcept;

		// The next outfit in the cycle after a_current, or 0 when there is none.
		[[nodiscard]] std::uint32_t Next(std::uint32_t a_current) const noexcept;

		[[nodiscard]] std::vector<std::byte> Encode() const;
		// Replaces the contents. Leaves the store empty and returns false on damaged data.
		bool Decode(std::span<const std::byte> a_data, const ResolveForm& a_resolve);

	private:
		[[nodiscard]] Outfit* Edit(std::uint32_t a_id) noexcept;
		[[nodiscard]] std::string FreeName() const;

		std::vector<Outfit> _outfits;
		std::uint32_t _nextID{ 1 };
	};

	// Trims spaces and control characters, and cuts to a_maxBytes without splitting a character.
	[[nodiscard]] std::string CleanName(std::string_view a_name, std::size_t a_maxBytes);
}
