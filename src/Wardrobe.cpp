#include "Wardrobe.h"

#include "Inventory.h"

namespace wardrobe
{
	namespace
	{
		constexpr std::uint32_t kPluginID = 'WDRB';
		constexpr std::uint32_t kOutfitRecord = 'OUTF';
		constexpr std::uint32_t kRecordVersion = 1;
		constexpr std::uint32_t kMaxRecordBytes = 16u << 20;

		constexpr auto kRefreshInterval = 250ms;
		constexpr auto kSettleTime = 500ms;

		void Apply(const Plan& a_plan, const std::vector<Owned>& a_owned, inventory::EquipMode a_mode)
		{
			// One rustle per swap: on the last piece to go on, or off when nothing goes on.
			for (std::size_t i = 0; i < a_plan.takeOff.size(); ++i) {
				const bool last = a_plan.putOn.empty() && i + 1 == a_plan.takeOff.size();
				inventory::TakeOff(a_owned[a_plan.takeOff[i]].item, a_mode, last);
			}
			for (std::size_t i = 0; i < a_plan.putOn.size(); ++i)
				inventory::PutOn(a_owned[a_plan.putOn[i]].item, a_mode, i + 1 == a_plan.putOn.size());
		}

		[[nodiscard]] std::string JoinNames(const std::vector<std::string>& a_names)
		{
			constexpr std::size_t kShown = 3;
			std::string text;
			for (std::size_t i = 0; i < a_names.size() && i < kShown; ++i) {
				if (i)
					text += ", ";
				text += a_names[i];
			}
			if (a_names.size() > kShown)
				text += std::format(" and {} more", a_names.size() - kShown);
			return text;
		}

		// For the log, where the full list matters.
		[[nodiscard]] std::string JoinPieces(const std::vector<Item>& a_items)
		{
			std::string text;
			for (const auto& item : a_items)
				text += std::format("{}{} ({:08X})", text.empty() ? "" : ", ", item.name, item.formID);
			return text;
		}

		[[nodiscard]] bool IsPaused()
		{
			const auto* ui = RE::UI::GetSingleton();
			return ui && ui->GameIsPaused();
		}
	}

	Wardrobe& Wardrobe::Get()
	{
		// Never destroyed: the menu can still call in while the game shuts down.
		static auto* instance = new Wardrobe;
		return *instance;
	}

	void Wardrobe::SetNotify(Notify a_notify)
	{
		_notify = std::move(a_notify);
	}

	void Wardrobe::Say(Tone a_tone, const std::string& a_text) const
	{
		REX::INFO("{}", a_text);
		if (_notify)
			_notify(a_tone, a_text);
	}

	std::shared_ptr<const View> Wardrobe::GetView() const
	{
		const std::scoped_lock lock{ _viewLock };
		return _view;
	}

	void Wardrobe::Post(std::function<void()> a_work)
	{
		F4SE::GetTaskInterface()->AddTask([this, work = std::move(a_work)] {
			work();
			Refresh();
		});
	}

	void Wardrobe::Tick(bool a_pageOpen)
	{
		const auto now = Clock::now();
		const auto due = [&] {
			const std::scoped_lock lock{ _pendingLock };
			return _pending && now >= _pending->checkAt;
		}();
		if (due && !_checkQueued.exchange(true)) {
			Post([this] {
				CheckPending();
				_checkQueued = false;
			});
		}
		if (a_pageOpen && now >= _nextRefresh && !_refreshQueued.exchange(true)) {
			_nextRefresh = now + kRefreshInterval;
			Post([this] { _refreshQueued = false; });
		}
	}

