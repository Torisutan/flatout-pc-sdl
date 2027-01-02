// The options that only the port has: how the picture looks and how often it is drawn. They are lines such as "distance = 2" in Savegame/port.cfg, the dialog of the settings
// changes them, and variables such as FLATOUT_DISTANCE go before the file. Nothing in the simulation may depend on them.
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "OptionList.h"
#include "Port.h"

const PortOption g_portOptions[NUM_PORT_OPTIONS] =
{
	{ "distance", "Draw distance", 1, 1.5f, 4, { { 0.5f, "Half" }, { 1, "Original" }, { 1.5f, "1.5x" }, { 2, "2x" }, { 3, "3x" }, { 4, "4x" } } },
	{ "shadows", "Car shadows", 256, 512, 1024, { { 0, "Off" }, { 256, "Original" }, { 512, "Sharp" }, { 1024, "Very sharp" } } },
	{ "smooth", "Motion", 1, 1, 1, { { 1, "Smooth" }, { 0, "Original" } } },
	{ "limit", "Pictures per second", 0, 0, 0, { { 0, "As the screen" }, { 30, "30" }, { 40, "40" }, { 50, "50" }, { 60, "60" }, { 75, "75" }, { 90, "90" }, { 120, "120" }, { 144, "144" },
		{ 165, "165" }, { 240, "240" }, { -1, "No limit" } } },
	{ "vsync", "Vertical sync", 1, 1, 1, { { 1, "On" }, { 0, "Off" } } },
	{ "renderer", "Renderer", 0, 0, 0, { { 0, "Automatic" }, { 3.3f, "OpenGL 3.3" }, { 1, "Vulkan" }, { 2, "Path tracing (noisy)" } } },
	{ "scale", "Drawn size", 1, 0, 0, { { 0, "Automatic" }, { 0.5f, "1/2" }, { 0.67f, "2/3" }, { 1, "As the screen" }, { 2, "2x2" } } },
	{ "upscaler", "Upscaling", 3, 3, 3, { { 3, "FSR 3.1" }, { 4, "FSR 4 (RX 7000 or newer)" } } },
	{ "pieces", "Flying pieces", 0, 600, 2400, { { 0, "Off" }, { 600, "Some" }, { 2400, "Many" } } },
	{ "dynamic", "Dynamic shadows", 0, 1, 1, { { 0, "Off" }, { 1, "On" } } },
	{ "reflections", "Reflections", 0, 0, 2, { { 0, "Original" }, { 1, "Surroundings" }, { 2, "Also on the ground" } } },
	{ "occlusion", "Darker corners", 0, 0, 1, { { 0, "Off" }, { 1, "On" } } },
	{ "edges", "Smoke and dust", 0, 0, 1, { { 0, "Original" }, { 1, "Soft edges" } } },
	{ "glow", "Bright light", 0, 0, 1, { { 0, "Original" }, { 1, "Glowing" } } },
	{ "relief", "Rough surfaces", 0, 1, 3, { { 0, "Original" }, { 1, "With depth" }, { 2, "Deep" }, { 3, "Deep, with ruts" } } },
	{ "materials", "Materials", 0, 1, 1, { { 0, "Original" }, { 1, "Realistic" } } },
	{ "light", "Light", 0, 0, 2, { { 0, "Original" }, { 1, "Realistic" }, { 2, "Realistic, by place" } } },
	{ "lamps", "Brake lights and fire", 0, 1, 1, { { 0, "Original" }, { 1, "Light the surroundings" } } },
	{ "calm", "Flicker", 0, 0, 1, { { 0, "Original" }, { 1, "Smoothed over time" } } },
	{ "air", "Air", 0, 0, 2, { { 0, "Original" }, { 1, "Sunbeams" }, { 2, "Sunbeams, clouds" } } },
	{ "weather", "Weather", 0, 1, 1, { { 0, "Original" }, { 1, "Snow in winter" }, { 2, "Snow and rain" } } },
	{ "dirt", "Dirty cars", 0, 1, 1, { { 0, "Off" }, { 1, "On" } } },
	{ "daylight", "Time of day", 0, 0, 0, { { 0, "Original" }, { 1, "Another" }, { 2, "Other clouds" }, { 3, "Changes each race" } } },
};
// English, French, German, Italian, Spanish, Czech, Polish and Hungarian. The font of the dialog has the letters of western Europe, others are without their accents
static const char *const s_texts[][8] =
{
	{ "Path tracing (noisy)", "Path tracing (bruité)", "Path Tracing (verrauscht)", "Path tracing (rumoroso)", "Path tracing (con ruido)", "Path tracing (zasumený)", "Path tracing (zaszumiony)", "Path tracing (zajos)" },
	{ "Picture", "Image", "Bild", "Immagine", "Imagen", "Obraz", "Obraz", "Kép" },
	{ "Effects", "Effets", "Effekte", "Effetti", "Efectos", "Efekty", "Efekty", "Effektek" },
	{ "Back", "Retour", "Zurück", "Indietro", "Volver", "Zpet", "Wstecz", "Vissza" },
	{ "Draw distance", "Distance de vue", "Sichtweite", "Distanza visiva", "Distancia de visión", "Dohlednost", "Zasieg widzenia", "Látótávolság" },
	{ "Car shadows", "Ombres des voitures", "Schatten der Autos", "Ombre delle auto", "Sombras de los coches", "Stíny aut", "Cienie aut", "Autók árnyéka" },
	{ "Motion", "Mouvement", "Bewegung", "Movimento", "Movimiento", "Pohyb", "Ruch", "Mozgás" },
	{ "Pictures per second", "Images par seconde", "Bilder pro Sekunde", "Immagini al secondo", "Imágenes por segundo", "Snímky za sekundu", "Klatki na sekunde", "Képkocka/mp" },
	{ "Vertical sync", "Synchro verticale", "Vertikale Synchronisation", "Sincronia verticale", "Sincronización vertical", "Vertikální synchronizace", "Synchronizacja pionowa", "Függoleges szinkron" },
	{ "Half", "Moitié", "Halb", "Metà", "Mitad", "Polovicní", "Polowa", "Fele" },
	{ "Original", "Original", "Original", "Originale", "Original", "Puvodní", "Oryginalny", "Eredeti" },
	{ "Off", "Non", "Aus", "No", "No", "Vypnuto", "Wyl.", "Ki" },
	{ "On", "Oui", "An", "Sì", "Sí", "Zapnuto", "Wl.", "Be" },
	{ "Sharp", "Nettes", "Scharf", "Nitide", "Nítidas", "Ostré", "Ostre", "Éles" },
	{ "Very sharp", "Très nettes", "Sehr scharf", "Molto nitide", "Muy nítidas", "Velmi ostré", "Bardzo ostre", "Nagyon éles" },
	{ "Smooth", "Fluide", "Flüssig", "Fluido", "Fluido", "Plynulý", "Plynny", "Folyamatos" },
	{ "As the screen", "Comme l'écran", "Wie der Bildschirm", "Come lo schermo", "Como la pantalla", "Podle obrazovky", "Jak ekran", "Mint a képernyo" },
	{ "Drawn size", "Taille du rendu", "Gezeichnete Größe", "Dimensione disegnata", "Tamaño de dibujo", "Velikost kreslení", "Rozmiar rysowania", "Rajzolt méret" },
	{ "Upscaling", "Mise à l'échelle", "Hochskalierung", "Upscaling", "Escalado", "Zvetšení obrazu", "Skalowanie obrazu", "Felskálázás" },
	{ "FSR 4 (RX 7000 or newer)", "FSR 4 (dès RX 7000)", "FSR 4 (ab RX 7000)", "FSR 4 (da RX 7000)", "FSR 4 (desde RX 7000)", "FSR 4 (od RX 7000)", "FSR 4 (od RX 7000)", "FSR 4 (RX 7000-tól)" },
	{ "Automatic", "Automatique", "Automatisch", "Automatico", "Automático", "Automaticky", "Automatyczny", "Automatikus" },
	{ "Renderer", "Moteur graphique", "Renderer", "Motore grafico", "Motor gráfico", "Vykreslování", "Renderowanie", "Megjelenítés" },
	{ "Flying pieces", "Débris volants", "Fliegende Teile", "Detriti volanti", "Restos voladores", "Létající úlomky", "Latajace odlamki", "Repülo törmelék" },
	{ "Some", "Quelques-uns", "Einige", "Alcuni", "Algunos", "Nekteré", "Kilka", "Kevés" },
	{ "Many", "Beaucoup", "Viele", "Molti", "Muchos", "Mnoho", "Duzo", "Sok" },
	{ "Dynamic shadows", "Ombres dynamiques", "Dynamische Schatten", "Ombre dinamiche", "Sombras dinámicas", "Dynamické stíny", "Dynamiczne cienie", "Dinamikus árnyékok" },
	{ "Reflections", "Reflets", "Spiegelungen", "Riflessi", "Reflejos", "Odrazy", "Odbicia", "Tükrözodés" },
	{ "Surroundings", "Environs", "Umgebung", "Dintorni", "Entorno", "Okolí", "Otoczenie", "Környezet" },
	{ "Also on the ground", "Aussi au sol", "Auch am Boden", "Anche a terra", "También en el suelo", "Také na zemi", "Takze na ziemi", "A talajon is" },
	{ "Darker corners", "Coins assombris", "Dunklere Ecken", "Angoli più scuri", "Rincones más oscuros", "Tmavší kouty", "Ciemniejsze katy", "Sötétebb sarkok" },
	{ "Smoke and dust", "Fumée et poussière", "Rauch und Staub", "Fumo e polvere", "Humo y polvo", "Kour a prach", "Dym i kurz", "Füst és por" },
	{ "Soft edges", "Bords doux", "Weiche Ränder", "Bordi morbidi", "Bordes suaves", "Mekké okraje", "Miekkie brzegi", "Lágy szélek" },
	{ "Bright light", "Lumière vive", "Helles Licht", "Luce intensa", "Luz intensa", "Jasné svetlo", "Jasne swiatlo", "Eros fény" },
	{ "Glowing", "Éclatante", "Leuchtend", "Brillante", "Resplandeciente", "Zárivé", "Swiecace", "Ragyogó" },
	{ "Rough surfaces", "Surfaces rugueuses", "Raue Flächen", "Superfici ruvide", "Superficies rugosas", "Hrubé povrchy", "Szorstkie podloza", "Durva felületek" },
	{ "With depth", "En relief", "Mit Tiefe", "In rilievo", "Con relieve", "S hloubkou", "Z glebia", "Domború" },
	{ "Deep", "Profond", "Tief", "Profondo", "Profundo", "Hluboký", "Gleboko", "Mély" },
	{ "Deep, with ruts", "Profond, ornières", "Tief, mit Spuren", "Profondo, solchi", "Profundo, rodadas", "Hluboký, koleje", "Gleboko, koleiny", "Mély, keréknyomok" },
	{ "Materials", "Matériaux", "Materialien", "Materiali", "Materiales", "Materiály", "Materialy", "Anyagok" },
	{ "Realistic", "Réalistes", "Realistisch", "Realistici", "Realistas", "Realistické", "Realistyczne", "Valósághu" },
	{ "Light", "Lumière", "Licht", "Luce", "Luz", "Svetlo", "Swiatlo", "Fény" },
	{ "Brake lights and fire", "Feux stop et flammes", "Bremslichter und Feuer", "Luci dei freni e fuoco", "Luces de freno y fuego", "Brzdová svetla a ohen", "Swiatla stopu i ogien", "Féklámpák és tuz" },
	{ "Light the surroundings", "Éclairent les environs", "Beleuchten die Umgebung", "Illuminano i dintorni", "Iluminan el entorno", "Osvetlují okolí", "Oswietlaja otoczenie", "Megvilágítják a környezetet" },
	{ "Flicker", "Scintillement", "Flimmern", "Sfarfallio", "Parpadeo", "Blikání", "Migotanie", "Vibrálás" },
	{ "Smoothed over time", "Lissé dans le temps", "Über die Zeit geglättet", "Attenuato nel tempo", "Suavizado en el tiempo", "Vyhlazené v case", "Wygladzone w czasie", "Idoben simitott" },
	{ "Air", "Air", "Luft", "Aria", "Aire", "Vzduch", "Powietrze", "Levego" },
	{ "Sunbeams", "Rayons de soleil", "Sonnenstrahlen", "Raggi di sole", "Rayos de sol", "Slunecní paprsky", "Promienie slonca", "Napsugarak" },
	{ "Sunbeams, clouds", "Rayons, nuages", "Sonne und Wolken", "Raggi e nuvole", "Rayos y nubes", "Paprsky a mraky", "Promienie i chmury", "Sugarak, felhok" },
	{ "Weather", "Météo", "Wetter", "Meteo", "Clima", "Pocasí", "Pogoda", "Idojárás" },
	{ "Snow in winter", "Neige en hiver", "Schnee im Winter", "Neve d'inverno", "Nieve en invierno", "Sníh v zime", "Snieg zima", "Hó télen" },
	{ "Snow and rain", "Neige et pluie", "Schnee und Regen", "Neve e pioggia", "Nieve y lluvia", "Sníh a dést", "Snieg i deszcz", "Hó és eso" },
	{ "Realistic, by place", "Selon le lieu", "Je nach Ort", "Secondo il luogo", "Según el lugar", "Podle místa", "Zalezne od miejsca", "Hely szerint" },
	{ "Time of day", "Moment du jour", "Tageszeit", "Ora del giorno", "Hora del día", "Denní doba", "Pora dnia", "Napszak" },
	{ "Another", "Autre", "Andere", "Altra", "Otra", "Jiná", "Inna", "Másik" },
	{ "Other clouds", "Autres nuages", "Andere Wolken", "Altre nuvole", "Otras nubes", "Jiné mraky", "Inne chmury", "Más felhok" },
	{ "Changes each race", "Change à chaque course", "Jedes Rennen anders", "Cambia ogni gara", "Cambia cada carrera", "Kazdý závod jiná", "Inna co wyscig", "Futamonként más" },
	{ "Dirty cars", "Voitures sales", "Schmutzige Autos", "Auto sporche", "Coches sucios", "Spinavá auta", "Brudne auta", "Koszos autók" },
	{ "No limit", "Sans limite", "Unbegrenzt", "Senza limite", "Sin límite", "Bez omezení", "Bez limitu", "Korlátlan" },
	{ "Join by address", "Rejoindre par adresse", "Über Adresse beitreten", "Entra con indirizzo", "Unirse por dirección", "Pripojit k adrese", "Dolacz po adresie", "Csatlakozás címmel" },
	{ "This is not a valid address.", "Cette adresse n'est pas valide.", "Das ist keine gültige Adresse.", "Indirizzo non valido.", "La dirección no es válida.", "Neplatná adresa.", "Nieprawidlowy adres.", "Érvénytelen cím." },
	{ "Internet games", "Parties sur Internet", "Internetspiele", "Partite su Internet", "Partidas en Internet", "Hry na internetu", "Gry w internecie", "Internetes játékok" },
	{ "The code does not belong to the game at this address.", "Le code ne correspond pas à la partie à cette adresse.", "Der Code gehört nicht zum Spiel an dieser Adresse.", "Il codice non appartiene alla partita a questo indirizzo.",
		"El código no corresponde a la partida de esta dirección.", "Kód nepatri ke hre na této adrese.", "Kod nie nalezy do gry pod tym adresem.", "A kód nem az ezen a címen lévo játékhoz tartozik." },
	{ "The server with the list of internet games does not answer.", "Le serveur de la liste des parties sur Internet ne répond pas.", "Der Server mit der Liste der Internetspiele antwortet nicht.",
		"Il server con la lista delle partite su Internet non risponde.", "El servidor con la lista de partidas en Internet no responde.", "Server se seznamem her na internetu neodpovídá.", "Serwer z lista gier w internecie nie odpowiada.", "Az internetes játékok szervere nem válaszol." },
	{ "Encrypted", "Chiffré", "Verschlüsselt", "Cifrato", "Cifrado", "Sifrováno", "Szyfrowane", "Titkosított" },
	{ "Add bot", "Ajouter un bot", "Bot dazu", "Aggiungi bot", "Añadir bot", "Pridat bota", "Dodaj bota", "Bot hozzáadása" },
	{ "Remove bot", "Enlever un bot", "Bot entfernen", "Togli bot", "Quitar bot", "Odebrat bota", "Usun bota", "Bot elvétele" },
	{ "Internet", "Internet", "Internet", "Internet", "Internet", "Internet", "Internet", "Internet" },
};
const char *TranslateOption(const char *text, int language)
{
	static const int columns[] = { 0, 1, 2, 3, 4, 0, 5, 0, 6, 7 };		// by the numbers of the game. The font has no Russian letters
	for (const auto &row : s_texts)
	{
		if (!strcmp(row[0], text))
			return row[language >= 0 && language < 10 ? columns[language] : 0];
	}
	return text;
}

