// The dialog with the settings of display and sound. The game fills and handles it as a dialog of Windows, here are the parts of Windows for it:
// items that keep their content, shown as a list that keys, the mouse and a gamepad can use.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include <windows.h>
#include <commctrl.h>
#include "OptionList.h"
#include "Port.h"
#include "Window.h"

namespace
{
enum { LANGUAGE = 1011, PICTURE = 3000, EFFECTS, BACK, FIRST_OPTION = 3100, FIRST_OPTION_LABEL = 3200 };
enum Kind { TITLE, CHOICE, SLIDER, CHECK, BUTTON };

struct Row
{
	int m_id;			// of the item
	int m_labelId;		// of the item with its name
	Kind m_kind;
	int m_y;
};
// Items of the dialog 101 of the game. Those are left out that mean nothing here: the display adapter, the refresh rate, the type of speakers and hardware sound
const std::vector<Row> s_settings =
{
	{ LANGUAGE, 1037, CHOICE, 74 },
	{ 0, 1113, TITLE, 108 }, { 1001, 1115, CHOICE, 134 }, { 1013, 1027, CHOICE, 160 }, { 1085, 1116, SLIDER, 186 }, { 1003, 1003, CHECK, 212 },
	{ 0, 1118, TITLE, 250 }, { 1010, 1121, CHOICE, 276 }, { 1101, 1120, CHOICE, 302 }, { 1028, 1033, CHOICE, 328 },
	{ PICTURE, PICTURE, BUTTON, 356 }, { EFFECTS, EFFECTS, BUTTON, 380 }, { 1, 1, BUTTON, 414 }, { 2, 2, BUTTON, 440 }
};
// Two more pages have the options of the port, which the game does not know. The effects begin with OPTION_PIECES
std::vector<Row> MakePortRows(int title, int begin, int end)
{
	std::vector<Row> rows = { { 0, title, TITLE, 74 } };
	const int first = 100, step = std::min(24, 336 / (end - begin));
	int y = first;
	for (int i = begin; i < end; i++)
	{
#ifndef _WIN32
		if (i == OPTION_UPSCALER)		// nothing to choose there
			continue;
#endif
		rows.push_back({ FIRST_OPTION + i, FIRST_OPTION_LABEL + i, CHOICE, y });
		y += step;
	}
	rows.push_back({ BACK, BACK, BUTTON, y + 8 });
	return rows;
}
const std::vector<Row> s_picture = MakePortRows(PICTURE, 0, OPTION_PIECES), s_effects = MakePortRows(EFFECTS, OPTION_PIECES, NUM_PORT_OPTIONS);
const int ROW_HEIGHT = 24, WIDTH = 640, HEIGHT = 480, LEFT = 40, VALUE = 300, RIGHT = WIDTH - 40;

struct Entry
{
	std::string m_text;
	LPARAM m_data;
};
struct Item : HWND__
{
	Item() : HWND__() {}
	int m_id = 0;
	std::string m_text;
	std::vector<Entry> m_entries;
	int m_selected = -1;		// of a choice, position of a slider, state of a check box
	int m_minimum = 0, m_maximum = 0;
};

struct Dialog : HWND__
{
	Dialog() : HWND__() { m_procedure = DefWindowProcA; }		// it only gets its icon that way
	std::vector<Item *> m_items;
	DLGPROC m_handler = NULL;
	INT_PTR m_result = 0;
	bool m_open = true, m_mouseMoved = false;
	float m_mouseX = -1, m_mouseY = 0;
	int m_row = 0;
	const std::vector<Row> *m_rows = &s_settings;

