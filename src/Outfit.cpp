#include "Outfit.h"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <utility>

namespace wardrobe
{
	namespace
	{
		constexpr std::uint32_t kMaxItems = 128;
		constexpr std::uint32_t kMaxMods = 256;
		constexpr std::size_t kMaxItemNameBytes = 255;

		class Writer
		{
		public:
			template <class T>
				requires std::is_arithmetic_v<T>
			void Put(T a_value)
			{
				Append(&a_value, sizeof(T));
			}

			void Put(std::string_view a_text)
			{
				Put(static_cast<std::uint16_t>(a_text.size()));
				Append(a_text.data(), a_text.size());
			}

			std::vector<std::byte> data;

		private:
			void Append(const void* a_source, std::size_t a_size)
			{
				const auto* bytes = static_cast<const std::byte*>(a_source);
				data.insert(data.end(), bytes, bytes + a_size);
			}
		};

		class Reader
		{
		public:
			explicit Reader(std::span<const std::byte> a_data) :
				_data(a_data)
			{}

			template <class T>
				requires std::is_arithmetic_v<T>
			[[nodiscard]] bool Get(T& a_value)
			{
				if (_data.size() < sizeof(T))
					return false;
				std::memcpy(&a_value, _data.data(), sizeof(T));
				_data = _data.subspan(sizeof(T));
				return true;
			}

			[[nodiscard]] bool Get(std::string& a_text)
			{
				std::uint16_t size{ 0 };
				if (!Get(size) || _data.size() < size)
					return false;
				a_text.assign(reinterpret_cast<const char*>(_data.data()), size);
				_data = _data.subspan(size);
				return true;
			}

		private:
			std::span<const std::byte> _data;
		};

		[[nodiscard]] bool ReadItem(Reader& a_reader, const OutfitStore::ResolveForm& a_resolve, Item& a_item)
		{
			std::uint32_t formID{ 0 };
			std::uint32_t modCount{ 0 };
			if (!a_reader.Get(formID) || !a_reader.Get(a_item.name) || !a_reader.Get(modCount) || modCount > kMaxMods)
				return false;
			a_item.formID = formID ? a_resolve(formID).value_or(0) : 0;
			for (std::uint32_t i = 0; i < modCount; ++i) {
				std::uint32_t mod{ 0 };
				if (!a_reader.Get(mod))
					return false;
				if (const auto resolved = a_resolve(mod))
					a_item.mods.push_back(*resolved);
			}
			// Load order changes can reorder form IDs.
			std::ranges::sort(a_item.mods);
			return true;
		}

		[[nodiscard]] bool ReadOutfit(Reader& a_reader, const OutfitStore::ResolveForm& a_resolve, Outfit& a_outfit)
		{
			std::uint8_t inCycle{ 0 };
			std::uint32_t itemCount{ 0 };
			if (!a_reader.Get(a_outfit.id) || !a_reader.Get(a_outfit.name) || !a_reader.Get(inCycle) ||
				!a_reader.Get(itemCount) || itemCount > kMaxItems)
				return false;
			a_outfit.inCycle = inCycle != 0;
			for (std::uint32_t i = 0; i < itemCount; ++i) {
				if (!ReadItem(a_reader, a_resolve, a_outfit.items.emplace_back()))
					return false;
			}
			return true;
		}
	}

	std::string CleanName(std::string_view a_name, std::size_t a_maxBytes)
	{
		std::string result;
		for (const char character : a_name) {
			if (static_cast<unsigned char>(character) >= 0x20 && character != 0x7F)
				result.push_back(character);
		}
		if (result.size() > a_maxBytes) {
			auto end = a_maxBytes;
			while (end > 0 && (static_cast<unsigned char>(result[end]) & 0xC0) == 0x80)
				--end;
			result.resize(end);
		}
		const auto first = result.find_first_not_of(' ');
		if (first == std::string::npos)
			return {};
		return result.substr(first, result.find_last_not_of(' ') - first + 1);
	}

	Plan MakePlan(const Outfit& a_outfit, std::span<const Owned> a_owned)
	{
		Plan plan;
		plan.match.assign(a_outfit.items.size(), Plan::kMissing);
		std::vector<bool> claimed(a_owned.size(), false);

		const auto claim = [&](auto&& a_accepts) {
			for (std::size_t i = 0; i < a_outfit.items.size(); ++i) {
				const auto& wanted = a_outfit.items[i];
				if (plan.match[i] != Plan::kMissing || wanted.formID == 0)
					continue;
				for (std::size_t o = 0; o < a_owned.size(); ++o) {
					if (claimed[o] || a_owned[o].item.formID != wanted.formID || !a_accepts(wanted, a_owned[o].item))
						continue;
					// Between equal stacks, keep the one already on.
					if (plan.match[i] == Plan::kMissing || (a_owned[o].worn && !a_owned[plan.match[i]].worn))
						plan.match[i] = o;
				}
				if (plan.match[i] != Plan::kMissing)
					claimed[plan.match[i]] = true;
			}
		};

		// Exact pieces first, so a lookalike never takes a piece another entry needs.
		claim([](const Item& a_wanted, const Item& a_have) { return a_wanted.mods == a_have.mods && a_wanted.name == a_have.name; });
		claim([](const Item& a_wanted, const Item& a_have) { return a_wanted.mods == a_have.mods; });
		claim([](const Item& a_wanted, const Item& a_have) { return a_wanted.name == a_have.name; });
		claim([](const Item&, const Item&) { return true; });

		for (const auto match : plan.match) {
			if (match == Plan::kMissing)
				++plan.missing;
			else if (!a_owned[match].worn)
				plan.putOn.push_back(match);
		}
		for (std::size_t o = 0; o < a_owned.size(); ++o) {
			if (a_owned[o].worn && !a_owned[o].locked && !claimed[o])
				plan.takeOff.push_back(o);
		}
		return plan;
	}

