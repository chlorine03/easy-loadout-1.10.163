#include "Page.h"

#include "Wardrobe.h"

namespace wardrobe::page
{
	namespace
	{
		namespace ui = dmui::ui;

		constexpr std::array kQuickNames{ "Casual", "Combat", "Stealth", "Travel", "Settlement", "Formal", "Charisma", "Sleepwear" };

		struct State
		{
			dmui::Client client{ "wardrobe", "Easy Loadout - Wasteland Edition", dmui::Version{ 1, 0 }, "coat-hanger" };
			dmui::DialogSession deleteDialog;
			DMUI_PageHandle page{ DMUI_INVALID_PAGE_HANDLE };
			std::atomic_bool drawn{ false };  // the page drew since the last frame observer
			std::uint32_t selected{ 0 };
			std::uint32_t newest{ 0 };
			std::string selectedName;
			std::array<char, OutfitStore::kMaxNameBytes + 1> nameBuffer{};
		};

		[[nodiscard]] State& Get()
		{
			// Never destroyed: the host keeps pointers to the callbacks for the whole session.
			static auto* state = new State;
			return *state;
		}

		void Text(std::string_view a_text, dmui::TextTone a_tone = dmui::TextTone::kInherit)
		{
			(void)dmui::DrawStyledText(Get().client, a_text, { .tone = a_tone, .wrapped = true });
		}

		void LoadName(std::string_view a_name)
		{
			auto& state = Get();
			state.selectedName = a_name;
			state.nameBuffer.fill('\0');
			a_name.copy(state.nameBuffer.data(), state.nameBuffer.size() - 1);
		}

		void Select(const View::Entry& a_entry)
		{
			Get().selected = a_entry.outfit.id;
			LoadName(a_entry.outfit.name);
		}

		void DrawStatus(const View& a_view)
		{
			if (a_view.inPowerArmor) {
				Text("Step out of your power armour to change outfits.", dmui::TextTone::kWarning);
				return;
			}
			const auto find = [&](std::uint32_t a_id) {
				return std::ranges::find_if(a_view.outfits, [&](const auto& a_entry) { return a_entry.outfit.id == a_id; });
			};
			if (const auto next = find(a_view.changingTo); next != a_view.outfits.end())
				Text(std::format("Changing into {}. It goes on when you close this menu.", next->outfit.name), dmui::TextTone::kInfo);
			else if (const auto worn = find(a_view.wearing); worn != a_view.outfits.end())
				Text(std::format("Wearing: {}{}", worn->outfit.name, worn->plan.missing ? std::format(" ({} missing)", worn->plan.missing) : ""), dmui::TextTone::kSuccess);
			else if (!a_view.worn.empty())
				Text(std::format("Wearing: {} pieces, not saved as an outfit", a_view.worn.size()), dmui::TextTone::kMuted);
			else
				Text("Wearing: nothing", dmui::TextTone::kMuted);
		}

		void DrawMainButtons(const View& a_view)
		{
			auto& wardrobe = Wardrobe::Get();
			ui::BeginDisabled(a_view.inPowerArmor || a_view.worn.empty());
			if (ui::Button("Save what I'm wearing"))
				wardrobe.SaveCurrent();
			ui::EndDisabled();
			ui::SameLine();
			ui::BeginDisabled(a_view.inPowerArmor || a_view.outfits.empty());
			if (ui::Button("Next outfit"))
				wardrobe.WearNext();
			ui::EndDisabled();
		}

		void DrawOutfitRow(const View& a_view, const View::Entry& a_entry)
		{
			const auto& outfit = a_entry.outfit;
			ui::TableNextRow();
			ui::PushID(static_cast<std::int32_t>(outfit.id));
			if (ui::TableNextColumn()) {
				const bool wearing = outfit.id == a_view.wearing;
				const bool changing = outfit.id == a_view.changingTo;
				ui::BeginDisabled(wearing || changing || a_view.inPowerArmor);
				// A fixed ID keeps the controller's focus here when the label changes.
				const auto* label = changing ? "Changing###wear" : (wearing ? "Wearing###wear" : "Wear###wear");
				if (ui::Button(label)) {
					Wardrobe::Get().Wear(outfit.id);
					Select(a_entry);
				}
				ui::EndDisabled();
			}
			if (ui::TableNextColumn()) {
				// The label is the ID, so keep it fixed when two outfits share a name.
				const auto label = std::format("{}###select", outfit.name);
				if (ui::Selectable(label.c_str(), outfit.id == Get().selected))
					Select(a_entry);
			}
			if (ui::TableNextColumn()) {
				if (a_entry.plan.missing)
					Text(std::format("{} of {} missing", a_entry.plan.missing, outfit.items.size()), dmui::TextTone::kWarning);
				else
					Text(std::format("{} pieces", outfit.items.size()), dmui::TextTone::kMuted);
			}
			ui::PopID();
		}

