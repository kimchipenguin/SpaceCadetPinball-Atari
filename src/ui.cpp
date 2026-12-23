// Port: modal dialogs drawn into the game screen with the game's message font.
// While one is open the game is paused; closing it puts back the pixels it covered.
#include "pch.h"
#include "ui.h"

#include "high_score.h"
#include "midi.h"
#include "options.h"
#include "pb.h"
#include "translations.h"
#include "plat.h"
#include "render.h"
#include "score.h"
#include "Sound.h"
#include "winmain.h"

namespace
{
	enum class Mode { None, Scores, Options, Message };

	Mode mode = Mode::None;
	bool dirty;
	int boxX, boxY, boxW, boxH;
	std::vector<uint8_t> saved;

	// Scores
	bool enterName;
	high_score_entry scoreEntry;

	// Options
	int optionRow;
	int playersAtOpen;

	// Message
	std::string msgTitle, msgText;

	const uint8_t ColBack = 0, ColFrame = 255;

	int LineHeight()
	{
		return score::msg_fontp ? score::msg_fontp->Height : 16;
	}

	int TextWidth(const char* text)
	{
		auto font = score::msg_fontp;
		if (!font)
			return 0;
		int width = 0;
		for (; *text; text++)
		{
			auto bmp = font->Chars[*text & 0x7f];
			if (bmp)
				width += bmp->Width + font->GapWidth;
		}
		return width;
	}

	// Draw text, clipped to maxRight. Returns the x after the text.
	int DrawText(int x, int y, const char* text, int maxRight)
	{
		auto font = score::msg_fontp;
		if (!font)
			return x;
		for (; *text; text++)
		{
			auto bmp = font->Chars[*text & 0x7f];
			if (!bmp)
				continue;
			if (x + bmp->Width > maxRight)
				break;
			gdrv::copy_bitmap_w_transparency(render::vscreen, bmp->Width, bmp->Height, x, y, bmp, 0, 0);
			x += bmp->Width + font->GapWidth;
		}
		return x;
	}

	void DrawCentered(int y, const char* text)
	{
		DrawText(boxX + (boxW - TextWidth(text)) / 2, y, text, boxX + boxW - 8);
	}

	void Fill(int x, int y, int w, int h, uint8_t colour)
	{
		gdrv::fill_bitmap(render::vscreen, w, h, x, y, colour);
	}

	void Open(Mode newMode, int width, int height)
	{
		auto vs = render::vscreen;
		if (mode != Mode::None)
		{
			// Put back the old box first.
			for (int y = 0; y < boxH; y++)
				memcpy(vs->BmpBufPtr1 + (boxY + y) * vs->Stride + boxX, &saved[y * boxW], boxW);
			gdrv::MarkDirty(vs, boxX, boxY, boxW, boxH);
		}
		else
		{
			Sound::Deactivate();
		}

		mode = newMode;
		boxW = std::min(width, vs->Width);
		boxH = std::min(height, vs->Height);
		boxX = (vs->Width - boxW) / 2;
		boxY = (vs->Height - boxH) / 2;
		saved.resize(boxW * boxH);
		for (int y = 0; y < boxH; y++)
			memcpy(&saved[y * boxW], vs->BmpBufPtr1 + (boxY + y) * vs->Stride + boxX, boxW);
		dirty = true;
	}

	void Close()
	{
		if (mode == Mode::None)
			return;
		auto vs = render::vscreen;
		for (int y = 0; y < boxH; y++)
			memcpy(vs->BmpBufPtr1 + (boxY + y) * vs->Stride + boxX, &saved[y * boxW], boxW);
		gdrv::MarkDirty(vs, boxX, boxY, boxW, boxH);
		mode = Mode::None;
		saved.clear();
		if (!winmain::single_step)
			Sound::Activate();
	}

	void DrawBox()
	{
		Fill(boxX, boxY, boxW, boxH, ColFrame);
		Fill(boxX + 2, boxY + 2, boxW - 4, boxH - 4, ColBack);
	}