static float s_values[NUM_PORT_OPTIONS];
static char s_address[80], s_server[100], s_startServer[100];
static bool s_hasStartServer;
static bool s_read;

static std::string GetFileName() { return FindPath((GetFolderOf("Savegame") + "Savegame/port.cfg").c_str()); }

bool PortIsWeakComputer() { return PortGetStrength() == COMPUTER_WEAK; }
bool PortWantsBestPicture() { return !IsReplay() && !PortIsWeakComputer(); }

bool PortGetDesktopSize(int *width, int *height)
{
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
		return false;
	const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
	if (mode)
	{
		*width = (int)lroundf(mode->w * mode->pixel_density);
		*height = (int)lroundf(mode->h * mode->pixel_density);
	}
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return mode != NULL;
}

static void ReadChosen(FILE *file, bool *isChosen)
{
	char line[200], name[32];
	float value;
	while (fgets(line, sizeof(line), file))
	{
		if (sscanf(line, " address = %79[]0-9A-Za-z.:[%#-]", s_address) == 1)
			continue;
		if (sscanf(line, " server = %99[][0-9A-Za-z.:%#-]", s_server) == 1)
			continue;
		if (sscanf(line, " %31[a-z] = %f", name, &value) != 2 || !(value >= -1.0f && value <= 100000.0f))
			continue;
		for (int i = 0; i < NUM_PORT_OPTIONS; i++)
		{
			if (strcmp(name, g_portOptions[i].m_name))
				continue;
			s_values[i] = value;
			isChosen[i] = true;
		}
	}
}

