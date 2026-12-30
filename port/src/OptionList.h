// The options that only the port has. Its values are in GetPortOption of Port.h, this is for the dialog.
#ifndef PORT_OPTIONLIST_H
#define PORT_OPTIONLIST_H

#include <vector>

struct PortChoice
{
	float m_value;
	const char *m_text;
};
struct PortOption
{
	const char *m_name;		// in the file, and in capitals behind FLATOUT_ in the environment
	const char *m_label;
	float m_standard;		// that of the original, also for a replay
	float m_middle;			// where nothing was chosen yet: with the graphics of the processor (PortGetStrength)
	float m_best;			// and with a graphics card
	std::vector<PortChoice> m_choices;	// a file may have other values
};
extern const PortOption g_portOptions[];
float GetSavedOption(int option);	// without the environment
const char *TranslateOption(const char *text, int language);	// with the number that the game has for the language
void SaveOptions(const float *values);
const char *GetSavedAddress();	// the line "address = " of the file: the last game that was joined by its address
void SaveAddress(const char *text);
const char *GetServer();	// "server = " of the file or --server: where the list of internet games comes from, empty: from nowhere
void SetServer(const char *text);	// for this start

#endif