	void Wardrobe::Refresh()
	{
		auto view = std::make_shared<View>();
		const auto readiness = inventory::GetReadiness();
		view->inGame = readiness != inventory::Readiness::kNoPlayer;
		view->inPowerArmor = readiness == inventory::Readiness::kPowerArmor;
		view->newest = _newest;
		if (view->inGame) {
			const auto owned = inventory::Snapshot();
			for (const auto& piece : owned) {
				if (piece.worn)
					view->worn.push_back(piece.item.name);
			}
			{
				const std::scoped_lock lock{ _storeLock };
				for (const auto& outfit : _store.All())
					view->outfits.push_back({ outfit, MakePlan(outfit, owned) });
			}
			// Two outfits can match equally well, so prefer the one chosen last.
			const auto findWorn = [&](bool (Plan::*a_matches)() const noexcept) {
				for (const auto& entry : view->outfits) {
					if (!entry.outfit.items.empty() && (entry.plan.*a_matches)() && (view->wearing == 0 || entry.outfit.id == _lastWorn))
						view->wearing = entry.outfit.id;
				}
			};
			findWorn(&Plan::IsWorn);
			if (view->wearing == 0)
				findWorn(&Plan::IsWornInPart);
			// The menu pauses the game, which can hold a swap back until the menu closes.
			const auto pending = PendingOutfit();
			for (const auto& entry : view->outfits) {
				if (entry.outfit.id == pending && !entry.plan.IsSettled())
					view->changingTo = pending;
			}
		}
		const std::scoped_lock lock{ _viewLock };
		_view = std::move(view);
	}

	bool Wardrobe::CanSwap() const
	{
		switch (inventory::GetReadiness()) {
		case inventory::Readiness::kReady:
			return true;
		case inventory::Readiness::kPowerArmor:
			Say(Tone::kWarning, "Step out of your power armour first.");
			return false;
		default:
			return false;
		}
	}

	std::optional<std::vector<Item>> Wardrobe::WornItems() const
	{
		if (!CanSwap())
			return std::nullopt;
		std::vector<Item> items;
		for (auto& owned : inventory::Snapshot()) {
			if (owned.worn && !owned.locked)
				items.push_back(std::move(owned.item));
		}
		if (items.empty()) {
			Say(Tone::kWarning, "You're not wearing anything to save.");
			return std::nullopt;
		}
		return items;
	}

	std::optional<Outfit> Wardrobe::Find(std::uint32_t a_id) const
	{
		const std::scoped_lock lock{ _storeLock };
		const auto* outfit = _store.Find(a_id);
		return outfit ? std::optional{ *outfit } : std::nullopt;
	}

	std::optional<Outfit> Wardrobe::FindSame(const std::vector<Item>& a_items) const
	{
		const std::scoped_lock lock{ _storeLock };
		const auto* outfit = _store.FindSame(a_items);
		return outfit ? std::optional{ *outfit } : std::nullopt;
	}

	void Wardrobe::SaveCurrent()
	{
		Post([this] {
			auto items = WornItems();
			if (!items)
				return;
			if (const auto same = FindSame(*items)) {
				Say(Tone::kWarning, std::format("You've already saved this as {}. Change your clothes first.", same->name));
				return;
			}
			const auto pieces = JoinPieces(*items);
			const auto count = items->size();
			const auto id = [&] {
				const std::scoped_lock lock{ _storeLock };
				return _store.Add(std::move(*items));
			}();
			if (id == 0) {
				Say(Tone::kWarning, "You have the most outfits you can save. Delete an outfit first.");
				return;
			}
			_newest = id;
			_lastWorn = id;
			Say(Tone::kSuccess, std::format("Saved {} ({} pieces).", Find(id)->name, count));
			REX::INFO("Outfit {} holds {}", id, pieces);
		});
	}

	void Wardrobe::ReplaceWithCurrent(std::uint32_t a_id)
	{
		Post([this, a_id] {
			auto items = WornItems();
			if (!items)
				return;
			if (const auto same = FindSame(*items)) {
				Say(Tone::kWarning, same->id == a_id ? std::format("{} already matches what you're wearing.", same->name) :
				                                       std::format("You're wearing the same pieces as {}. Change your clothes first.", same->name));
				return;
			}
			const auto pieces = JoinPieces(*items);
			const bool replaced = [&] {
				const std::scoped_lock lock{ _storeLock };
				return _store.Replace(a_id, std::move(*items));
			}();
			if (replaced) {
				_lastWorn = a_id;
				Say(Tone::kSuccess, std::format("Updated {}.", Find(a_id)->name));
				REX::INFO("Outfit {} holds {}", a_id, pieces);
			}
		});
	}