	void DrawScores()
	{
		DrawBox();
		auto lh = LineHeight();
		DrawCentered(boxY + 6, pb::get_rc_string(Msg::HIGHSCORES_Caption));
		int y = boxY + 6 + lh + 8;
		int colRank = boxX + 12, colName = boxX + 50, colScore = boxX + boxW - 150;
		DrawText(colRank, y, "#", colName);
		DrawText(colName, y, pb::get_rc_string(Msg::HIGHSCORES_Name), colScore);
		DrawText(colScore, y, pb::get_rc_string(Msg::HIGHSCORES_Score), boxX + boxW - 8);
		y += lh + 4;

		char buf[48];
		for (int offset = 0, row = 0; row < 5; row++, y += lh)
		{
			snprintf(buf, sizeof buf, "%d", row + 1);
			DrawText(colRank, y, buf, colName);
			const high_score_struct* entry = &high_score::highscore_table[row + offset];
			if (enterName && scoreEntry.Position == row)
			{
				offset = -1;
				snprintf(buf, sizeof buf, "%s_", scoreEntry.Entry.Name);
				DrawText(colName, y, buf, colScore - 8);
				score::string_format(scoreEntry.Entry.Score, buf);
			}
			else
			{
				DrawText(colName, y, entry->Name, colScore - 8);
				if (entry->Score >= 0)
					score::string_format(entry->Score, buf);
				else
					buf[0] = 0;
			}
			DrawText(colScore, y, buf, boxX + boxW - 8);
		}
		y += 6;
		DrawCentered(y, enterName ? "Type your name, Return" : "Return to go on");
	}

	const char* OptionNames[] = {"Players", "Sounds", "Stereo sound", "Music", "Music from", "Updates per second"};
	constexpr int OptionCount = 6;

	std::string OptionValue(int row)
	{
		auto& opt = options::Options;
		switch (row)
		{
		case 0: return std::to_string(opt.Players.V);
		case 1: return opt.Sounds.V ? "On" : "Off";
		case 2: return opt.SoundStereo.V ? "On" : "Off";
		case 3: return opt.Music.V ? "On" : "Off";
		case 4: return midi::UsesFile() ? "File" : "MIDI";
		case 5: return std::to_string(opt.UpdatesPerSecond.V);
		default: return "";
		}
	}

	void ChangeOption(int row, int dir)
	{
		auto& opt = options::Options;
		switch (row)
		{
		case 0:
			{
				int players = opt.Players.V + dir;
				if (players < 1)
					players = 4;
				if (players > 4)
					players = 1;
				options::toggle(static_cast<Menu1>(static_cast<int>(Menu1::OnePlayer) + players - 1));
				break;
			}
		case 1:
			options::toggle(Menu1::Sounds);
			break;
		case 2:
			options::toggle(Menu1::SoundStereo);
			break;
		case 3:
			options::toggle(Menu1::Music);
			break;
		case 4:
			// Only a choice when there is a PINBALL.WAV.
			if (midi::HasFile())
				midi::SetMidiOutput(midi::UsesFile());
			break;
		case 5:
			opt.UpdatesPerSecond = opt.UpdatesPerSecond.V == 60 ? 120 : 60;
			break;
		default:
			break;
		}
	}

	void DrawOptions()
	{
		DrawBox();
		auto lh = LineHeight();
		DrawCentered(boxY + 6, pb::get_rc_string(Msg::Menu1_Options));
		int y = boxY + 6 + lh + 8;
		for (int row = 0; row < OptionCount; row++, y += lh)
		{
			if (row == optionRow)
				DrawText(boxX + 10, y, ">", boxX + 30);
			DrawText(boxX + 30, y, OptionNames[row], boxX + boxW - 90);
			DrawText(boxX + boxW - 80, y, OptionValue(row).c_str(), boxX + boxW - 8);
		}
		y += 6;
		DrawCentered(y, "Cursor keys change, Esc ends");
	}

	void DrawMessage()
	{
		DrawBox();
		auto lh = LineHeight();
		DrawCentered(boxY + 6, msgTitle.c_str());
		int y = boxY + 6 + lh + 6;
		size_t start = 0;
		while (start <= msgText.size() && y + lh < boxY + boxH)
		{
			auto end = msgText.find('\n', start);
			if (end == std::string::npos)
				end = msgText.size();
			DrawText(boxX + 10, y, msgText.substr(start, end - start).c_str(), boxX + boxW - 8);
			y += lh;
			start = end + 1;
		}
	}
}