	const Outfit* OutfitStore::Find(std::uint32_t a_id) const noexcept
	{
		const auto found = std::ranges::find(_outfits, a_id, &Outfit::id);
		return found != _outfits.end() ? &*found : nullptr;
	}

	const Outfit* OutfitStore::FindSame(std::span<const Item> a_items) const
	{
		const auto found = std::ranges::find_if(_outfits, [&](const Outfit& a_outfit) { return std::ranges::is_permutation(a_outfit.items, a_items); });
		return found != _outfits.end() ? &*found : nullptr;
	}

	Outfit* OutfitStore::Edit(std::uint32_t a_id) noexcept
	{
		return const_cast<Outfit*>(Find(a_id));
	}

	std::string OutfitStore::FreeName() const
	{
		for (std::size_t number = 1;; ++number) {
			auto name = "Outfit " + std::to_string(number);
			if (std::ranges::find(_outfits, name, &Outfit::name) == _outfits.end())
				return name;
		}
	}

	std::uint32_t OutfitStore::Add(std::vector<Item> a_items)
	{
		if (_outfits.size() >= kMaxOutfits || a_items.size() > kMaxItems)
			return 0;
		const auto id = _nextID++;
		_outfits.push_back({ .id = id, .name = FreeName(), .items = std::move(a_items) });
		return id;
	}

	bool OutfitStore::Replace(std::uint32_t a_id, std::vector<Item> a_items)
	{
		auto* outfit = Edit(a_id);
		if (!outfit || a_items.size() > kMaxItems)
			return false;
		outfit->items = std::move(a_items);
		return true;
	}

	bool OutfitStore::Rename(std::uint32_t a_id, std::string_view a_name)
	{
		auto* outfit = Edit(a_id);
		auto name = CleanName(a_name, kMaxNameBytes);
		if (!outfit || name.empty())
			return false;
		outfit->name = std::move(name);
		return true;
	}

	bool OutfitStore::SetInCycle(std::uint32_t a_id, bool a_inCycle)
	{
		auto* outfit = Edit(a_id);
		if (outfit)
			outfit->inCycle = a_inCycle;
		return outfit != nullptr;
	}

	bool OutfitStore::Move(std::uint32_t a_id, int a_offset)
	{
		const auto* outfit = Find(a_id);
		if (!outfit)
			return false;
		const auto from = outfit - _outfits.data();
		const auto to = from + a_offset;
		if (a_offset == 0 || to < 0 || to >= std::ssize(_outfits))
			return false;
		std::swap(_outfits[static_cast<std::size_t>(from)], _outfits[static_cast<std::size_t>(to)]);
		return true;
	}

	bool OutfitStore::Remove(std::uint32_t a_id)
	{
		return std::erase_if(_outfits, [&](const Outfit& a_outfit) { return a_outfit.id == a_id; }) != 0;
	}

	void OutfitStore::Clear() noexcept
	{
		_outfits.clear();
		_nextID = 1;
	}

	std::uint32_t OutfitStore::Next(std::uint32_t a_current) const noexcept
	{
		const auto count = _outfits.size();
		const auto current = std::ranges::find(_outfits, a_current, &Outfit::id);
		// An unknown current outfit starts the cycle from the top.
		const auto start = current != _outfits.end() ? static_cast<std::size_t>(current - _outfits.begin()) + 1 : 0;
		for (std::size_t step = 0; step < count; ++step) {
			const auto& candidate = _outfits[(start + step) % count];
			if (candidate.inCycle && candidate.id != a_current)
				return candidate.id;
		}
		return 0;
	}

	std::vector<std::byte> OutfitStore::Encode() const
	{
		Writer writer;
		writer.Put(_nextID);
		writer.Put(static_cast<std::uint32_t>(_outfits.size()));
		for (const auto& outfit : _outfits) {
			writer.Put(outfit.id);
			writer.Put(std::string_view{ outfit.name });
			writer.Put(static_cast<std::uint8_t>(outfit.inCycle));
			writer.Put(static_cast<std::uint32_t>(outfit.items.size()));
			for (const auto& item : outfit.items) {
				const auto modCount = std::min<std::size_t>(item.mods.size(), kMaxMods);
				writer.Put(item.formID);
				writer.Put(std::string_view{ item.name }.substr(0, kMaxItemNameBytes));
				writer.Put(static_cast<std::uint32_t>(modCount));
				for (std::size_t i = 0; i < modCount; ++i)
					writer.Put(item.mods[i]);
			}
		}
		return std::move(writer.data);
	}

	bool OutfitStore::Decode(std::span<const std::byte> a_data, const ResolveForm& a_resolve)
	{
		Clear();
		Reader reader{ a_data };
		std::uint32_t nextID{ 0 };
		std::uint32_t count{ 0 };
		std::vector<Outfit> outfits;
		if (!reader.Get(nextID) || !reader.Get(count) || count > kMaxOutfits)
			return false;
		for (std::uint32_t i = 0; i < count; ++i) {
			auto& outfit = outfits.emplace_back();
			if (!ReadOutfit(reader, a_resolve, outfit) || outfit.id == 0 || outfit.id >= nextID)
				return false;
		}
		_outfits = std::move(outfits);
		_nextID = nextID;
		return true;
	}
}