	void Wardrobe::Wear(std::uint32_t a_id)
	{
		Post([this, a_id] { WearNow(a_id); });
	}

	void Wardrobe::WearNext()
	{
		Post([this] {
			// Start from what is actually worn, which can differ from the last swap.
			Refresh();
			const auto wearing = GetView()->wearing;
			const auto next = [&] {
				const std::scoped_lock lock{ _storeLock };
				return _store.Next(wearing ? wearing : _lastWorn.load());
			}();
			if (next)
				WearNow(next);
			else
				Say(Tone::kWarning, "There's no other outfit to switch to.");
		});
	}

	void Wardrobe::WearNow(std::uint32_t a_id)
	{
		const auto outfit = Find(a_id);
		if (!outfit || !CanSwap())
			return;
		const auto owned = inventory::Snapshot();
		const auto plan = MakePlan(*outfit, owned);
		// With nothing left of the outfit, a swap would only undress the player.
		if (plan.missing == outfit->items.size()) {
			Say(Tone::kWarning, std::format("You're not carrying anything from {}.", outfit->name));
			return;
		}
		_lastWorn = a_id;
		if (plan.IsWorn() && inventory::ModelMatches(owned, {})) {
			SetPending(std::nullopt);
			Say(Tone::kWarning, std::format("You're already wearing everything in {}.", outfit->name));
			return;
		}
		REX::INFO("Changing into {}: {} off, {} on, {} missing (thread {}, {})", outfit->name, plan.takeOff.size(), plan.putOn.size(),
			plan.missing, REX::W32::GetCurrentThreadId(), IsPaused() ? "paused" : "running");
		Apply(plan, owned, inventory::EquipMode::kNormal);

		Pending pending{ .id = a_id };
		for (const auto index : plan.putOn)
			pending.putOn.push_back(owned[index].item.formID);
		Check(*outfit, std::move(pending));
	}

	void Wardrobe::CheckPending()
	{
		auto pending = SetPending(std::nullopt);
		if (!pending)
			return;
		const auto outfit = Find(pending->id);
		if (outfit && inventory::GetReadiness() == inventory::Readiness::kReady)
			Check(*outfit, std::move(*pending));
	}

	void Wardrobe::Check(const Outfit& a_outfit, Pending a_pending)
	{
		const auto owned = inventory::Snapshot();
		const auto plan = MakePlan(a_outfit, owned);
		const bool settled = plan.IsSettled();
		if (settled && inventory::ModelMatches(owned, a_pending.putOn)) {
			SetPending(std::nullopt);
			Finish(a_outfit, plan);
			return;
		}

		// The game can hold changes back while paused, so only step in while it runs.
		const bool first = a_pending.checkAt == Clock::time_point{};
		a_pending.checkAt = Clock::now() + kSettleTime;
		if (first || IsPaused()) {
			SetPending(std::move(a_pending));
			return;
		}
		switch (a_pending.attempts++) {
		case 0:
			if (settled)
				inventory::RefreshModel(inventory::ModelRefresh::kReset);
			else
				Apply(plan, owned, inventory::EquipMode::kImmediate);
			break;
		case 1:
			inventory::RefreshModel(settled ? inventory::ModelRefresh::kUpdate : inventory::ModelRefresh::kReset);
			break;
		default:
			if (settled) {
				Say(Tone::kWarning, std::format("{} is on, but your character hasn't updated. Save and reload to see it.", a_outfit.name));
			} else {
				std::vector<std::string> stuck;
				for (const auto& indices : { plan.putOn, plan.takeOff }) {
					for (const auto index : indices)
						stuck.push_back(owned[index].item.name);
				}
				Say(Tone::kWarning, std::format("{}: the game wouldn't change {}.", a_outfit.name, JoinNames(stuck)));
			}
			return;
		}
		SetPending(std::move(a_pending));
	}

	std::uint32_t Wardrobe::PendingOutfit() const
	{
		const std::scoped_lock lock{ _pendingLock };
		return _pending ? _pending->id : 0;
	}

