#include "Outfit.h"

#include <cstdio>
#include <cstdlib>

using namespace wardrobe;

#define CHECK(a_condition)                                                         \
	do {                                                                           \
		if (!(a_condition)) {                                                      \
			std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #a_condition); \
			std::exit(1);                                                          \
		}                                                                          \
	} while (false)

namespace
{
	const OutfitStore::ResolveForm kSameLoadOrder = [](std::uint32_t a_form) { return std::optional{ a_form }; };

	Item MakeItem(std::uint32_t a_form, std::string a_name, std::vector<std::uint32_t> a_mods = {})
	{
		return { a_form, std::move(a_mods), std::move(a_name) };
	}

	void SwapTakesOffWhatTheOutfitLacks()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Suit"), MakeItem(2, "Hat") } };
		const std::vector<Owned> owned{
			{ MakeItem(1, "Suit"), 0, true },
			{ MakeItem(2, "Hat") },
			{ MakeItem(3, "Helmet"), 0, true },
			{ MakeItem(4, "Spare coat") },
		};
		const auto plan = MakePlan(outfit, owned);
		CHECK(plan.missing == 0);
		CHECK(plan.putOn == std::vector<std::size_t>{ 1 });
		CHECK(plan.takeOff == std::vector<std::size_t>{ 2 });
		CHECK(!plan.IsWorn());
	}

	void MissingItemsAreCountedNotFatal()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Suit"), MakeItem(9, "Sold hat"), MakeItem(0, "From a removed mod") } };
		const auto plan = MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit") } });
		CHECK(plan.missing == 2);
		CHECK(plan.match[1] == Plan::kMissing && plan.match[2] == Plan::kMissing);
		CHECK(plan.putOn == std::vector<std::size_t>{ 0 });
	}

	void OutfitCanBeWornWithPiecesMissing()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Suit"), MakeItem(9, "Sold hat") } };
		CHECK(MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit"), 0, true } }).IsWornInPart());
		CHECK(!MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit") } }).IsWornInPart());
		CHECK(!MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit"), 0, true }, { MakeItem(3, "Helmet"), 0, true } }).IsWornInPart());
		CHECK(!MakePlan(outfit, std::vector<Owned>{}).IsWornInPart());
		// With the hat back in the bag there is something to put on again.
		CHECK(!MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit"), 0, true }, { MakeItem(9, "Sold hat") } }).IsWornInPart());
		// A complete outfit counts as worn, not worn in part.
		const std::vector<Owned> complete{ { MakeItem(1, "Suit"), 0, true }, { MakeItem(9, "Sold hat"), 0, true } };
		CHECK(MakePlan(outfit, complete).IsWorn() && !MakePlan(outfit, complete).IsWornInPart());
	}

	void ModdedPieceBeatsPlainPiece()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Leather Chest", { 50, 60 }) } };
		const std::vector<Owned> owned{
			{ MakeItem(1, "Leather Chest"), 0, true },
			{ MakeItem(1, "Leather Chest", { 50, 60 }), 1 },
		};
		const auto plan = MakePlan(outfit, owned);
		CHECK(plan.putOn == std::vector<std::size_t>{ 1 });
		CHECK(plan.takeOff == std::vector<std::size_t>{ 0 });
	}

	void UpgradedPieceStillCounts()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Leather Chest", { 50 }) } };
		const auto plan = MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Heavy Leather Chest", { 51 }), 0, true } });
		CHECK(plan.IsWorn());
	}

	void LookalikeNeverStealsAnExactPiece()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Ring", { 70 }), MakeItem(1, "Ring", { 71 }) } };
		const std::vector<Owned> owned{ { MakeItem(1, "Ring", { 71 }) }, { MakeItem(1, "Ring", { 72 }) } };
		const auto plan = MakePlan(outfit, owned);
		CHECK(plan.match[1] == 0);
		CHECK(plan.match[0] == 1);
	}

	void EqualStacksPreferTheWornOne()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Suit") } };
		const std::vector<Owned> owned{ { MakeItem(1, "Suit"), 0 }, { MakeItem(1, "Suit"), 1, true } };
		CHECK(MakePlan(outfit, owned).IsWorn());
	}

	void LockedPiecesStayOn()
	{
		const Outfit outfit{ .items = { MakeItem(1, "Suit") } };
		const auto plan = MakePlan(outfit, std::vector<Owned>{ { MakeItem(1, "Suit"), 0, true }, { MakeItem(2, "Quest collar"), 0, true, true } });
		CHECK(plan.takeOff.empty());
	}

	void CycleSkipsAndWraps()
	{
		OutfitStore store;
		const auto a = store.Add({});
		const auto b = store.Add({});
		const auto c = store.Add({});
		CHECK(store.SetInCycle(b, false));
		CHECK(store.Next(0) == a);
		CHECK(store.Next(a) == c);
		CHECK(store.Next(c) == a);
		CHECK(store.Next(b) == c);
		CHECK(store.Remove(c));
		CHECK(store.Next(a) == 0);
		CHECK(OutfitStore{}.Next(0) == 0);
	}

	void NamesAndOrder()
	{
		OutfitStore store;
		const auto a = store.Add({});
		const auto b = store.Add({});
		CHECK(store.Find(a)->name == "Outfit 1" && store.Find(b)->name == "Outfit 2");
		CHECK(store.Rename(a, "  Date\n night  ") && store.Find(a)->name == "Date night");
		CHECK(!store.Rename(a, "   "));
		CHECK(store.Move(b, -1) && store.All()[0].id == b);
		CHECK(!store.Move(b, -1));
		CHECK(store.Find(store.Add({}))->name == "Outfit 1");
		CHECK(CleanName("aé", 2) == "a");
		CHECK(CleanName("aé", 3) == "aé");
	}

	void SamePiecesAreFoundInAnyOrder()
	{
		OutfitStore store;
		const auto suit = store.Add({ MakeItem(1, "Suit"), MakeItem(2, "Hat", { 50 }) });
		const std::vector<Item> reordered{ MakeItem(2, "Hat", { 50 }), MakeItem(1, "Suit") };
		CHECK(store.FindSame(reordered) && store.FindSame(reordered)->id == suit);
		CHECK(!store.FindSame(std::vector<Item>{ MakeItem(1, "Suit") }));
		CHECK(!store.FindSame(std::vector<Item>{ MakeItem(1, "Suit"), MakeItem(2, "Hat", { 60 }) }));
	}

	void FullWardrobeRefusesMore()
	{
		OutfitStore store;
		for (std::size_t i = 0; i < OutfitStore::kMaxOutfits; ++i)
			CHECK(store.Add({}) != 0);
		CHECK(store.Add({}) == 0);
	}

	void SaveRoundTrip()
	{
		OutfitStore store;
		const auto a = store.Add({ MakeItem(1, "Suit", { 50, 60 }), MakeItem(2, "Hat") });
		store.Add({});
		CHECK(store.Rename(a, "Città") && store.SetInCycle(a, false));
		const auto data = store.Encode();
		OutfitStore loaded;
		CHECK(loaded.Decode(data, kSameLoadOrder));
		CHECK(loaded.All() == store.All());
		CHECK(loaded.Add({}) == store.Add({}));
	}

	void LoadOrderChanges()
	{
		OutfitStore store;
		store.Add({ MakeItem(0x02000001, "Moved", { 0x03000005, 0x04000005 }), MakeItem(0x05000001, "Gone") });
		OutfitStore loaded;
		CHECK(loaded.Decode(store.Encode(), [](std::uint32_t a_form) -> std::optional<std::uint32_t> {
			switch (a_form >> 24) {
			case 5:
				return std::nullopt;
			case 3:
				return a_form + 0x04000000;
			default:
				return a_form;
			}
		}));
		const auto& items = loaded.All()[0].items;
		CHECK(items[0].mods == (std::vector<std::uint32_t>{ 0x04000005, 0x07000005 }));
		CHECK(items[1].formID == 0 && items[1].name == "Gone");
	}

	void DamagedSavesNeverHalfLoad()
	{
		OutfitStore store;
		store.Add({ MakeItem(1, "Suit", { 50 }) });
		const auto data = store.Encode();
		for (std::size_t size = 0; size < data.size(); ++size) {
			OutfitStore loaded;
			loaded.Add({});
			CHECK(!loaded.Decode(std::span{ data }.first(size), kSameLoadOrder));
			CHECK(loaded.All().empty());
		}
	}
}

int main()
{
	SwapTakesOffWhatTheOutfitLacks();
	MissingItemsAreCountedNotFatal();
	OutfitCanBeWornWithPiecesMissing();
	ModdedPieceBeatsPlainPiece();
	UpgradedPieceStillCounts();
	LookalikeNeverStealsAnExactPiece();
	EqualStacksPreferTheWornOne();
	LockedPiecesStayOn();
	CycleSkipsAndWraps();
	NamesAndOrder();
	SamePiecesAreFoundInAnyOrder();
	FullWardrobeRefusesMore();
	SaveRoundTrip();
	LoadOrderChanges();
	DamagedSavesNeverHalfLoad();
	std::puts("All outfit tests passed");
}