bool ui::Active()
{
	return mode != Mode::None;
}

void ui::Cancel()
{
	Close();
}

void ui::Click()
{
	if (mode == Mode::Message || (mode == Mode::Scores && !enterName))
		Close();
}

bool ui::HighScoresOpen()
{
	return mode == Mode::Scores;
}

void ui::Draw()
{
	if (mode == Mode::None || !dirty || !render::vscreen)
		return;
	dirty = false;
	switch (mode)
	{
	case Mode::Scores: DrawScores(); break;
	case Mode::Options: DrawOptions(); break;
	case Mode::Message: DrawMessage(); break;
	default: break;
	}
}

void ui::ShowOptions()
{
	if (!render::vscreen)
		return;
	optionRow = 0;
	playersAtOpen = options::Options.Players.V;
	auto lh = LineHeight();
	Open(Mode::Options, 380, 6 + lh + 8 + OptionCount * lh + 6 + lh + 8);
}

void ui::ShowMessage(const char* title, const char* message)
{
	if (!render::vscreen)
		return;
	msgTitle = title ? title : "";
	msgText = message ? message : "";
	int lines = 1 + static_cast<int>(std::count(msgText.begin(), msgText.end(), '\n'));
	auto lh = LineHeight();
	Open(Mode::Message, render::vscreen->Width - 40, std::min(6 + lh + 6 + lines * lh + 10, render::vscreen->Height));
}

void ui::ShowHighScores(const high_score_entry* entry)
{
	if (!render::vscreen)
		return;
	enterName = entry != nullptr;
	if (entry)
	{
		scoreEntry = *entry;
		scoreEntry.Entry.Name[sizeof scoreEntry.Entry.Name - 1] = 0;
	}
	auto lh = LineHeight();
	Open(Mode::Scores, 440, 6 + lh + 8 + lh + 4 + 5 * lh + 6 + lh + 8);
}

bool ui::HandleKey(const PlatEvent& ev)
{
	if (mode == Mode::None || ev.type != PlatEvent::KeyDown)
		return false;

	switch (mode)
	{
	case Mode::Scores:
		if (enterName)
		{
			auto name = scoreEntry.Entry.Name;
			auto len = strlen(name);
			if (ev.key == KEY_RETURN)
			{
				high_score::EnterName(scoreEntry);
				Close();
			}
			else if (ev.key == KEY_ESC)
			{
				Close();
			}
			else if (ev.key == KEY_BACKSPACE)
			{
				if (len)
					name[len - 1] = 0;
				dirty = true;
			}
			else if (ev.ascii >= 32 && ev.ascii < 127 && len < 20)
			{
				name[len] = static_cast<char>(ev.ascii);
				name[len + 1] = 0;
				dirty = true;
			}
		}
		else if (ev.key == KEY_RETURN || ev.key == KEY_ESC || ev.key == KEY_F7)
		{
			Close();
		}
		break;
	case Mode::Options:
		switch (ev.key)
		{
		case KEY_UP:
			optionRow = (optionRow + OptionCount - 1) % OptionCount;
			break;
		case KEY_DOWN:
			optionRow = (optionRow + 1) % OptionCount;
			break;
		case KEY_LEFT:
			ChangeOption(optionRow, -1);
			break;
		case KEY_RIGHT:
		case KEY_RETURN:
		case KEY_SPACE:
			ChangeOption(optionRow, 1);
			break;
		case KEY_ESC:
		case KEY_F8:
			{
				// A changed player count starts a new game, as in the original menu.
				Close();
				if (options::Options.Players.V != playersAtOpen)
					winmain::new_game();
				return true;
			}
		default:
			break;
		}
		dirty = true;
		break;
	case Mode::Message:
		Close();
		break;
	default:
		break;
	}

	// Keys must not leak into the game, but releases do (see winmain).
	return true;
}