	std::optional<Wardrobe::Pending> Wardrobe::SetPending(std::optional<Pending> a_pending)
	{
		const std::scoped_lock lock{ _pendingLock };
		return std::exchange(_pending, std::move(a_pending));
	}

	void Wardrobe::Finish(const Outfit& a_outfit, const Plan& a_plan) const
	{
		if (a_plan.missing == 0) {
			Say(Tone::kSuccess, std::format("Wearing {}.", a_outfit.name));
			return;
		}
		std::vector<std::string> missing;
		for (std::size_t i = 0; i < a_plan.match.size(); ++i) {
			if (a_plan.match[i] == Plan::kMissing)
				missing.push_back(a_outfit.items[i].name);
		}
		Say(Tone::kWarning, std::format("Wearing {}. Not with you: {}.", a_outfit.name, JoinNames(missing)));
	}

	void Wardrobe::Rename(std::uint32_t a_id, std::string a_name)
	{
		Post([this, a_id, name = std::move(a_name)] {
			const std::scoped_lock lock{ _storeLock };
			if (_store.Rename(a_id, name))
				REX::INFO("Outfit {} is now called {}", a_id, _store.Find(a_id)->name);
		});
	}

	void Wardrobe::SetInCycle(std::uint32_t a_id, bool a_inCycle)
	{
		Post([this, a_id, a_inCycle] {
			const std::scoped_lock lock{ _storeLock };
			_store.SetInCycle(a_id, a_inCycle);
		});
	}

	void Wardrobe::Move(std::uint32_t a_id, int a_offset)
	{
		Post([this, a_id, a_offset] {
			const std::scoped_lock lock{ _storeLock };
			_store.Move(a_id, a_offset);
		});
	}

	void Wardrobe::Remove(std::uint32_t a_id)
	{
		Post([this, a_id] {
			const std::scoped_lock lock{ _storeLock };
			if (_store.Remove(a_id))
				REX::INFO("Deleted outfit {}", a_id);
		});
	}

	void Wardrobe::RegisterSerialization()
	{
		const auto* serialization = F4SE::GetSerializationInterface();
		serialization->SetUniqueID(kPluginID);
		serialization->SetSaveCallback(OnSave);
		serialization->SetLoadCallback(OnLoad);
		serialization->SetRevertCallback(OnRevert);
	}

	void Wardrobe::OnSave(const F4SE::SerializationInterface* a_interface)
	{
		auto& self = Get();
		const auto data = [&] {
			const std::scoped_lock lock{ self._storeLock };
			return self._store.Encode();
		}();
		if (!a_interface->WriteRecord(kOutfitRecord, kRecordVersion, data.data(), static_cast<std::uint32_t>(data.size())))
			REX::ERROR("Outfits could not be written to the save");
	}

	void Wardrobe::OnLoad(const F4SE::SerializationInterface* a_interface)
	{
		auto& self = Get();
		std::uint32_t type{ 0 };
		std::uint32_t version{ 0 };
		std::uint32_t length{ 0 };
		while (a_interface->GetNextRecordInfo(type, version, length)) {
			if (type != kOutfitRecord)
				continue;
			if (version != kRecordVersion || length > kMaxRecordBytes) {
				REX::ERROR("Saved outfits use version {} ({} bytes), which this build cannot read", version, length);
				continue;
			}
			std::vector<std::byte> data(length);
			if (a_interface->ReadRecordData(data.data(), length) != length) {
				REX::ERROR("Saved outfits are cut short");
				continue;
			}
			const std::scoped_lock lock{ self._storeLock };
			if (self._store.Decode(data, [&](std::uint32_t a_form) { return a_interface->ResolveFormID(a_form); }))
				REX::INFO("Loaded {} outfits", self._store.All().size());
			else
				REX::ERROR("Saved outfits are damaged and were not loaded");
		}
	}

	void Wardrobe::OnRevert(const F4SE::SerializationInterface*)
	{
		auto& self = Get();
		{
			const std::scoped_lock lock{ self._storeLock };
			self._store.Clear();
		}
		self.SetPending(std::nullopt);
		self._newest = 0;
		self._lastWorn = 0;
	}
}