	Item &GetItem(int id)
	{
		for (Item *item : m_items)
		{
			if (item->m_id == id)
				return *item;
		}
		Item *item = new Item;
		item->m_id = id;
		item->m_procedure = HandleItem;
		m_items.push_back(item);
		return *item;
	}
	bool IsUsable(int row)
	{
		const Row &entry = (*m_rows)[row];
		return entry.m_kind != TITLE && (entry.m_kind != CHOICE || GetItem(entry.m_id).m_entries.size() > 1);
	}
	// Where the row is, for the bar and the mouse. The rows may be closer than their usual height
	void GetPlace(int row, int &y, int &height)
	{
		const std::vector<Row> &rows = *m_rows;
		height = row + 1 < (int)rows.size() ? std::clamp(rows[row + 1].m_y - rows[row].m_y, 10, ROW_HEIGHT) : ROW_HEIGHT;
		y = rows[row].m_y + (ROW_HEIGHT - height) / 2;
	}
	void Move(int step)
	{
		do
			m_row = (m_row + step + (int)m_rows->size()) % (int)m_rows->size();
		while (!IsUsable(m_row));
	}
	void Show(const std::vector<Row> &rows, int id)
	{
		m_rows = &rows;
		m_row = 0;
		while ((*m_rows)[m_row].m_id != id)
			m_row++;
	}
	void Cancel()
	{
		if (m_rows != &s_settings)
			Show(s_settings, m_rows == &s_effects ? EFFECTS : PICTURE);
		else
			Send(WM_COMMAND, IDCANCEL, 0);
	}
	void FillOptions()
	{
		static const bool followsRays = PortCanFollowRays();
		Item &languages = GetItem(LANGUAGE);
		int language = languages.m_selected >= 0 ? (int)languages.m_entries[languages.m_selected].m_data : 0;
		GetItem(PICTURE).m_text = TranslateOption("Picture", language);
		GetItem(EFFECTS).m_text = TranslateOption("Effects", language);
		GetItem(BACK).m_text = TranslateOption("Back", language);
		for (int i = 0; i < NUM_PORT_OPTIONS; i++)
		{
			const PortOption &option = g_portOptions[i];
			Item &item = GetItem(FIRST_OPTION + i);
			GetItem(FIRST_OPTION_LABEL + i).m_text = TranslateOption(option.m_label, language);
			bool isNew = item.m_entries.empty();
			item.m_entries.clear();
			for (const PortChoice &choice : option.m_choices)
			{
				if (i == OPTION_RENDERER && choice.m_value == 2.0f && !followsRays)		// the last one, so the others keep their numbers
				{
					if (isNew && GetSavedOption(i) == 2.0f)		// the card is gone
						item.m_selected = 0;
					continue;
				}
				if (i == OPTION_UPSCALER && choice.m_value == 4.0f && !PortHasFsr4())		// the last one as well
				{
					if (isNew && GetSavedOption(i) == 4.0f)
						item.m_selected = 0;
					continue;
				}
				if (isNew && choice.m_value == GetSavedOption(i))
					item.m_selected = (int)item.m_entries.size();
				item.m_entries.push_back({ TranslateOption(choice.m_text, language), 0 });
			}
		}
	}
	// A value of the file that is not among the choices stays when nothing else was chosen
	void TakeOptions()
	{
		float values[NUM_PORT_OPTIONS];
		for (int i = 0; i < NUM_PORT_OPTIONS; i++)
		{
			int selected = GetItem(FIRST_OPTION + i).m_selected;
			values[i] = selected < 0 ? GetSavedOption(i) : g_portOptions[i].m_choices[selected].m_value;
		}
		SaveOptions(values);
	}
	void Send(UINT message, WPARAM wParam, LPARAM lParam) { m_handler(this, message, wParam, lParam); }
	void Change(int step)
	{
		const Row &row = (*m_rows)[m_row];
		Item &item = GetItem(row.m_id);
		if (row.m_kind == CHECK)
			item.m_selected = !item.m_selected;
		else if (row.m_kind == CHOICE && !item.m_entries.empty())
		{
			int count = (int)item.m_entries.size();
			item.m_selected = (std::max(item.m_selected, 0) + step + count) % count;
			if (item.m_id < PICTURE)
				Send(WM_COMMAND, MAKELONG(item.m_id, CBN_SELENDOK), (LPARAM)(HWND)&item);
			if (item.m_id == LANGUAGE)
				FillOptions();
		}
		else if (row.m_kind == SLIDER)
		{
			// The card only knows 1, 2, 4, 8 and 16
			item.m_selected = step > 0 ? std::min(item.m_selected * 2, item.m_maximum) : std::max(item.m_selected / 2, item.m_minimum);
			NMHDR header = { &item, (UINT_PTR)item.m_id, NM_RELEASEDCAPTURE };
			Send(WM_NOTIFY, item.m_id, (LPARAM)&header);
		}
	}
	void Press()
	{
		const Row &row = (*m_rows)[m_row];
		if (row.m_id == PICTURE)
			Show(s_picture, FIRST_OPTION);
		else if (row.m_id == EFFECTS)
			Show(s_effects, FIRST_OPTION + OPTION_PIECES);
		else if (row.m_id == BACK)
			Cancel();
		else if (row.m_kind == BUTTON)
			Send(WM_COMMAND, row.m_id, 0);
		else
			Change(1);
	}
	static LRESULT CALLBACK HandleItem(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};
Dialog *s_dialog;

LRESULT CALLBACK Dialog::HandleItem(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	Item &item = *(Item *)window;
	int count = (int)item.m_entries.size();
	switch (message)
	{
	case WM_SETTEXT:
		item.m_text = (const char *)lParam;
		return TRUE;
	case CB_RESETCONTENT:
		item.m_entries.clear();
		item.m_selected = -1;
		return 0;
	case CB_ADDSTRING:
		item.m_entries.push_back({ (const char *)lParam, 0 });
		return count;
	case CB_SETITEMDATA:
		if ((int)wParam >= 0 && (int)wParam < count)
			item.m_entries[wParam].m_data = lParam;
		return 0;
	case CB_GETITEMDATA:
		return (int)wParam >= 0 && (int)wParam < count ? item.m_entries[wParam].m_data : CB_ERR;
	case CB_SETCURSEL:
		return item.m_selected = (int)wParam < count ? (int)wParam : -1;
	case CB_GETCURSEL:
		return item.m_selected;
	case CB_SELECTSTRING:
		for (int i = 0; i < count; i++)
		{
			if (item.m_entries[i].m_text == (const char *)lParam)
				return item.m_selected = i;
		}
		return CB_ERR;
	case TBM_SETRANGE:
		item.m_minimum = LOWORD(lParam);
		item.m_maximum = HIWORD(lParam);
		return 0;
	case TBM_SETPOS:
		item.m_selected = (int)lParam;
		return 0;
	case BM_SETCHECK:
		item.m_selected = wParam == BST_CHECKED;
		return 0;
	case BM_GETCHECK: case TBM_GETPOS:
		return item.m_selected;
	}
	return 0;
}

// The font of SDL has the letters of western Europe. Others lose their accents
std::string ToText(const wchar_t *text)
{
	static const char plain[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
	std::string result;
	for (; *text; text++)
	{
		unsigned code = (unsigned short)*text;
		if (code >= 0x100 && code < 0x180)
			code = plain[code - 0x100];
		if (code < 0x80)
			result += (char)code;
		else if (code < 0x100)
		{
			result += (char)(0xC0 | code >> 6);
			result += (char)(0x80 | (code & 0x3F));
		}
		else
			result += '?';
	}
	return result;
}
size_t CountLetters(const std::string &text) { return std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }); }

struct Painter
{
	SDL_Renderer *m_renderer;

