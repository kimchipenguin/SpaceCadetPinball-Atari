#pragma once
// Port: small modal dialogs drawn over the game, replacing the ImGui menus:
// high scores (with name entry), options and messages.

struct PlatEvent;
struct high_score_entry;

namespace ui
{
	bool Active();
	// Returns true when a dialog took the key.
	bool HandleKey(const PlatEvent& ev);
	// Draw the open dialog into the game screen (once, or after a change).
	void Draw();

	void ShowOptions();
	void ShowMessage(const char* title, const char* message);
	// entry == nullptr: just show the table.
	void ShowHighScores(const high_score_entry* entry);
	bool HighScoresOpen();
	// Closes an open dialog without doing anything (menu command chosen meanwhile).
	void Cancel();
	// Mouse click: closes a message or the score table, not the name entry.
	void Click();
}
