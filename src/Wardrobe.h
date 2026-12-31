#pragma once

#include "Outfit.h"

namespace wardrobe
{
	enum class Tone
	{
		kSuccess,
		kWarning,
		kError
	};

	// Everything the menu page draws, replaced whole after each change.
	struct View
	{
		struct Entry
		{
			Outfit outfit;
			Plan plan;
		};

		bool inGame{ false };
		bool inPowerArmor{ false };
		std::vector<std::string> worn;  // names of the pieces that are on right now
		std::uint32_t wearing{ 0 };     // the outfit that is on, even with pieces missing, or 0
		std::uint32_t changingTo{ 0 };  // the outfit still being put on, or 0
		std::uint32_t newest{ 0 };      // the outfit saved most recently this session, or 0
		std::vector<Entry> outfits;
	};

	// Owns the saved outfits. Public calls are safe from any thread; the work runs on the main thread.
	class Wardrobe
	{
	public:
		using Notify = std::function<void(Tone, const std::string&)>;

		[[nodiscard]] static Wardrobe& Get();

		void SetNotify(Notify a_notify);
		void RegisterSerialization();

		[[nodiscard]] std::shared_ptr<const View> GetView() const;

		// Called every frame: checks a pending swap, and keeps the view fresh while the page is open.
		void Tick(bool a_pageOpen);

		void SaveCurrent();
		void ReplaceWithCurrent(std::uint32_t a_id);
		void Wear(std::uint32_t a_id);
		void WearNext();
		void Rename(std::uint32_t a_id, std::string a_name);
		void SetInCycle(std::uint32_t a_id, bool a_inCycle);
		void Move(std::uint32_t a_id, int a_offset);
		void Remove(std::uint32_t a_id);

	private:
		using Clock = std::chrono::steady_clock;

		struct Pending
		{
			std::uint32_t id{ 0 };
			std::uint32_t attempts{ 0 };
			Clock::time_point checkAt;
			std::vector<std::uint32_t> putOn;  // form IDs that should now be visible
		};

		Wardrobe() = default;

		// Runs a_work on the main thread, then refreshes the view.
		void Post(std::function<void()> a_work);
		void Refresh();
		void Say(Tone a_tone, const std::string& a_text) const;

		[[nodiscard]] bool CanSwap() const;
		[[nodiscard]] std::optional<std::vector<Item>> WornItems() const;
		[[nodiscard]] std::optional<Outfit> Find(std::uint32_t a_id) const;
		[[nodiscard]] std::optional<Outfit> FindSame(const std::vector<Item>& a_items) const;

		void WearNow(std::uint32_t a_id);
		void CheckPending();
		// Reports the swap once it is really on, and steps in when the game leaves it half done.
		void Check(const Outfit& a_outfit, Pending a_pending);
		[[nodiscard]] std::uint32_t PendingOutfit() const;
		std::optional<Pending> SetPending(std::optional<Pending> a_pending);  // returns the previous one
		void Finish(const Outfit& a_outfit, const Plan& a_plan) const;

		static void F4SEAPI OnSave(const F4SE::SerializationInterface* a_interface);
		static void F4SEAPI OnLoad(const F4SE::SerializationInterface* a_interface);
		static void F4SEAPI OnRevert(const F4SE::SerializationInterface* a_interface);

		// The game may save from another thread, so the store is locked everywhere.
		mutable std::mutex _storeLock;
		OutfitStore _store;

		mutable std::mutex _viewLock;
		std::shared_ptr<const View> _view{ std::make_shared<View>() };

		Notify _notify;

		std::atomic<std::uint32_t> _newest{ 0 };
		std::atomic<std::uint32_t> _lastWorn{ 0 };
		std::atomic_bool _refreshQueued{ false };
		std::atomic_bool _checkQueued{ false };
		Clock::time_point _nextRefresh;  // Tick only

		mutable std::mutex _pendingLock;
		std::optional<Pending> _pending;
	};
}