	void Fill(float x, float y, float width, float height, Uint32 color)
	{
		SDL_FRect rect = { x, y, width, height };
		SDL_SetRenderDrawColor(m_renderer, color >> 16, color >> 8 & 255, color & 255, 255);
		SDL_RenderFillRect(m_renderer, &rect);
	}
	// align: 0 left, 1 in the middle, 2 right. A text that does not fit is drawn smaller
	void Write(float x, float y, const std::string &text, Uint32 color, int align = 0, float size = 2, float space = 250)
	{
		float width = CountLetters(text) * 8 * size;
		if (width > space)
		{
			float smaller = size * space / width;
			y += (size - smaller) * 4;
			size = smaller;
			width = space;
		}
		SDL_SetRenderDrawColor(m_renderer, color >> 16, color >> 8 & 255, color & 255, 255);
		SDL_SetRenderScale(m_renderer, size, size);
		SDL_RenderDebugText(m_renderer, (x - width * align / 2) / size, y / size, text.c_str());
		SDL_SetRenderScale(m_renderer, 1, 1);
	}
};

void Draw(Painter &painter, Dialog &dialog)
{
	const Uint32 BACK = 0x1B1410, BAR = 0x5A3216, LINE = 0xD98A1F, NORMAL = 0xD8CFC4, DIM = 0x7F766C, BRIGHT = 0xFFFFFF;
	painter.Fill(0, 0, WIDTH, HEIGHT, BACK);
	painter.Write(LEFT, 20, "FLATOUT", LINE, 0, 4);
	painter.Fill(LEFT, 60, WIDTH - 2 * LEFT, 2, LINE);
	for (int i = 0; i < (int)dialog.m_rows->size(); i++)
	{
		const Row &row = (*dialog.m_rows)[i];
		Item &item = dialog.GetItem(row.m_id);
		std::string label = dialog.GetItem(row.m_labelId).m_text;
		bool active = i == dialog.m_row;
		float y = row.m_y + 4;
		if (row.m_kind == TITLE)
		{
			painter.Write(LEFT, y, label, LINE);
			painter.Fill(LEFT, row.m_y + ROW_HEIGHT - 2, WIDTH - 2 * LEFT, 1, LINE);
			continue;
		}
		if (active)
		{
			int top, height;
			dialog.GetPlace(i, top, height);
			painter.Fill(LEFT - 10, top, WIDTH - 2 * LEFT + 20, height, BAR);

		}
		Uint32 color = active ? BRIGHT : dialog.IsUsable(i) ? NORMAL : DIM;
		if (row.m_kind == BUTTON)
		{
			painter.Write(WIDTH / 2, y, label, color, 1);
			continue;
		}
		painter.Write(LEFT, y, label, color);
		std::string value;
		if (row.m_kind == CHECK)
			value = item.m_selected ? "[X]" : "[ ]";
		else if (row.m_kind == SLIDER)
			value = std::to_string(item.m_selected) + "x";
		else if (item.m_selected >= 0 && item.m_selected < (int)item.m_entries.size())
			value = item.m_entries[item.m_selected].m_text;
		painter.Write((VALUE + RIGHT) / 2, y, value, color, 1);
		if (active && row.m_kind != CHECK)
		{
			painter.Write(VALUE - 8, y, "<", LINE);
			painter.Write(RIGHT, y, ">", LINE, 2);
		}
	}
}

void Handle(Dialog &dialog, const SDL_Event &event)
{
	switch (event.type)
	{
	case SDL_EVENT_QUIT:
		dialog.Send(WM_COMMAND, IDCANCEL, 0);
		break;
	case SDL_EVENT_KEY_DOWN:
		switch (event.key.key)
		{
		case SDLK_UP: dialog.Move(-1); break;
		case SDLK_DOWN: case SDLK_TAB: dialog.Move(1); break;
		case SDLK_LEFT: dialog.Change(-1); break;
		case SDLK_RIGHT: dialog.Change(1); break;
		case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: dialog.Press(); break;
		case SDLK_ESCAPE: dialog.Cancel(); break;
		}
		break;
	case SDL_EVENT_GAMEPAD_ADDED:
		SDL_OpenGamepad(event.gdevice.which);
		break;
	case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		switch (event.gbutton.button)
		{
		case SDL_GAMEPAD_BUTTON_DPAD_UP: dialog.Move(-1); break;
		case SDL_GAMEPAD_BUTTON_DPAD_DOWN: dialog.Move(1); break;
		case SDL_GAMEPAD_BUTTON_DPAD_LEFT: dialog.Change(-1); break;
		case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: dialog.Change(1); break;
		case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: dialog.Press(); break;
		case SDL_GAMEPAD_BUTTON_EAST: dialog.Cancel(); break;
		}
		break;
	case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN:
	{
		bool pressed = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
		float x = pressed ? event.button.x : event.motion.x, y = pressed ? event.button.y : event.motion.y;
		// The window may open under the mouse, which must not take the row from Enter
		if (!pressed && !dialog.m_mouseMoved)
		{
			if (dialog.m_mouseX < 0)
			{
				dialog.m_mouseX = x;
				dialog.m_mouseY = y;
			}
			dialog.m_mouseMoved = fabsf(x - dialog.m_mouseX) + fabsf(y - dialog.m_mouseY) > 3;
			if (!dialog.m_mouseMoved)
				break;
		}
		for (int i = 0; i < (int)dialog.m_rows->size(); i++)
		{
			int top, height;
			dialog.GetPlace(i, top, height);
			if (y < top || y >= top + height || !dialog.IsUsable(i))
				continue;
			dialog.m_row = i;
			if (pressed && ((*dialog.m_rows)[i].m_kind == BUTTON || (*dialog.m_rows)[i].m_kind == CHECK))
				dialog.Press();
			else if (pressed)
				dialog.Change(x < (VALUE + RIGHT) / 2 ? -1 : 1);
			break;
		}
		break;
	}
	}
}
}