static void ReadOptions()
{
	if (s_read)
		return;
	s_read = true;
	bool isChosen[NUM_PORT_OPTIONS] = {};
	if (FILE *file = IsReplay() ? NULL : fopen(GetFileName().c_str(), "r"))
	{
		ReadChosen(file, isChosen);
		fclose(file);
	}
	for (int i = 0; i < NUM_PORT_OPTIONS; i++)
	{
		if (isChosen[i])
			continue;
		const PortOption &option = g_portOptions[i];
		const int strength = IsReplay() ? COMPUTER_WEAK : PortGetStrength();		// takes a moment, so not when all is chosen
		s_values[i] = strength == COMPUTER_STRONG ? option.m_best : strength == COMPUTER_MIDDLE ? option.m_middle : option.m_standard;
	}
}

float GetSavedOption(int option)
{
	ReadOptions();
	return s_values[option];
}

// What the environment says instead, such as FLATOUT_GLOW=0. Read once: options are asked for thousands of times in each picture
struct GivenOptions
{
	GivenOptions()
	{
		for (int i = 0; i < NUM_PORT_OPTIONS; i++)
		{
			std::string name = "FLATOUT_";
			for (const char *c = g_portOptions[i].m_name; *c; c++)
				name += (char)toupper(*c);
			const char *text = getenv(name.c_str());
			m_isGiven[i] = text && *text;
			m_values[i] = m_isGiven[i] ? (float)atof(text) : 0.0f;
		}
	}
	bool m_isGiven[NUM_PORT_OPTIONS];
	float m_values[NUM_PORT_OPTIONS];
};