		void DrawOutfitList(const View& a_view)
		{
			if (a_view.outfits.empty()) {
				Text("No outfits yet. Put on what you like, then press Save what I'm wearing.", dmui::TextTone::kMuted);
				return;
			}
			if (!ui::BeginTable("outfits", 3, ui::TableFlags::kRowBg))
				return;
			ui::TableSetupColumn("##wear", ui::TableColumnFlags::kWidthFixed);
			ui::TableSetupColumn("Outfit", ui::TableColumnFlags::kWidthStretch, 2.0f);
			ui::TableSetupColumn("Pieces", ui::TableColumnFlags::kWidthStretch, 1.0f);
			for (const auto& entry : a_view.outfits)
				DrawOutfitRow(a_view, entry);
			ui::EndTable();
		}

		void DrawPieces(const View::Entry& a_entry)
		{
			for (std::size_t i = 0; i < a_entry.outfit.items.size(); ++i) {
				const auto& name = a_entry.outfit.items[i].name;
				if (a_entry.plan.match[i] == Plan::kMissing)
					Text(std::format("{} (not with you)", name), dmui::TextTone::kWarning);
				else
					Text(name);
			}
		}

		// What is on now, next to the highlighted outfit, so the two are never mistaken for each other.
		void DrawPieceLists(const View& a_view, const View::Entry* a_highlighted)
		{
			if (!ui::BeginTable("pieces", 2, ui::TableFlags::kSizingStretchSame | ui::TableFlags::kBordersInnerV))
				return;
			ui::TableNextRow();
			if (ui::TableNextColumn()) {
				Text("Wearing now", dmui::TextTone::kAccent);
				for (const auto& name : a_view.worn)
					Text(name);
				if (a_view.worn.empty())
					Text("Nothing", dmui::TextTone::kMuted);
			}
			if (ui::TableNextColumn()) {
				if (a_highlighted) {
					Text(std::format("Highlighted: {}", a_highlighted->outfit.name), dmui::TextTone::kAccent);
					DrawPieces(*a_highlighted);
				} else if (!a_view.outfits.empty()) {
					Text("Pick an outfit's name to see its pieces here.", dmui::TextTone::kMuted);
				}
			}
			ui::EndTable();
		}

		void DrawRename(const Outfit& a_outfit)
		{
			auto& state = Get();
			if (a_outfit.name != state.selectedName)
				LoadName(a_outfit.name);

			(void)ui::InputText("Name", state.nameBuffer.data(), state.nameBuffer.size());
			if (ui::IsItemDeactivatedAfterEdit())
				Wardrobe::Get().Rename(a_outfit.id, state.nameBuffer.data());

			// Typing needs a keyboard, so a controller gets ready-made names.
			if (ui::BeginCombo("Quick names", "Pick a name")) {
				for (const auto* name : kQuickNames) {
					if (ui::Selectable(name, a_outfit.name == name))
						Wardrobe::Get().Rename(a_outfit.id, name);
				}
				ui::EndCombo();
			}
		}

		void AskToDelete(const Outfit& a_outfit)
		{
			auto& state = Get();
			const auto body = std::format("Delete {}? Your clothes stay in your inventory.", a_outfit.name);
			const DMUI_DialogDescriptor dialog{
				.kind = DMUI_DIALOG_KIND_CONFIRM,
				.title = "Delete outfit",
				.body = body.c_str(),
				.acceptLabel = "Delete",
				.cancelLabel = "Cancel"
			};
			(void)state.deleteDialog.Open(state.client, dialog, [id = a_outfit.id](std::string_view) -> std::optional<std::string> {
				Wardrobe::Get().Remove(id);
				return std::nullopt;
			});
		}