extern "C"
{
INT_PTR DialogBoxParamA(HINSTANCE, LPCSTR name, HWND, DLGPROC procedure, LPARAM parameter)
{
	// Without a picture it counts as confirmed with the settings that it would show
	if (name != MAKEINTRESOURCEA(101) || !HasPicture() || IsReplay() || PortHidesSettings())
		return IDOK;
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
		return IDOK;
	SDL_Window *window = NULL;
	Painter painter = {};
	if (!SDL_CreateWindowAndRenderer("FlatOut", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &painter.m_renderer))
	{
		fprintf(stderr, "no window for the settings: %s\n", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
		return IDOK;
	}
	SDL_SetRenderLogicalPresentation(painter.m_renderer, WIDTH, HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
	Dialog dialog;
	dialog.m_handler = procedure;
	s_dialog = &dialog;
	dialog.Send(WM_INITDIALOG, 0, parameter);
	dialog.FillOptions();
	dialog.Show(s_settings, IDOK);		// so that Enter starts the game
	while (dialog.m_open)
	{
		Draw(painter, dialog);
		SDL_RenderPresent(painter.m_renderer);
		SDL_Event event;
		if (!SDL_WaitEventTimeout(&event, 250))
			continue;
		do
		{
			SDL_ConvertEventToRenderCoordinates(painter.m_renderer, &event);
			Handle(dialog, event);
		}
		while (dialog.m_open && SDL_PollEvent(&event));
	}
	s_dialog = NULL;
	if (dialog.m_result == IDOK)
		dialog.TakeOptions();
	for (Item *item : dialog.m_items)
		delete item;
	SDL_DestroyRenderer(painter.m_renderer);
	SDL_DestroyWindow(window);
	SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
	SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
	return dialog.m_result;
}
BOOL EndDialog(HWND, INT_PTR result)
{
	if (s_dialog)
	{
		s_dialog->m_result = result;
		s_dialog->m_open = false;
	}
	return TRUE;
}
HWND GetDlgItem(HWND, int id) { return s_dialog ? &s_dialog->GetItem(id) : NULL; }
LRESULT SendDlgItemMessageA(HWND, int id, UINT message, WPARAM wParam, LPARAM lParam)
{
	return s_dialog ? Dialog::HandleItem(&s_dialog->GetItem(id), message, wParam, lParam) : 0;
}
LRESULT SendDlgItemMessageW(HWND dialog, int id, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message != WM_SETTEXT && message != CB_ADDSTRING && message != CB_SELECTSTRING)
		return SendDlgItemMessageA(dialog, id, message, wParam, lParam);
	return SendDlgItemMessageA(dialog, id, message, wParam, (LPARAM)ToText((const wchar_t *)lParam).c_str());
}

// The language of the desktop as the number that Windows has for it
LANGID GetUserDefaultLangID()
{
	static const struct { char m_name[3]; LANGID m_id; } languages[] = { { "en", 9 }, { "cs", 5 }, { "de", 7 }, { "es", 10 }, { "fr", 12 }, { "hu", 14 }, { "it", 16 },
		{ "pl", 21 }, { "ru", 25 } };
	LANGID result = 0x0409;
	if (!HasPicture() || IsReplay())
		return result;
	int count = 0;
	SDL_Locale **locales = SDL_GetPreferredLocales(&count);
	for (int i = 0; i < count && result == 0x0409; i++)
	{
		for (const auto &language : languages)
		{
			if (!strcmp(locales[i]->language, language.m_name))
			{
				SDL_free(locales);
				return 0x0400 | language.m_id;
			}
		}
	}
	SDL_free(locales);
	return result;
}
}