float GetPortOption(int option)
{
	static const GivenOptions given;
	return given.m_isGiven[option] ? given.m_values[option] : GetSavedOption(option);
}

static void WriteOptions();

void SaveOptions(const float *values)
{
	ReadOptions();
	if (std::equal(values, values + NUM_PORT_OPTIONS, s_values))
		return;
	std::copy(values, values + NUM_PORT_OPTIONS, s_values);
	WriteOptions();
}

const char *GetSavedAddress()
{
	ReadOptions();
	return s_address;
}

const char *GetServer()
{
	ReadOptions();
	return IsReplay() ? "" : s_hasStartServer ? s_startServer : s_server;
}

void SetServer(const char *text)
{
	snprintf(s_startServer, sizeof(s_startServer), "%s", text);
	s_hasStartServer = true;
}

void SaveAddress(const char *text)
{
	ReadOptions();
	if (!strcmp(text, s_address))
		return;
	snprintf(s_address, sizeof(s_address), "%s", text);
	WriteOptions();
}

static void WriteOptions()
{
	std::string name = GetFileName();
	FILE *file = fopen(name.c_str(), "w");
	bool written = file != NULL;
	for (int i = 0; i < NUM_PORT_OPTIONS && file; i++)
		written &= fprintf(file, "%s = %g\n", g_portOptions[i].m_name, s_values[i]) > 0;
	if (file && s_address[0])
		written &= fprintf(file, "address = %s\n", s_address) > 0;
	if (file)
		written &= fprintf(file, "server = %s\n", s_server) > 0;
	if (file)
		written &= fclose(file) == 0;
	if (!written)
		fprintf(stderr, "cannot write %s\n", name.c_str());
}