		void DrawDetails(const View& a_view, const View::Entry& a_entry)
		{
			auto& wardrobe = Wardrobe::Get();
			const auto& outfit = a_entry.outfit;
			(void)Get().client.DrawSectionHeader(outfit.name.c_str());
			DrawRename(outfit);

			bool inCycle = outfit.inCycle;
			if (ui::Checkbox("Include in Next outfit", &inCycle))
				wardrobe.SetInCycle(outfit.id, inCycle);
			ui::Spacing();

			ui::BeginDisabled(a_view.inPowerArmor || a_view.worn.empty());
			if (ui::Button("Replace with what I'm wearing"))
				wardrobe.ReplaceWithCurrent(outfit.id);
			ui::EndDisabled();
			if (ui::Button("Move up"))
				wardrobe.Move(outfit.id, -1);
			ui::SameLine();
			if (ui::Button("Move down"))
				wardrobe.Move(outfit.id, 1);
			ui::SameLine();
			if (ui::Button("Delete"))
				AskToDelete(outfit);
		}

		void Draw()
		{
			auto& state = Get();
			state.drawn = true;
			state.deleteDialog.Poll();

			const auto view = Wardrobe::Get().GetView();
			if (!view->inGame) {
				Text("Load a save to use your outfits.", dmui::TextTone::kMuted);
				return;
			}

			DrawStatus(*view);
			DrawMainButtons(*view);
			ui::Spacing();
			DrawOutfitList(*view);

			// Jump to an outfit as soon as it is saved, ready to name.
			const bool saved = view->newest != state.newest;
			state.newest = view->newest;
			for (const auto& entry : view->outfits) {
				if (saved && entry.outfit.id == view->newest)
					Select(entry);
			}
			const auto found = std::ranges::find_if(view->outfits, [&](const auto& a_entry) { return a_entry.outfit.id == state.selected; });
			const auto* highlighted = found != view->outfits.end() ? &*found : nullptr;
			ui::Spacing();
			DrawPieceLists(*view, highlighted);
			if (highlighted) {
				ui::Spacing();
				DrawDetails(*view, *highlighted);
			}
		}

		void Notify(Tone a_tone, const std::string& a_text)
		{
			const auto severity = a_tone == Tone::kSuccess ? DMUI_STATUS_SEVERITY_SUCCESS :
			                      a_tone == Tone::kWarning ? DMUI_STATUS_SEVERITY_WARNING :
			                                                 DMUI_STATUS_SEVERITY_ERROR;
			(void)Get().client.PostNotification(severity, a_text.c_str(), 3000);
		}

		void AddHotkey(const char* a_id, const char* a_name, void (*a_action)())
		{
			auto& client = Get().client;
			// Unbound by default: every key is taken in someone's load order.
			if (!client.AddHotkeyAction(
					a_id, a_name, "none", [a_action](bool a_pressed) {
						if (a_pressed)
							a_action();
					},
					DMUI_HOTKEY_CONTEXT_GAMEPLAY_UNOBSTRUCTED))
				REX::ERROR("Hotkey {} was refused: {}", a_id, DMUI_ResultToString(client.LastResult()));
		}
	}

	void Register()
	{
		auto& state = Get();
		auto& client = state.client;
		if (!client.Connect()) {
			REX::ERROR("DearModdingUI is missing or too old ({}); there is no menu", DMUI_ResultToString(client.LastResult()));
			return;
		}
		(void)client.AddCategory({ .id = "wardrobe", .displayName = "Easy Loadout", .iconName = "coat-hanger" });
		const auto page = client.AddPage(
			{ .id = "outfits",
				.displayName = "Outfits",
				.categoryId = "wardrobe",
				.summary = "Save what you're wearing and swap outfits with one press.",
				.iconName = "coat-hanger" },
			[] { Draw(); });
		if (!page) {
			REX::ERROR("The Outfits page was refused: {}", DMUI_ResultToString(client.LastResult()));
			return;
		}
		state.page = *page;
		if (!client.AddFrameObserver([] { Wardrobe::Get().Tick(Get().drawn.exchange(false)); }))
			REX::ERROR("The frame observer was refused: {}", DMUI_ResultToString(client.LastResult()));
		AddHotkey("wardrobe.open", "Open Easy Loadout", [] { (void)Get().client.SelectPage(Get().page); });
		AddHotkey("wardrobe.next", "Next outfit", [] { Wardrobe::Get().WearNext(); });
		Wardrobe::Get().SetNotify(Notify);
		REX::INFO("Connected to DearModdingUI");
	}
}
