// Full Tilt table launcher: shows every table found under "tables/" as a card and starts the game for it.
// Each table folder holds the table's .DAT (+ sound folder) and a table.ini:
//   [Table]  Name=  Game=  Data=ALIEN.DAT  Args=--table ALIEN.DAT  Preview=preview.bmp  Status=  Order=10
// Adding a new game later = adding a folder with a table.ini (the "library").
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "imgui.h"
#include "imgui_impl_sdl.h"
#include "imgui_impl_sdlrenderer.h"
#include "updater.h"
#include "vpx_tables.h"
#include "catalogue.h"
#include "../SpaceCadetPinball/ft_log.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;

#ifdef _WIN32
static HANDLE RunningGame = nullptr;
#else
static pid_t RunningGame = 0;
#endif

struct Table
{
	std::string Name, Game, Data, Args, Preview, Status, Engine;
	int Order = 100;
	fs::path Folder;
	SDL_Texture* Texture = nullptr;
	bool DataFound = false;
	long long HighScore = 0;
	std::string HighScoreName;
	bool Hidden = false;     // hidden from the library (right-click a card); see tables/library.ini
};

static std::string Trim(const std::string& s)
{
	auto b = s.find_first_not_of(" \t\r\n");
	auto e = s.find_last_not_of(" \t\r\n");
	return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

static Table ReadTable(const fs::path& folder)
{
	Table t;
	t.Folder = folder;
	t.Name = folder.filename().string();
	std::ifstream ini(folder / "table.ini");
	std::string line;
	while (std::getline(ini, line))
	{
		auto eq = line.find('=');
		if (eq == std::string::npos)
			continue;
		auto key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
		if (key == "Name") t.Name = value;
		else if (key == "Game") t.Game = value;
		else if (key == "Data") t.Data = value;
		else if (key == "Args") t.Args = value;
		else if (key == "Preview") t.Preview = value;
		else if (key == "Status") t.Status = value;
		else if (key == "Order") t.Order = std::atoi(value.c_str());
		else if (key == "Engine") t.Engine = value;
	}
	if (t.Data.empty())
		for (auto& entry : fs::directory_iterator(folder))
		{
			auto ext = entry.path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), ::toupper);
			if (ext == ".DAT")
				t.Data = entry.path().filename().string();
		}
	t.DataFound = !t.Data.empty() && fs::exists(folder / t.Data);
	return t;
}


// ---------------------------------------------------------------------------------------------------------------
// Importer: everything dropped into "Put game files here" (whole install folders are fine) is searched for table
// data (.DAT files with a PARTOUT header). Each table found is copied with its sound folder and icon into
// tables/<Folder>/, and gets a table.ini if it has none. Originals are left untouched.
// ---------------------------------------------------------------------------------------------------------------
struct KnownTable
{
	const char* Dat;
	const char* Folder;
	const char* Name;
	const char* Game;
	const char* Status;
	bool UseTableArg; // false = the engine's default table search (Space Cadet runs with its full original rules)
	int Order;
};

static const KnownTable KnownTables[] =
{
	{"ALIEN.DAT", "Alien", "Alien Daze", "Full Tilt! 2", "Playable - simple rules", true, 10},
	{"HERO.DAT", "Hero", "Captain Hero", "Full Tilt! 2", "Playable - simple rules", true, 20},
	{"MAD.DAT", "Mad", "Mad Scientist", "Full Tilt! 2", "Playable - simple rules", true, 30},
	{"CADET.DAT", "SpaceCadet", "Space Cadet", "Full Tilt! Pinball", "Playable - full original rules", false, 40},
	{"DRAGON.DAT", "DragonsKeep", "Dragon's Keep", "Full Tilt! Pinball", "Playable - full original rules", true, 50},
	{"PIRATES.DAT", "Skulduggery", "Skulduggery", "Full Tilt! Pinball", "Playable - full original rules", true, 60},
	{"NEWYORK.DAT", "NewYork", "New York", "Gottlieb 1976", "Playable - full original rules", true, 70},
	{"ADDAMS.DAT", "AddamsFamily", "The Addams Family", "Bally 1992", "Playable - the machine's own program", true, 80},
	{"TWILIGHT.DAT", "TwilightZone", "Twilight Zone", "Bally 1993", "Playable - the machine's own program", true, 90},
	{"GODZILLA.DAT", "Godzilla", "Godzilla", "Sega 1998", "Playable - the machine's own program", true, 97},
	{"MEDIEVAL.DAT", "MedievalMadness", "Medieval Madness", "Williams 1997", "Playable - the machine's own program, no sound yet", true, 92},
	{"CUEBALL.DAT", "CueBallWizard", "Cue Ball Wizard", "Gottlieb 1992", "Playable - the machine's own program, no sound yet", true, 98},
	{"SIMPSONS.DAT", "SimpsonsPinballParty", "The Simpsons Pinball Party", "Stern 2003", "Playable - the machine's own program", true, 95},
	{"PINBALL.DAT", "SpaceCadetWindows", "3D Pinball Space Cadet", "Windows XP Pinball", "Playable - full original rules", false, 45},
};

static std::string Upper(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
	return s;
}

static bool IsTableData(const fs::path& file)
{
	std::ifstream in(file, std::ios::binary);
	char header[8]{};
	in.read(header, 7);
	return std::strncmp(header, "PARTOUT", 7) == 0;
}

static bool SameContents(const fs::path& one, const fs::path& two)
{
	std::ifstream a(one, std::ios::binary), b(two, std::ios::binary);
	std::vector<char> x(1 << 16), y(1 << 16);
	while (a && b)
	{
		a.read(x.data(), x.size());
		b.read(y.data(), y.size());
		if (a.gcount() != b.gcount() || std::memcmp(x.data(), y.data(), static_cast<size_t>(a.gcount())) != 0)
			return false;
	}
	return a.eof() && b.eof();
}

// Full Tilt 1 icons say they use 257 colours, which image loaders reject; fix that in the copy.
static void CopyIcon(const fs::path& from, const fs::path& to)
{
	std::ifstream in(from, std::ios::binary);
	std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	if (data.size() > 54 && data[0] == 'B' && data[1] == 'M')
	{
		uint32_t used;
		std::memcpy(&used, &data[46], 4);
		if (used > 256)
		{
			used = 256;
			std::memcpy(&data[46], &used, 4);
			uint32_t important = 0;
			std::memcpy(&data[50], &important, 4);
		}
	}
	std::ofstream out(to, std::ios::binary);
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
}


// Addiction Pinball (Team17, 1998): its own engine and table format (LZPK-packed "table.dat" in Worms\ and Rally\).
// It can't run on the Full Tilt engine yet; the install is stored in tables\_AddictionPinball and each table gets a card
// (and a Music folder for its CD tracks) so it's ready when its engine is added.
static bool IsAddictionTable(const fs::path& file)
{
	std::ifstream in(file, std::ios::binary);
	char header[5]{};
	in.read(header, 4);
	return std::strncmp(header, "LZPK", 4) == 0;
}

static void ImportAddiction(const fs::path& installDir, const fs::path& tablesDir, std::string& report, int& imported)
{
	std::error_code ec;
	auto store = tablesDir / "_AddictionPinball";
	if (!fs::exists(store / "Pinball.exe", ec))
	{
		fs::copy(installDir, store, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
		report += (report.empty() ? "" : ", ") + std::string("Addiction Pinball");
		imported++;
	}
	struct { const char* folder; const char* sub; const char* name; int order; } addictionTables[] =
	{
		{"AddictionWorms", "Worms", "Worms Pinball", 200},
		{"AddictionRally", "Rally", "World Rally Fever", 210},
	};
	for (auto& a : addictionTables)
	{
		if (!fs::exists(store / a.sub / "table.dat", ec))
			continue;
		auto folder = tablesDir / a.folder;
		if (fs::exists(folder / "table.ini", ec))
			continue;
		fs::create_directories(folder, ec);
		std::ofstream ini(folder / "table.ini");
		ini << "[Table]\nName=" << a.name << "\nGame=Addiction Pinball\nData=../_AddictionPinball/" << a.sub
			<< "/table.dat\nEngine=addiction\nStatus=Not playable yet - needs its own engine\nOrder=" << a.order << "\n";
	}
}

// Marble Drop (Maxis South, 1997) is built on the same engine: all its .DAT files (core art and 150 level files) are
// PARTOUT files too, so without this check each level would become a table card. They are not tables. The install
// is stored in tables\_MarbleDrop (no card); the engine reads its marbles from there as ball styles.
// The install is recognised by its core art files (COREA.DAT / COREB.DAT, the files the engine reads the marbles
// from), not by the header text alone: matching one exact AppName string missed real installs, and then every
// level file became its own table card and the table library broke.
static bool HasMarbleDropCore(const fs::path& dir)
{
	std::error_code ec;
	if (dir.empty() || !fs::is_directory(dir, ec))
		return false;
	for (auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
	{
		auto name = Upper(entry.path().filename().string());
		if (name == "COREA.DAT" || name == "COREB.DAT")
			return true;
	}
	return false;
}

// Folder that holds COREA/COREB for a Marble Drop file (its own folder or the one above, for level subfolders)
static fs::path MarbleDropRoot(const fs::path& file)
{
	auto dir = file.parent_path();
	if (HasMarbleDropCore(dir))
		return dir;
	if (HasMarbleDropCore(dir.parent_path()))
		return dir.parent_path();
	return {};
}

static bool IsMarbleDropData(const fs::path& file)
{
	// PARTOUT header: signature (21 bytes), AppName (50), Description (100)
	std::ifstream in(file, std::ios::binary);
	char header[21 + 50 + 100]{};
	in.read(header, sizeof header);
	if (std::strncmp(header, "PARTOUT", 7) != 0)
		return false;
	std::string text(header + 21, sizeof header - 21);
	std::replace(text.begin(), text.end(), '\0', ' ');
	if (Upper(text).find("MARBLE") != std::string::npos)
		return true;
	return !MarbleDropRoot(file).empty();
}

static void ImportMarbleDrop(const fs::path& installDir, const fs::path& tablesDir, std::string& report, int& imported)
{
	std::error_code ec;
	auto store = tablesDir / "_MarbleDrop";
	if (fs::exists(store / "COREA.DAT", ec) || fs::exists(store / "corea.dat", ec))
		return;
	fs::create_directories(store, ec);
	fs::copy(installDir, store, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
	report += (report.empty() ? "" : ", ") + std::string("Marble Drop marbles (Options > Ball)");
	imported++;
}

// Next item on the same line if `width` still fits, otherwise on a new line (keeps button rows inside the window)
// ---- Look ------------------------------------------------------------------------------------------------------
namespace look
{
	const ImVec4 Bg{0.067f, 0.078f, 0.110f, 1};       // window
	const ImVec4 Panel{0.098f, 0.114f, 0.161f, 1};    // header, footer
	const ImVec4 Card{0.122f, 0.141f, 0.200f, 1};
	const ImVec4 CardHover{0.161f, 0.188f, 0.267f, 1};
	const ImVec4 Line{0.200f, 0.227f, 0.302f, 1};
	const ImVec4 Text{0.910f, 0.925f, 0.957f, 1};
	const ImVec4 Muted{0.553f, 0.592f, 0.675f, 1};
	const ImVec4 Gold{0.965f, 0.737f, 0.263f, 1};
	const ImVec4 Green{0.420f, 0.820f, 0.510f, 1};
	const ImVec4 Amber{0.965f, 0.690f, 0.290f, 1};
	const ImVec4 Red{0.980f, 0.420f, 0.400f, 1};

	ImFont* Body = nullptr;
	ImFont* Bold = nullptr;
	ImFont* Title = nullptr;
	ImFont* Small = nullptr;
	float BuiltScale = 0;

	static ImU32 U32(const ImVec4& c, float alpha = 1) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

	// A real font from the system (Segoe UI on Windows, DejaVu Sans elsewhere); ImGui's own pixel font if none
	static ImFont* AddFont(std::initializer_list<const char*> files, float size)
	{
		auto& io = ImGui::GetIO();
		std::error_code ec;
		for (auto file : files)
			if (fs::exists(file, ec))
			{
				ImFontConfig config;
				config.OversampleH = 2;
				config.OversampleV = 2;
				if (auto font = io.Fonts->AddFontFromFileTTF(file, size, &config))
					return font;
			}
		ImFontConfig config;
		config.SizePixels = std::round(size);
		return io.Fonts->AddFontDefault(&config);
	}

	static void BuildFonts(float scale, bool rebuildTexture)
	{
		auto& io = ImGui::GetIO();
		io.Fonts->Clear();
#ifdef _WIN32
		std::string fonts = std::string(getenv("WINDIR") ? getenv("WINDIR") : "C:\\Windows") + "\\Fonts\\";
		auto regular = fonts + "segoeui.ttf", semibold = fonts + "seguisb.ttf", bold = fonts + "segoeuib.ttf";
		Body = AddFont({regular.c_str()}, 17 * scale);
		Bold = AddFont({semibold.c_str(), bold.c_str()}, 19 * scale);
		Title = AddFont({bold.c_str()}, 30 * scale);
		Small = AddFont({regular.c_str()}, 14.5f * scale);
#else
		const char* regular = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
		const char* bold = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf";
		Body = AddFont({regular}, 16 * scale);
		Bold = AddFont({bold}, 17.5f * scale);
		Title = AddFont({bold}, 27 * scale);
		Small = AddFont({regular}, 13.5f * scale);
#endif
		io.FontDefault = Body;
		io.FontGlobalScale = 1;
		BuiltScale = scale;
		if (rebuildTexture)
		{
			ImGui_ImplSDLRenderer_DestroyFontsTexture();
			ImGui_ImplSDLRenderer_CreateFontsTexture();
		}
	}

	static void Style()
	{
		ImGui::StyleColorsDark();
		auto& style = ImGui::GetStyle();
		style.WindowPadding = {14, 11}; // menus and tooltips; the library itself has none
		style.WindowRounding = 0;
		style.WindowBorderSize = 0;
		style.ChildRounding = 10;
		style.ChildBorderSize = 0;
		style.FrameRounding = 7;
		style.FramePadding = {14, 7};
		style.ItemSpacing = {10, 8};
		style.PopupRounding = 8;
		style.PopupBorderSize = 1;
		style.WindowMinSize = {1, 1};
		style.ScrollbarRounding = 6;
		style.ScrollbarSize = 12;
		style.GrabRounding = 6;
		auto* c = style.Colors;
		c[ImGuiCol_Text] = Text;
		c[ImGuiCol_TextDisabled] = Muted;
		c[ImGuiCol_WindowBg] = Bg;
		c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
		c[ImGuiCol_PopupBg] = {0.110f, 0.129f, 0.180f, 0.98f};
		c[ImGuiCol_Border] = Line;
		c[ImGuiCol_Separator] = Line;
		c[ImGuiCol_FrameBg] = Card;
		c[ImGuiCol_FrameBgHovered] = CardHover;
		c[ImGuiCol_FrameBgActive] = CardHover;
		c[ImGuiCol_Button] = {0.165f, 0.192f, 0.267f, 1};
		c[ImGuiCol_ButtonHovered] = {0.220f, 0.255f, 0.353f, 1};
		c[ImGuiCol_ButtonActive] = {0.263f, 0.306f, 0.420f, 1};
		c[ImGuiCol_Header] = {0.165f, 0.192f, 0.267f, 1};
		c[ImGuiCol_HeaderHovered] = {0.220f, 0.255f, 0.353f, 1};
		c[ImGuiCol_HeaderActive] = {0.263f, 0.306f, 0.420f, 1};
		c[ImGuiCol_CheckMark] = Gold;
		c[ImGuiCol_PlotHistogram] = Gold;
		c[ImGuiCol_NavHighlight] = Gold;
		c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
		c[ImGuiCol_ScrollbarGrab] = Line;
		c[ImGuiCol_ScrollbarGrabHovered] = {0.282f, 0.318f, 0.412f, 1};
		c[ImGuiCol_ScrollbarGrabActive] = {0.341f, 0.384f, 0.494f, 1};
	}

	// A gold call-to-action button
	static bool Primary(const char* label, ImVec2 size = {0, 0})
	{
		ImGui::PushStyleColor(ImGuiCol_Button, Gold);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.80f, 0.38f, 1));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.88f, 0.64f, 0.20f, 1));
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.10f, 0.08f, 0.04f, 1));
		bool pressed = ImGui::Button(label, size);
		ImGui::PopStyleColor(4);
		return pressed;
	}

	// The text as far as it fits into the width, with dots when something is missing
	static std::string Fit(ImFont* font, const std::string& text, float width)
	{
		auto size = [font](const std::string& t) { return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0, t.c_str()).x; };
		if (size(text) <= width)
			return text;
		auto cut = text;
		while (!cut.empty() && size(cut + "...") > width)
		{
			while (!cut.empty() && (cut.back() & 0xC0) == 0x80) // a character of several bytes goes as a whole
				cut.pop_back();
			if (!cut.empty())
				cut.pop_back();
		}
		while (!cut.empty() && cut.back() == ' ')
			cut.pop_back();
		return cut + "...";
	}
}

static float ButtonWidth(const char* label)
{
	return ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
}

// The user's own arrangement of the library: card order and hidden tables, by table folder name.
// tables/library.ini:  Order=<folder>  (one line per table, in order)  and  Hidden=<folder>
struct LibraryPrefs
{
	std::vector<std::string> order;
	std::set<std::string> hidden;
};

static LibraryPrefs LoadLibraryPrefs(const fs::path& tablesDir)
{
	LibraryPrefs prefs;
	std::ifstream in(tablesDir / "library.ini");
	std::string line;
	while (std::getline(in, line))
	{
		auto eq = line.find('=');
		if (eq == std::string::npos)
			continue;
		auto key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
		if (key == "Order" && !value.empty())
			prefs.order.push_back(value);
		else if (key == "Hidden" && !value.empty())
			prefs.hidden.insert(value);
	}
	return prefs;
}

static void SaveLibraryPrefs(const fs::path& tablesDir, const std::vector<Table>& tables)
{
	std::ofstream out(tablesDir / "library.ini");
	out << "; Table library layout, written by the launcher (right-click a table card to move or hide it)\n[Library]\n";
	for (auto& t : tables)
		out << "Order=" << t.Folder.filename().string() << "\n";
	for (auto& t : tables)
		if (t.Hidden)
			out << "Hidden=" << t.Folder.filename().string() << "\n";
}

// Epic Pinball (Epic MegaGames, 1993): a DOS game, played by EpicPinball, which is built on this computer from the
// user's own files (see epic/README.md). The whole install becomes one card; its own menu picks among the 13 tables.
static fs::path FindFileCI(const fs::path& dir, const std::string& name)
{
	std::error_code ec;
	for (auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
		if (Upper(entry.path().filename().string()) == Upper(name))
			return entry.path();
	return {};
}

static bool IsEpicPinballInstall(const fs::path& dir)
{
	return !FindFileCI(dir, "PINBALL.EXE").empty() && !FindFileCI(dir, "EP1.EXE").empty() &&
		!FindFileCI(dir, "EP1.DAT").empty();
}

static void ImportEpicPinball(const fs::path& installDir, const fs::path& tablesDir, std::string& report, int& imported)
{
	std::error_code ec;
	auto target = tablesDir / "EpicPinball";
	if (fs::exists(target / "table.ini", ec))
		return;
	fs::create_directories(target, ec);
	fs::copy(installDir, target, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
	std::ofstream ini(target / "table.ini");
	ini << "[Table]\n"
		"Name=Epic Pinball\n"
		"Game=Epic Pinball (1993) - 13 tables\n"
		"Data=" << FindFileCI(target, "PINBALL.EXE").filename().string() << "\n"
		"Args=--game .\n"
		"Engine=epic\n"
		"Status=Playable - no sound yet\n"
		"Order=200\n";
	report += (report.empty() ? "" : ", ") + std::string("Epic Pinball (13 tables)");
	imported++;
}

// 3-D Ultra Pinball (Sierra, 1995): a Windows 95 game, played by UltraPinball, which is built on this computer from
// the user's own PINBALL.EXE (see sierra/README.md). Its three levels (Colony, Mine, Command Post) are one card.
// Found as an installed or copied UPINBALL folder, or inside the CD image (.iso) itself.
static bool IsUltraPinballInstall(const fs::path& dir)
{
	return !FindFileCI(dir, "PINBALL.EXE").empty() && !FindFileCI(dir, "RESOURCE.MAP").empty() &&
		!FindFileCI(dir, "RESOURCE.001").empty() && FindFileCI(dir, "EP1.EXE").empty();
}

static const char* UltraPinballFolder = "UltraPinball";

static void WriteUltraPinballIni(const fs::path& target)
{
	std::ofstream ini(target / "table.ini");
	ini << "[Table]\n"
		"Name=3-D Ultra Pinball\n"
		"Game=3-D Ultra Pinball (Sierra, 1995) - Colony, Mine, Command Post\n"
		"Data=" << FindFileCI(target, "PINBALL.EXE").filename().string() << "\n"
		"Args=--game .\n"
		"Engine=sierra\n"
		"Preview=preview.bmp\n"
		"Status=Playable - sound effects, no music yet\n"
		"Order=210\n";
}

static void ImportUltraPinball(const fs::path& installDir, const fs::path& tablesDir, std::string& report, int& imported)
{
	std::error_code ec;
	auto target = tablesDir / UltraPinballFolder;
	if (fs::exists(target / "table.ini", ec))
		return;
	fs::create_directories(target, ec);
	// the game folder's own files (the SHELL folder only holds the intro videos, which are not played)
	for (auto& entry : fs::directory_iterator(installDir, ec))
		if (entry.is_regular_file(ec))
			fs::copy_file(entry.path(), target / entry.path().filename(), fs::copy_options::skip_existing, ec);
	WriteUltraPinballIni(target);
	report += (report.empty() ? "" : ", ") + std::string("3-D Ultra Pinball");
	imported++;
}

// Minimal ISO 9660 reader: finds the directory of the CD image that holds PINBALL.EXE and RESOURCE.MAP (UPINBALL on
// the original CD) and copies its files out. Plain ISO 9660 names (8.3 with ";1") are all this CD uses.
namespace iso
{
	struct Entry { std::string name; uint32_t lba = 0, size = 0; bool dir = false; };

	static bool ReadAt(std::ifstream& f, uint64_t pos, void* buf, size_t n)
	{
		f.clear();
		f.seekg(static_cast<std::streamoff>(pos));
		f.read(static_cast<char*>(buf), static_cast<std::streamsize>(n));
		return static_cast<size_t>(f.gcount()) == n;
	}
	static uint32_t U32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }

	static std::vector<Entry> List(std::ifstream& f, uint32_t lba, uint32_t size)
	{
		std::vector<Entry> out;
		if (size > (16u << 20))
			return out;
		std::vector<unsigned char> d(size);
		if (!ReadAt(f, static_cast<uint64_t>(lba) * 2048, d.data(), size))
			return out;
		for (uint32_t p = 0; p < size;)
		{
			unsigned len = d[p];
			if (!len) { p = (p / 2048 + 1) * 2048; continue; }       // records never cross a sector
			if (p + 33 > size || p + len > size)
				break;
			unsigned nlen = d[p + 32];
			Entry e;
			e.lba = U32(&d[p + 2]); e.size = U32(&d[p + 10]); e.dir = (d[p + 25] & 2) != 0;
			if (p + 33 + nlen <= size)
				e.name.assign(reinterpret_cast<const char*>(&d[p + 33]), nlen);
			auto semi = e.name.find(';');
			if (semi != std::string::npos) e.name.resize(semi);
			if (!e.name.empty() && e.name.back() == '.') e.name.pop_back();
			if (nlen == 1 && (d[p + 33] == 0 || d[p + 33] == 1)) e.name.clear();   // "." and ".."
			if (!e.name.empty())
				out.push_back(e);
			p += len;
		}
		return out;
	}

	static bool HasFile(const std::vector<Entry>& v, const char* name)
	{
		for (auto& e : v)
			if (!e.dir && Upper(e.name) == name)
				return true;
		return false;
	}

	// copies the game folder's files to target; returns false if the image holds no 3-D Ultra Pinball
	static bool ExtractUltraPinball(const fs::path& image, const fs::path& target)
	{
		std::ifstream f(image, std::ios::binary);
		unsigned char pvd[2048];
		if (!f || !ReadAt(f, 16 * 2048, pvd, sizeof pvd) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0)
			return false;
		auto root = List(f, U32(pvd + 156 + 2), U32(pvd + 156 + 10));
		std::vector<Entry> game;
		if (HasFile(root, "PINBALL.EXE") && HasFile(root, "RESOURCE.MAP"))
			game = root;
		for (auto& e : root)
			if (game.empty() && e.dir)
			{
				auto sub = List(f, e.lba, e.size);
				if (HasFile(sub, "PINBALL.EXE") && HasFile(sub, "RESOURCE.MAP") && !HasFile(sub, "EP1.EXE"))
					game = sub;
			}
		if (game.empty())
			return false;
		std::error_code ec;
		fs::create_directories(target, ec);
		std::vector<char> buf(1 << 20);
		for (auto& e : game)
		{
			if (e.dir)
				continue;
			std::ofstream out(target / e.name, std::ios::binary);
			uint64_t pos = static_cast<uint64_t>(e.lba) * 2048;
			for (uint32_t left = e.size; left;)
			{
				uint32_t n = left < buf.size() ? left : static_cast<uint32_t>(buf.size());
				if (!ReadAt(f, pos, buf.data(), n))
					return false;
				out.write(buf.data(), n);
				pos += n; left -= n;
			}
		}
		return true;
	}
}

static void ImportUltraPinballIso(const fs::path& image, const fs::path& tablesDir, std::string& report, int& imported)
{
	std::error_code ec;
	auto target = tablesDir / UltraPinballFolder;
	if (fs::exists(target / "table.ini", ec))
		return;
	if (fs::file_size(image, ec) < 1024 * 1024)
		return;
	auto tmp = tablesDir / "_ultra_pinball_iso";
	fs::remove_all(tmp, ec);
	if (!iso::ExtractUltraPinball(image, tmp) || !IsUltraPinballInstall(tmp))
	{
		fs::remove_all(tmp, ec);
		return;
	}
	fs::rename(tmp, target, ec);
	if (ec)
	{
		fs::remove_all(tmp, ec);
		return;
	}
	WriteUltraPinballIni(target);
	report += (report.empty() ? "" : ", ") + std::string("3-D Ultra Pinball (from ") + image.filename().string() + ")";
	imported++;
}

static void WriteTableIni(const fs::path& target, const KnownTable* known, const fs::path& dat)
{
	auto stem = dat.stem().string();
	std::ofstream ini(target / "table.ini");
	ini << "[Table]\n";
	ini << "Name=" << (known ? known->Name : stem) << "\n";
	ini << "Game=" << (known ? known->Game : "Other") << "\n";
	ini << "Data=" << dat.filename().string() << "\n";
	ini << "Args=" << (known && !known->UseTableArg ? "" : "--table " + dat.filename().string()) << "\n";
	ini << "Preview=preview.bmp\n";
	ini << "Status=" << (known ? known->Status : "Untested") << "\n";
	ini << "Order=" << (known ? known->Order : 100) << "\n";
}

// A table that was imported by a version that did not know it yet sits in a folder named after its .DAT, as "Other"
static const KnownTable* ImportedAsUnknown(const Table& t)
{
	if (t.Game != "Other" || Upper(t.Folder.filename().string()) != Upper(fs::path(t.Data).stem().string()))
		return nullptr;
	for (auto& k : KnownTables)
		// New York's folder has its .DAT's name: there the name tells (one the user gave it stays)
		if (Upper(t.Data) == k.Dat && (Upper(t.Folder.filename().string()) != Upper(k.Folder) || Upper(t.Name) == Upper(fs::path(t.Data).stem().string())))
			return &k;
	return nullptr;
}

// Such a table moves to its proper folder, with its music and scores, instead of being added a second time
static void AdoptOldImports(const fs::path& tablesDir)
{
	std::error_code ec;
	std::vector<Table> old;
	if (!fs::exists(tablesDir, ec))
		return;
	for (auto& entry : fs::directory_iterator(tablesDir, ec))
		if (entry.is_directory(ec) && fs::exists(entry.path() / "table.ini", ec))
		{
			auto t = ReadTable(entry.path());
			if (ImportedAsUnknown(t))
				old.push_back(t);
		}
	for (auto& t : old)
	{
		auto known = ImportedAsUnknown(t);
		auto target = tablesDir / known->Folder;
		if (fs::equivalent(t.Folder, target, ec)) // already in place (Windows does not tell NEWYORK from NewYork)
		{
			WriteTableIni(target, known, t.Data);
			continue;
		}
		if (fs::exists(target, ec)) // both are there: loadTables shows only the proper one, nothing is deleted
			continue;
		fs::rename(t.Folder, target, ec);
		if (ec)
			ftlog::Line("Could not move " + t.Folder.filename().string() + ": " + ec.message());
		else
			WriteTableIni(target, known, t.Data);
	}
}

// The names in a zip's directory (at its end), upper case
static std::vector<std::string> ZipNames(const fs::path& zip)
{
	std::vector<std::string> names;
	std::error_code ec;
	auto size = fs::file_size(zip, ec);
	std::ifstream in(zip, std::ios::binary);
	if (ec || !in || size < 22)
		return names;
	auto number = [](const std::string& d, size_t at, int bytes)
	{
		size_t value = 0;
		for (int n = bytes - 1; n >= 0; n--)
			value = value << 8 | static_cast<unsigned char>(d[at + n]);
		return value;
	};
	std::string end(static_cast<size_t>(std::min<uintmax_t>(size, 65557)), '\0');
	in.seekg(static_cast<std::streamoff>(size - end.size()));
	in.read(&end[0], static_cast<std::streamsize>(end.size()));
	auto at = end.rfind("PK\5\6");
	if (!in || at == std::string::npos || at + 22 > end.size())
		return names;
	auto length = number(end, at + 12, 4), start = number(end, at + 16, 4);
	if (start > size || length > size - start)
		return names;
	std::string list(length, '\0');
	in.seekg(static_cast<std::streamoff>(start));
	in.read(&list[0], static_cast<std::streamsize>(length));
	for (size_t pos = 0; in && pos + 46 <= list.size() && list.compare(pos, 4, "PK\1\2") == 0;)
	{
		auto name = number(list, pos + 28, 2);
		if (pos + 46 + name > list.size())
			break;
		names.push_back(Upper(list.substr(pos + 46, name)));
		pos += 46 + name + number(list, pos + 30, 2) + number(list, pos + 32, 2);
	}
	return names;
}

// A converted table's zip (NewYork-table.zip ...) may be dropped in as it is: unpacked into "Unpacked tables", once
// for each version of the zip
static void UnpackTables(const fs::path& dropDir)
{
	std::error_code ec;
	std::vector<fs::path> zips;
	for (auto it = fs::recursive_directory_iterator(dropDir, fs::directory_options::skip_permission_denied, ec);
	     it != fs::recursive_directory_iterator(); it.increment(ec))
		if (!ec && it->is_regular_file(ec) && Upper(it->path().extension().string()) == ".ZIP")
			for (auto& name : ZipNames(it->path()))
			{
				auto file = name.substr(name.find_last_of("/\\") + 1);
				if (file == "NEWYORK.DAT" || file == "ADDAMS.DAT" || (file.size() > 4 && file.compare(file.size() - 4, 4, ".WIR") == 0))
				{
					zips.push_back(it->path());
					break;
				}
			}
	for (auto& zip : zips)
	{
		auto folder = dropDir / "Unpacked tables" / zip.stem();
		auto version = std::to_string(fs::file_size(zip, ec)) + " " +
			std::to_string(fs::last_write_time(zip, ec).time_since_epoch().count());
		auto mark = folder / "unpacked.txt";
		std::string before;
		{
			std::ifstream in(mark);
			std::getline(in, before);
		}
		if (before == version)
			continue;
		fs::create_directories(folder, ec);
#ifdef _WIN32
		auto tar = std::string(getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows") + "\\System32\\tar.exe";
		bool done = updater::RunHidden("\"" + tar + "\" -x -f \"" + zip.string() + "\" -C \"" + folder.string() + "\"", dropDir.string());
#else
		bool done = updater::RunHidden("unzip -q -o \"" + zip.string() + "\" -d \"" + folder.string() + "\"", dropDir.string());
#endif
		ftlog::Line((done ? "Unpacked " : "Could not unpack ") + zip.filename().string());
		if (done)
			std::ofstream(mark) << version << "\n";
	}
}

// When a converted table was made (vpx/builder.py writes it behind the description); empty before 0.18.5. File dates say
// little: unpacking or copying an old table makes it look new.
static std::string ConvertedAt(const fs::path& dat)
{
	std::ifstream in(dat, std::ios::binary);
	std::string head(171, '\0');
	in.read(&head[0], static_cast<std::streamsize>(head.size()));
	if (!in || head.compare(71, 22, "Visual Pinball X table") != 0)
		return "";
	auto text = std::string(head.c_str() + 71);
	auto at = text.find('#');
	return at == std::string::npos ? "" : text.substr(at + 1);
}

// New York's program comes with the updater, its picture and sounds only with NewYork-table.zip: say so when they are
// from before the steel front bar (0.15.2) or the rolling ball (0.15.4), the first conversion with this sound
static const char* const OldFilesStatus = "Older version - drop its .vpx in once";

// Converted before the classic side panel (0.18.5)
static bool OldConversion(const Table& t)
{
	auto dat = Upper(t.Data);
	return t.DataFound && (dat == "ADDAMS.DAT" || dat == "SIMPSONS.DAT" || dat == "TWILIGHT.DAT" || dat == "GODZILLA.DAT") &&
		ConvertedAt(t.Folder / t.Data).empty();
}

static bool OldNewYork(const Table& t)
{
	std::error_code ec;
	return Upper(t.Data) == "NEWYORK.DAT" && t.DataFound && !fs::exists(t.Folder / "Sound" / "NY_ROLL.WAV", ec);
}

// made: dropDir holds tables the launcher had converted just now (vpx_tables.h)
static int ImportGameFiles(const fs::path& dropDir, const fs::path& tablesDir, std::string& report, bool made = false)
{
	std::error_code ec;
	fs::create_directories(dropDir, ec);
	fs::create_directories(tablesDir, ec);
	// a converted table's zip put straight into the tables folder: taken as if it were in the right place
	std::vector<fs::path> strays;
	for (auto& entry : fs::directory_iterator(tablesDir, ec))
		if (!made && entry.is_regular_file(ec) && Upper(entry.path().extension().string()) == ".ZIP")
			strays.push_back(entry.path());
	for (auto& zip : strays)
		if (!fs::exists(dropDir / zip.filename(), ec))
			fs::rename(zip, dropDir / zip.filename(), ec);
	if (!made)
		UnpackTables(dropDir);
	// Several copies of a converted table, from several conversions: the newest one counts
	std::map<std::string, fs::path> newest;
	for (auto it = fs::recursive_directory_iterator(dropDir, fs::directory_options::skip_permission_denied, ec);
	     it != fs::recursive_directory_iterator(); it.increment(ec))
		if (!ec && it->is_regular_file(ec) && Upper(it->path().extension().string()) == ".DAT")
		{
			auto& best = newest[Upper(it->path().filename().string())];
			auto made = ConvertedAt(it->path());
			auto bestMade = best.empty() ? "" : ConvertedAt(best);
			if (best.empty() || made > bestMade ||
				(made == bestMade && fs::last_write_time(it->path(), ec) > fs::last_write_time(best, ec)))
				best = it->path();
		}
	int imported = 0;
	for (auto it = fs::recursive_directory_iterator(dropDir, fs::directory_options::skip_permission_denied, ec);
	     it != fs::recursive_directory_iterator(); it.increment(ec))
	{
		if (ec || !it->is_regular_file(ec))
			continue;
		if (Upper(it->path().filename().string()) == "PINBALL.EXE" && IsEpicPinballInstall(it->path().parent_path()))
		{
			ImportEpicPinball(it->path().parent_path(), tablesDir, report, imported);
			continue;
		}
		if (Upper(it->path().filename().string()) == "PINBALL.EXE" && IsUltraPinballInstall(it->path().parent_path()))
		{
			ImportUltraPinball(it->path().parent_path(), tablesDir, report, imported);
			continue;
		}
		if (Upper(it->path().extension().string()) == ".ISO")
		{
			ImportUltraPinballIso(it->path(), tablesDir, report, imported);
			continue;
		}
		if (Upper(it->path().extension().string()) != ".DAT")
			continue;
		auto dat = it->path();
		if (Upper(dat.filename().string()) == "TABLE.DAT" && IsAddictionTable(dat))
		{
			ImportAddiction(dat.parent_path().parent_path(), tablesDir, report, imported);
			continue;
		}
		auto datName = Upper(dat.filename().string());
		if (IsMarbleDropData(dat))
		{
			auto root = MarbleDropRoot(dat);
			ImportMarbleDrop(root.empty() ? dat.parent_path() : root, tablesDir, report, imported);
			continue;
		}
		if (datName == "DEMO.DAT" || !IsTableData(dat))
			continue;

		const KnownTable* known = nullptr;
		for (auto& k : KnownTables)
			if (datName == k.Dat)
				known = &k;
		auto stem = dat.stem().string();
		auto target = tablesDir / (known ? known->Folder : stem);
		auto targetDat = target / dat.filename();
		// made by the converters in vpx/: a newer conversion has the same size, and its sounds replace the old ones
		auto wiring = FindFileCI(dat.parent_path(), stem + ".WIR"); // a table run by its machine's ROM (romtable.cpp)
		bool converted = made || datName == "NEWYORK.DAT" || datName == "ADDAMS.DAT" || !wiring.empty();
		if (converted && newest[datName] != dat)
			continue;
		if (!made && converted && vpxtables::Removed(datName))
			continue; // the user removed it; the copy here stays unused
		if (converted && fs::exists(targetDat, ec) && ConvertedAt(targetDat) > ConvertedAt(dat))
			continue; // the library has a newer one
		std::string roms; // the machine's ROM files, by the names its wiring gives them
		if (!wiring.empty())
		{
			std::ifstream lines(wiring);
			for (std::string line; std::getline(lines, line);)
				if (line.rfind("cpu ", 0) == 0 || line.rfind("display ", 0) == 0 || line.rfind("sound ", 0) == 0)
				{
					while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
						line.pop_back();
					roms += Upper(line) + " ";
				}
		}
		if (!wiring.empty() && fs::exists(targetDat, ec))
		{
			fs::copy_file(wiring, target / wiring.filename(), fs::copy_options::overwrite_existing, ec);
			// ROM files that are not there yet: added later, or left out by a version that did not know the machine
			for (auto& sibling : fs::directory_iterator(dat.parent_path(), ec))
				if (sibling.is_regular_file(ec) && roms.find(" " + Upper(sibling.path().filename().string()) + " ") != std::string::npos)
					fs::copy_file(sibling.path(), target / sibling.path().filename(), fs::copy_options::skip_existing, ec);
		}
		{
			// The table's own program (DRAGON.EXE next to DRAGON.DAT ...): the engine reads the table's texts and,
			// for recovered rules, its rule data from it. Also added to tables imported before this was copied.
			auto exe = FindFileCI(dat.parent_path(), stem + ".EXE");
			if (!exe.empty() && fs::exists(target, ec) && FindFileCI(target, stem + ".EXE").empty())
				fs::copy_file(exe, target / exe.filename(), fs::copy_options::skip_existing, ec);
		}
		if (fs::exists(targetDat, ec) && fs::file_size(targetDat, ec) == fs::file_size(dat, ec) &&
			(!converted || SameContents(dat, targetDat)))
			continue; // already imported

		fs::create_directories(target, ec);
		fs::copy_file(dat, targetDat, fs::copy_options::overwrite_existing, ec);
		for (auto& sibling : fs::directory_iterator(dat.parent_path(), ec))
		{
			auto name = Upper(sibling.path().filename().string());
			if (sibling.is_directory(ec) && name == "SOUND")
				fs::copy(sibling.path(), target / sibling.path().filename(),
				         fs::copy_options::recursive |
				         (converted ? fs::copy_options::overwrite_existing : fs::copy_options::skip_existing), ec);
			else if (sibling.is_regular_file(ec) && name == Upper(stem) + ".BMP")
				CopyIcon(sibling.path(), target / "icon.bmp");
			else if (sibling.is_regular_file(ec) && (datName == "ADDAMS.DAT" || !wiring.empty()) &&
				(Upper(sibling.path().extension().string()) == ".ROM" || roms.find(" " + name + " ") != std::string::npos || sibling.path().filename() == wiring.filename()))
				fs::copy_file(sibling.path(), target / sibling.path().filename(), fs::copy_options::overwrite_existing, ec);
			else if (sibling.is_regular_file(ec) && name == Upper(stem) + ".EXE")
				fs::copy_file(sibling.path(), target / sibling.path().filename(), fs::copy_options::skip_existing, ec);
		}
		if (!fs::exists(target / "table.ini", ec))
		{
			WriteTableIni(target, known, dat);
		}
		report += (report.empty() ? "" : ", ") + std::string(known ? known->Name : stem);
		imported++;
	}
	return imported;
}


// Takes a table out of the library. Music the user put there is kept, in a folder the library does not show.
static void RemoveTable(const fs::path& tablesDir, const std::string& dat)
{
	std::error_code ec;
	std::vector<fs::path> folders;
	for (auto& entry : fs::directory_iterator(tablesDir, ec))
		if (entry.is_directory(ec) && entry.path().filename().string()[0] != '_' && Upper(ReadTable(entry.path()).Data) == Upper(dat))
			folders.push_back(entry.path());
	for (auto& folder : folders)
	{
		bool music = false;
		for (auto& entry : fs::directory_iterator(folder / "Music", ec))
			music |= entry.path().filename() != "README.txt";
		if (music)
		{
			auto kept = tablesDir / ("_" + folder.filename().string() + " (removed)");
			for (int n = 2; fs::exists(kept, ec); n++)
				kept = tablesDir / ("_" + folder.filename().string() + " (removed " + std::to_string(n) + ")");
			fs::rename(folder, kept, ec);
		}
		else
			fs::remove_all(folder, ec);
		ftlog::Line("Removed table " + folder.filename().string() + (ec ? ": " + ec.message() : ""));
	}
}

// Tables converted from the user's own .vpx files go into the library, over their older version
static int ImportConverted(const fs::path& tablesDir, std::string& report)
{
	std::error_code ec;
	std::vector<fs::path> made;
	for (auto& entry : fs::directory_iterator(vpxtables::Ready(), ec))
		if (entry.is_directory(ec))
			made.push_back(entry.path());
	int count = 0;
	for (auto& folder : made)
	{
		auto dat = folder.filename().string() + ".DAT";
		std::ifstream in(folder / "replaces.txt"); // converted with simple rules before, under this name
		std::string before;
		if (in >> before)
			RemoveTable(tablesDir, before + ".DAT");
		in.close();
		vpxtables::SetRemoved(dat, false);
		if (fs::exists(folder / "table.ini", ec))
		{
			auto target = tablesDir / folder.filename();
			fs::create_directories(target, ec);
			fs::copy_file(folder / "table.ini", target / "table.ini", fs::copy_options::skip_existing, ec);
		}
		std::string name;
		if (ImportGameFiles(folder, tablesDir, name, true))
		{
			count++;
			if (fs::exists(folder / "table.ini", ec)) // a table of no known name brings its own
				name = ReadTable(tablesDir / folder.filename()).Name;
			report += (report.empty() ? "" : ", ") + name;
		}
		// kept when it could not be copied: the next start tries again
		bool there = false;
		for (auto& entry : fs::directory_iterator(tablesDir, ec))
			there |= entry.is_directory(ec) && fs::exists(entry.path() / dat, ec) && ConvertedAt(entry.path() / dat) >= ConvertedAt(folder / dat);
		if (there)
			fs::remove_all(folder, ec);
	}
	return count;
}

// Every table gets a Music folder for CD-audio replacement files (see the README written into it)
static void EnsureMusicFolder(const fs::path& tableFolder, const std::string& tableName)
{
	std::error_code ec;
	auto music = tableFolder / "Music";
	if (fs::exists(music / "README.txt", ec))
		return;
	fs::create_directories(music, ec);
	std::ofstream readme(music / "README.txt");
	readme << "MUSIC FOR " << tableName << "\n"
		"==========\n"
		"Put this table's CD audio tracks here (mp3, ogg, wav or flac) to play them instead of the MIDI music.\n"
		"Files play in name order: the 1st file replaces the table's 1st music track, the 2nd the 2nd, and so on.\n"
		"Name them so they sort right, e.g. 01.mp3, 02.mp3, 03.mp3.\n"
		"Tracks without a file keep the original MIDI music. Empty folder = original MIDI music.\n"
		"FullTiltEngine.log (main folder) lists which file or MIDI track each music slot used.\n";
}


// High scores live in the engine's settings file (%APPDATA%\SpaceCadetPinball\imgui_pb.ini): "ALIEN.DAT 0.Score=..."
// for extra tables, plain "0.Score" for Space Cadet.
static void LoadHighScores(std::vector<Table>& tables)
{
	char* pref = SDL_GetPrefPath("", "SpaceCadetPinball");
	if (!pref)
		return;
	fs::path ini = fs::path(pref) / "imgui_pb.ini";
	SDL_free(pref);
	std::ifstream in(ini);
	std::vector<std::pair<std::string, std::string>> values;
	std::string line;
	while (std::getline(in, line))
	{
		auto eq = line.find('=');
		if (eq != std::string::npos)
			values.emplace_back(Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)));
	}
	auto find = [&](const std::string& key) -> std::string
	{
		for (auto& kv : values)
			if (kv.first == key)
				return kv.second;
		return "";
	};
	for (auto& t : tables)
	{
		std::string prefix;
		if (t.Args.find("--table") != std::string::npos)
		{
			prefix = t.Data;
			std::transform(prefix.begin(), prefix.end(), prefix.begin(), ::toupper);
			prefix += " ";
		}
		t.HighScore = std::atoll(find(prefix + "0.Score").c_str());
		t.HighScoreName = find(prefix + "0.Name");
	}
}

static std::string WithCommas(long long value)
{
	auto digits = std::to_string(value);
	std::string out;
	for (size_t i = 0; i < digits.size(); i++)
	{
		if (i && (digits.size() - i) % 3 == 0)
			out += ',';
		out += digits[i];
	}
	return out;
}

static void OpenFolder(const fs::path& folder)
{
#ifdef _WIN32
	ShellExecuteA(nullptr, "open", folder.string().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
	std::string url = "file://" + folder.string();
	SDL_OpenURL(url.c_str());
#endif
}


// ---- The "Visual Pinball" screen: the user's tables and ROM sets, what is missing, what was converted ----

#ifdef _WIN32
static std::vector<fs::path> ChooseFiles(SDL_Window*)
{
	std::vector<fs::path> files;
	std::vector<wchar_t> names(1 << 16);
	OPENFILENAMEW ask{};
	ask.lStructSize = sizeof ask;
	ask.hwndOwner = GetActiveWindow();
	ask.lpstrFilter = L"Tables, backglasses and ROM sets\0*.vpx;*.vpt;*.directb2s;*.zip\0All files\0*.*\0";
	ask.lpstrFile = names.data();
	ask.nMaxFile = static_cast<DWORD>(names.size());
	ask.lpstrTitle = L"Add Visual Pinball tables and ROM sets";
	ask.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameW(&ask))
		return files;
	// one file: its path; several: the folder, then each name
	fs::path folder = names.data();
	for (auto at = names.data() + wcslen(names.data()) + 1; *at; at += wcslen(at) + 1)
		files.push_back(folder / at);
	if (files.empty())
		files.push_back(folder);
	return files;
}
#endif

#ifdef _WIN32
static fs::path ChooseFolder()
{
	fs::path chosen;
	bool started = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
	IFileOpenDialog* dialog = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
	{
		dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
		dialog->SetTitle(L"A folder with your tables or ROM sets");
		IShellItem* item = nullptr;
		if (SUCCEEDED(dialog->Show(GetActiveWindow())) && SUCCEEDED(dialog->GetResult(&item)))
		{
			PWSTR path = nullptr;
			if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
			{
				chosen = path;
				CoTaskMemFree(path);
			}
			item->Release();
		}
		dialog->Release();
	}
	if (started)
		CoUninitialize();
	return chosen;
}
#endif

struct VpxAction
{
	std::string play;   // the .DAT to start
	std::string remove; // the table to take out, and whether its card goes too
	bool card = false;
};

static VpxAction DrawVpxScreen(SDL_Window* window, const std::vector<Table>& tables, ImVec2 at, ImVec2 size, float ui)
{
	VpxAction action;
	(void)window;
	const float round = 12 * ui, inner = 16 * ui;
	auto* draw = ImGui::GetWindowDrawList();

	// ---- where to drop ----
	const float dropH = 78 * ui;
	ImGui::SetCursorPos(at);
	auto p = ImGui::GetCursorScreenPos();
	ImVec2 q{p.x + size.x, p.y + dropH};
	draw->AddRectFilled(p, q, look::U32(look::Panel), round);
	for (float x = p.x + round; x < q.x - round; x += 14 * ui) // a dashed frame: things go in here
		for (float y : {p.y, q.y})
			draw->AddLine({x, y}, {std::min(x + 8 * ui, q.x - round), y}, look::U32(look::Gold, 0.55f), 1.5f * ui);
	for (float y = p.y + round; y < q.y - round; y += 14 * ui)
		for (float x : {p.x, q.x})
			draw->AddLine({x, y}, {x, std::min(y + 8 * ui, q.y - round)}, look::U32(look::Gold, 0.55f), 1.5f * ui);
#ifdef _WIN32
	const char* chooseLabel = "Choose files...";
#else
	const char* chooseLabel = "Open folder";
#endif
	const char* folderLabel = "Read from a folder...";
	float bw = ButtonWidth(chooseLabel);
#ifdef _WIN32
	bw += ButtonWidth(folderLabel) + 8 * ui;
#else
	(void)folderLabel; // drop the folder on the window
#endif
	float words = size.x - bw - inner * 3;
	draw->AddText(look::Bold, look::Bold->FontSize, {p.x + inner, p.y + 18 * ui}, look::U32(look::Text),
	              look::Fit(look::Bold, "Drag Visual Pinball tables and ROM sets into this window", words).c_str());
	draw->AddText(look::Small, look::Small->FontSize, {p.x + inner, p.y + 18 * ui + look::Bold->FontSize + 8 * ui}, look::U32(look::Muted),
	              look::Fit(look::Small, "Tables (.vpx, .vpt), backglasses (.directb2s), ROM sets (.zip) or a whole pack as a .zip. They stay on this computer.", words).c_str());
	ImGui::SetCursorPos({at.x + size.x - bw - inner, at.y + (dropH - ImGui::GetFrameHeight()) / 2});
	if (look::Primary(chooseLabel))
	{
#ifdef _WIN32
		auto files = ChooseFiles(window);
		if (!files.empty())
			vpxtables::Take(files);
	}
	ImGui::SameLine(0, 8 * ui);
	if (ImGui::Button(folderLabel))
	{
		auto folder = ChooseFolder();
		if (!folder.empty())
			vpxtables::AddFolder(folder);
#else
		std::error_code ec;
		fs::create_directories(vpxtables::Home(), ec);
		OpenFolder(vpxtables::Home());
#endif
	}

	// ---- the tables ----
	float top = at.y + dropH + 14 * ui;
	ImGui::SetCursorPos({at.x, top});
	ImGui::BeginChild("vpx tables", {size.x, std::max(80 * ui, at.y + size.y - top)}, false);
	draw = ImGui::GetWindowDrawList();
	const float wide = ImGui::GetContentRegionAvail().x - (ImGui::GetScrollMaxY() > 0 ? 6 * ui : 0);
	static std::string asking; // the table to remove
	bool openAsk = false;
	auto folders = vpxtables::Folders();
	for (size_t n = 0; n < folders.size(); n++)
	{
		ImGui::PushID(static_cast<int>(1000 + n));
		ImGui::PushFont(look::Small);
		float stopW = ButtonWidth("Stop");
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("%s", look::Fit(look::Small, "Reads from:  " + folders[n], wide - stopW - 20 * ui).c_str());
		ImGui::SameLine(wide - stopW);
		if (ImGui::Button("Stop"))
			vpxtables::DropFolder(folders[n]);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Stop reading from this folder. Nothing in it is changed; tables already converted stay.");
		ImGui::PopFont();
		ImGui::PopID();
	}
	if (vpxtables::Rows.empty() && vpxtables::Others.empty())
	{
		ImGui::Dummy({1, 24 * ui});
		ImGui::PushTextWrapPos(wide);
		if (!vpxtables::Busy())
			ImGui::TextDisabled("Nothing here yet. Drop in a table: it is converted by itself and appears in your library. If it needs a "
			                    "ROM set or another file, it says so here. When Full Tilt's converter gets better, your tables are made "
			                    "again by themselves; scores stay.");
		ImGui::PopTextWrapPos();
	}
	for (size_t n = 0; n < vpxtables::Rows.size(); n++)
	{
		auto& row = vpxtables::Rows[n];
		ImGui::PushID(static_cast<int>(n));
		const char* label = "Waiting";
		ImVec4 color = look::Muted;
		if (row.state == "done") { label = "Ready"; color = look::Green; }
		else if (row.state == "converting") { label = "Converting"; color = look::Gold; }
		else if (row.state == "missing") { label = "Something is missing"; color = look::Amber; }
		else if (row.state == "failed") { label = "Failed"; color = look::Red; }
		else if (row.state == "kept") label = "No original here";
		else if (row.state == "offered") label = "In your folder";

		bool inLibrary = false;
		for (auto& t : tables)
			inLibrary |= t.DataFound && !row.id.empty() && Upper(t.Data) == Upper(row.id) + ".DAT";
		bool canAgain = !row.id.empty() && !row.vpx.empty() && (row.state == "done" || row.state == "failed");
		bool offered = row.state == "offered"; // to be converted when the user says so
		const char* lastLabel = offered ? "Convert" : "Remove";
		float buttons = ButtonWidth(lastLabel) + (canAgain ? ButtonWidth("Convert again") + 8 * ui : 0) + (inLibrary ? ButtonWidth("Play") + 8 * ui : 0);
		float textW = wide - inner * 2 - buttons - 20 * ui;
		auto message = look::Small->CalcTextSizeA(look::Small->FontSize, FLT_MAX, textW, row.message.c_str());
		float high = 14 * ui + look::Bold->FontSize + 6 * ui + look::Small->FontSize + 5 * ui + message.y + 14 * ui;
		auto start = ImGui::GetCursorPos();
		auto a = ImGui::GetCursorScreenPos();
		ImVec2 b{a.x + wide, a.y + high};
		draw->AddRectFilled(a, b, look::U32(look::Card), round);
		draw->AddRect(a, b, look::U32(row.state == "missing" || row.state == "failed" ? color : look::Line, row.state == "missing" ? 0.6f : 1), round);
		float x = a.x + inner, y = a.y + 14 * ui;
		auto title = look::Fit(look::Bold, row.title, textW);
		draw->AddText(look::Bold, look::Bold->FontSize, {x, y}, look::U32(look::Text), title.c_str());
		float after = look::Bold->CalcTextSizeA(look::Bold->FontSize, FLT_MAX, 0, title.c_str()).x + 12 * ui;
		if (after + 60 * ui < textW)
			draw->AddText(look::Small, look::Small->FontSize, {x + after, y + look::Bold->FontSize - look::Small->FontSize - 1 * ui}, look::U32(look::Muted),
			              look::Fit(look::Small, row.maker, textW - after).c_str());
		y += look::Bold->FontSize + 6 * ui;
		float r = look::Small->FontSize * 0.2f;
		draw->AddCircleFilled({x + r, y + look::Small->FontSize * 0.55f}, r, look::U32(color));
		draw->AddText(look::Small, look::Small->FontSize, {x + r * 2 + 6 * ui, y}, look::U32(color), label);
		float used = r * 2 + 6 * ui + look::Small->CalcTextSizeA(look::Small->FontSize, FLT_MAX, 0, label).x + 14 * ui;
		if (!row.vpx.empty() && used + 40 * ui < textW)
			draw->AddText(look::Small, look::Small->FontSize, {x + used, y}, look::U32(look::Muted, 0.8f),
			              look::Fit(look::Small, row.vpx + (row.rom.empty() || row.state == "missing" ? "" : "  +  " + row.rom), textW - used).c_str());
		y += look::Small->FontSize + 5 * ui;
		draw->AddText(look::Small, look::Small->FontSize, {x, y}, look::U32(row.state == "missing" || row.state == "failed" ? look::Text : look::Muted),
		              row.message.c_str(), nullptr, textW);

		float bx = start.x + wide - inner - buttons, by = start.y + (high - ImGui::GetFrameHeight()) / 2;
		if (inLibrary)
		{
			ImGui::SetCursorPos({bx, by});
			if (look::Primary("Play"))
				action.play = row.id + ".DAT";
			bx += ButtonWidth("Play") + 8 * ui;
		}
		if (canAgain)
		{
			ImGui::SetCursorPos({bx, by});
			if (ImGui::Button("Convert again"))
				vpxtables::Again(row.id);
			bx += ButtonWidth("Convert again") + 8 * ui;
		}
		ImGui::SetCursorPos({bx, by});
		bool last = ImGui::Button(lastLabel);
		if (last && offered)
			vpxtables::Again(row.id);
		else if (last)
		{
			asking = row.id.empty() ? "" : row.id;
			openAsk = !asking.empty();
			if (asking.empty()) // no table at all: only its file can be taken away, by hand
				OpenFolder(vpxtables::Home());
		}
		ImGui::SetCursorPos({start.x, start.y + high + 10 * ui});
		ImGui::PopID();
	}
	if (!vpxtables::Others.empty())
	{
		ImGui::Dummy({1, 4 * ui});
		ImGui::TextUnformatted("Other files");
		ImGui::PushFont(look::Small);
		ImGui::PushTextWrapPos(wide);
		for (auto& other : vpxtables::Others)
			ImGui::TextDisabled("%s: %s", other.name.c_str(), other.message.c_str());
		ImGui::PopTextWrapPos();
		ImGui::PopFont();
	}
#ifdef _WIN32
	ImGui::Dummy({1, 4 * ui});
	if (ImGui::Button("Open the folder with these files"))
	{
		std::error_code ec;
		fs::create_directories(vpxtables::Home(), ec);
		OpenFolder(vpxtables::Home());
	}
#endif
	if (openAsk)
		ImGui::OpenPopup("remove table");
	if (ImGui::BeginPopup("remove table"))
	{
		const vpxtables::Row* row = nullptr;
		for (auto& r : vpxtables::Rows)
			if (r.id == asking)
				row = &r;
		if (!row)
			ImGui::CloseCurrentPopup();
		else
		{
			ImGui::PushFont(look::Bold);
			ImGui::Text("Remove %s?", row->title.c_str());
			ImGui::PopFont();
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420 * ui);
			ImGui::TextDisabled("The copies Full Tilt keeps are deleted. Your own files elsewhere, ROM sets and scores stay.");
			ImGui::PopTextWrapPos();
			ImGui::Dummy({1, 2 * ui});
			if (ImGui::Button("Remove it from the library"))
			{
				action.remove = row->id;
				action.card = true;
				ImGui::CloseCurrentPopup();
			}
			if (!row->vpx.empty() && row->where.empty())
			{
				ImGui::SameLine();
				if (ImGui::Button("Only the .vpx, keep playing"))
				{
					action.remove = row->id;
					ImGui::CloseCurrentPopup();
				}
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("Saves space. The table stays as it is and gets no newer versions.");
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
				ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::EndChild();
	return action;
}

// "Find tables": the community's list, what Full Tilt makes of each table, and the way to its page
static VpxAction DrawFindScreen(const std::vector<Table>& tables, ImVec2 at, ImVec2 size, float ui)
{
	VpxAction action;
	const float inner = 16 * ui, round = 10 * ui;
	catalogue::Open(vpxtables::Home() / "_data");
	auto state = catalogue::Poll();
	static char words[128] = "";
	static bool fullOnly = false;
	static size_t asking = 0;
	bool openVersions = false;

	ImGui::SetCursorPos(at);
	ImGui::SetNextItemWidth(std::min(340 * ui, size.x * 0.45f));
	ImGui::InputTextWithHint("##search", "Search by name, maker or year", words, sizeof words);
	ImGui::SameLine(0, 16 * ui);
	ImGui::Checkbox("Full rules only", &fullOnly);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Tables that play with their real rules in Full Tilt. The others can be converted too, with simple rules.");
	const char* pick = "Add new downloads by themselves";
	float pickW = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(pick).x;
	ImGui::SameLine(0, 16 * ui);
	if (ImGui::GetCursorPosX() + pickW > at.x + size.x)
		pick = "Add downloads"; // a small window
	static int watch = -1;
	if (watch < 0)
		watch = vpxtables::WatchWanted();
	bool on = watch == 1;
	if (ImGui::Checkbox(pick, &on))
	{
		watch = on;
		vpxtables::SetWatch(on);
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("When a table or a ROM set for one arrives in your Downloads folder, Full Tilt takes it in and converts it.\n"
		                  "Other downloads are left alone.");
	auto open = [](const catalogue::Version& v)
	{
		vpxtables::PageOpened();
		SDL_OpenURL(v.url.c_str());
	};

	const float noteH = look::Small->FontSize + 8 * ui;
	float top = at.y + ImGui::GetFrameHeight() + 12 * ui;
	ImGui::SetCursorPos({at.x, top});
	ImGui::BeginChild("find tables", {size.x, std::max(80 * ui, at.y + size.y - top - noteH)}, false);
	auto& all = catalogue::Entries();
	if (state != catalogue::State::Ready)
	{
		ImGui::Dummy({1, 16 * ui});
		if (state == catalogue::State::Failed)
		{
			ImGui::TextColored(look::Red, "The list of tables could not be fetched: %s.", catalogue::Error().c_str());
			if (ImGui::Button("Try again"))
				catalogue::Open(vpxtables::Home() / "_data");
		}
		else
			ImGui::TextDisabled("Fetching the list of tables...");
	}
	else
	{
		std::vector<size_t> shown;
		std::vector<std::string> wanted;
		{
			auto text = catalogue::Lower(words) + " ";
			std::string word;
			for (char c : text)
				if (c != ' ')
					word += c;
				else if (!word.empty())
				{
					wanted.push_back(word);
					word.clear();
				}
		}
		for (size_t n = 0; n < all.size(); n++)
			if ((!fullOnly || !all[n].dat.empty()) &&
				std::all_of(wanted.begin(), wanted.end(), [&](const std::string& word) { return all[n].search.find(word) != std::string::npos; }))
				shown.push_back(n);
		if (shown.empty())
			ImGui::TextDisabled("No table like that in the list.");
		const float high = 12 * ui + look::Bold->FontSize + 5 * ui + look::Small->FontSize + 12 * ui, step = high + 8 * ui;
		const float wide = ImGui::GetContentRegionAvail().x - 6 * ui;
		auto* draw = ImGui::GetWindowDrawList();
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8 * ui, 0});
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(shown.size()), step);
		while (clipper.Step())
			for (int n = clipper.DisplayStart; n < clipper.DisplayEnd; n++)
			{
				auto& e = all[shown[n]];
				ImGui::PushID(static_cast<int>(shown[n]));
				bool full = !e.dat.empty(), have = false;
				for (auto& t : tables)
					have |= full && t.DataFound && Upper(t.Data) == e.dat;
				auto start = ImGui::GetCursorPos();
				auto a = ImGui::GetCursorScreenPos();
				ImVec2 b{a.x + wide, a.y + high};
				draw->AddRectFilled(a, b, look::U32(look::Card), round);
				draw->AddRect(a, b, look::U32(full ? look::Gold : look::Line, full ? 0.5f : 1), round);

				auto& best = e.versions.front();
				bool direct = best.tested || e.versions.size() == 1;
				bool several = e.versions.size() > 1;
				char count[40];
				std::snprintf(count, sizeof count, "Versions (%d)", static_cast<int>(e.versions.size()));
				float buttons = (have ? ButtonWidth("Play") : 0) + (direct ? ButtonWidth("Open page") : 0) + (several ? ButtonWidth(count) : 0) +
					8 * ui * (have + direct + several - 1);
				float textW = wide - inner * 2 - buttons - 16 * ui;
				float x = a.x + inner, y = a.y + 12 * ui;
				auto title = look::Fit(look::Bold, e.name, textW);
				draw->AddText(look::Bold, look::Bold->FontSize, {x, y}, look::U32(look::Text), title.c_str());
				float after = look::Bold->CalcTextSizeA(look::Bold->FontSize, FLT_MAX, 0, title.c_str()).x + 12 * ui;
				if (after + 60 * ui < textW)
					draw->AddText(look::Small, look::Small->FontSize, {x + after, y + look::Bold->FontSize - look::Small->FontSize - 1 * ui},
					              look::U32(look::Muted), look::Fit(look::Small, e.maker, textW - after).c_str());
				y += look::Bold->FontSize + 5 * ui;
				const char* label = have ? "In your library" : full ? "Full rules" : "Simple rules";
				auto color = have ? look::Green : full ? look::Gold : look::Muted;
				float r = look::Small->FontSize * 0.2f;
				draw->AddCircleFilled({x + r, y + look::Small->FontSize * 0.55f}, r, look::U32(color));
				draw->AddText(look::Small, look::Small->FontSize, {x + r * 2 + 6 * ui, y}, look::U32(color), label);
				float used = r * 2 + 6 * ui + look::Small->CalcTextSizeA(look::Small->FontSize, FLT_MAX, 0, label).x + 14 * ui;
				std::string about = full ? "Made for version " + e.madeFor + ". Also needs " + e.needs + "." :
					several ? "by " + best.authors + " and more versions" : "by " + best.authors + ", " + best.site;
				if (used + 40 * ui < textW)
					draw->AddText(look::Small, look::Small->FontSize, {x + used, y}, look::U32(look::Muted, 0.85f),
					              look::Fit(look::Small, about, textW - used).c_str());

				float bx = start.x + wide - inner - buttons, by = start.y + (high - ImGui::GetFrameHeight()) / 2;
				if (have)
				{
					ImGui::SetCursorPos({bx, by});
					if (look::Primary("Play"))
						action.play = e.dat;
					bx += ButtonWidth("Play") + 8 * ui;
				}
				if (direct)
				{
					ImGui::SetCursorPos({bx, by});
					if (full && !have ? look::Primary("Open page") : ImGui::Button("Open page"))
						open(best);
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", best.url.c_str());
					bx += ButtonWidth("Open page") + 8 * ui;
				}
				if (several)
				{
					ImGui::SetCursorPos({bx, by});
					if (ImGui::Button(count))
					{
						asking = shown[n];
						openVersions = true;
					}
				}
				ImGui::SetCursorPos({start.x, start.y + step});
				ImGui::PopID();
			}
		clipper.End();
		ImGui::PopStyleVar();
	}
	if (openVersions)
		ImGui::OpenPopup("versions");
	ImGui::SetNextWindowSizeConstraints({0, 0}, {std::max(300 * ui, size.x - 40 * ui), 420 * ui});
	if (ImGui::BeginPopup("versions"))
	{
		if (asking < all.size())
		{
			auto& e = all[asking];
			ImGui::PushFont(look::Bold);
			ImGui::TextUnformatted(e.name.c_str());
			ImGui::PopFont();
			if (!e.dat.empty())
				ImGui::TextDisabled("Full rules need version %s. Others may not convert.", e.madeFor.c_str());
			for (size_t n = 0; n < e.versions.size(); n++)
			{
				auto& v = e.versions[n];
				ImGui::PushID(static_cast<int>(n));
				if (v.tested ? look::Primary("Open page") : ImGui::Button("Open page"))
				{
					open(v);
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				ImGui::AlignTextToFramePadding();
				auto text = v.name + "  by " + v.authors + "  (" + v.site + ")" + (v.about.empty() ? "" : "  " + v.about);
				ImGui::TextUnformatted(look::Fit(look::Body, text, std::max(200 * ui, size.x - 240 * ui)).c_str());
				ImGui::PopID();
			}
		}
		else
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::EndChild();
	ImGui::SetCursorPos({at.x, at.y + size.y - noteH + 6 * ui});
	ImGui::PushFont(look::Small);
	const std::string note = "Pages open in your browser; most sites want you to sign in there. The tables are their authors' work. "
		"List: Virtual Pinball Spreadsheet, made by the community.";
	ImGui::TextDisabled("%s", look::Fit(look::Small, note, size.x).c_str());
	ImGui::PopFont();
	return action;
}

// True once the game started from the launcher has closed (then the launcher window comes back)
static bool GameJustClosed()
{
#ifdef _WIN32
	if (RunningGame && WaitForSingleObject(RunningGame, 0) == WAIT_OBJECT_0)
	{
		CloseHandle(RunningGame);
		RunningGame = nullptr;
		return true;
	}
#else
	if (RunningGame > 0 && waitpid(RunningGame, nullptr, WNOHANG) == RunningGame)
	{
		RunningGame = 0;
		return true;
	}
#endif
	return false;
}


// "Compile Epic Pinball tables" / "Compile 3-D Ultra Pinball": runs epic/tools/build_epic.py or
// sierra/tools/build_sierra.py in the background. They recompile the user's own game programs to C and build
// EpicPinball / UltraPinball next to the launcher (Python 3 and a C compiler are needed). Output goes to
// EpicBuild.log / SierraBuild.log; the last line is shown under the button while it runs.
namespace epicbuild
{
	struct Game { const char* folder; const char* script; const char* log; const char* name; const char* button; };
	static const Game Epic{"epic", "build_epic.py", "EpicBuild.log", "Epic Pinball", "Compile Epic Pinball tables"};
	static const Game Sierra{"sierra", "build_sierra.py", "SierraBuild.log", "3-D Ultra Pinball", "Compile 3-D Ultra Pinball"};
	static const Game* game = &Epic;     // the one being (or last) built

	static bool running = false;
	static std::string status;
	static float fraction = 0;       // progress bar: last "PROGRESS <0..1> <step>" line from build_epic.py
	static std::string step;
	static fs::path logFile;
#ifdef _WIN32
	static HANDLE proc = nullptr;
#else
	static pid_t pid = 0;
#endif

	static fs::path ToolsDir(const fs::path& basePath, const Game& g = Epic)
	{
		std::error_code ec;
		for (auto dir : {basePath / g.folder, basePath.parent_path() / g.folder, basePath.parent_path().parent_path() / g.folder})
			if (fs::exists(dir / "tools" / g.script, ec))
				return dir;
		return {};
	}

	enum class Job { Build, Install };
	static Job job = Job::Build;

#ifdef _WIN32
	// Tools installed while the launcher runs ("Install build tools") are not on its PATH yet: reload it.
	static void RefreshPath()
	{
		std::string path;
		char buf[32767];
		DWORD size = sizeof buf;
		if (RegGetValueA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path",
		                 RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
			path += buf;
		size = sizeof buf;
		if (RegGetValueA(HKEY_CURRENT_USER, "Environment", "Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buf,
		                 &size) == ERROR_SUCCESS)
			path += std::string(";") + buf;
		char expanded[32767];
		if (ExpandEnvironmentStringsA(path.c_str(), expanded, sizeof expanded))
			path = expanded;
		if (auto local = getenv("LOCALAPPDATA"))
			path += std::string(";") + local + "\\Microsoft\\WinGet\\Links";
		if (!path.empty())
			SetEnvironmentVariableA("PATH", path.c_str());
	}

	// "py -3", a user install from python.org, or python.exe on PATH (not the Microsoft Store stub)
	static std::string FindPython()
	{
		char found[MAX_PATH]{};
		if (SearchPathA(nullptr, "py.exe", nullptr, MAX_PATH, found, nullptr))
			return std::string("\"") + found + "\" -3";
		if (auto local = getenv("LOCALAPPDATA"))
		{
			std::error_code ec;
			fs::path best;
			for (auto& entry : fs::directory_iterator(fs::path(local) / "Programs" / "Python", ec))
				if (fs::exists(entry.path() / "python.exe", ec) && Upper(entry.path().filename().string()).rfind("PYTHON3", 0) == 0)
					if (best.empty() || entry.path().filename().string() > best.parent_path().filename().string())
						best = entry.path() / "python.exe";
			if (!best.empty())
				return "\"" + best.string() + "\"";
		}
		if (SearchPathA(nullptr, "python.exe", nullptr, MAX_PATH, found, nullptr) &&
			Upper(found).find("WINDOWSAPPS") == std::string::npos)
			return std::string("\"") + found + "\"";
		return "";
	}

	// run a command line without a console window, stdout+stderr into logFile
	static std::string RunLogged(std::string cmd, const fs::path& dir)
	{
		SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
		HANDLE log = CreateFileA(logFile.string().c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
		                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (log == INVALID_HANDLE_VALUE)
			return "Could not write " + logFile.filename().string();
		STARTUPINFOA si{};
		si.cb = sizeof si;
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = si.hStdError = log;
		PROCESS_INFORMATION pi{};
		BOOL ok = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
		                         dir.string().c_str(), &si, &pi);
		CloseHandle(log);
		if (!ok)
			return "Could not start it (error " + std::to_string(GetLastError()) + ")";
		CloseHandle(pi.hThread);
		proc = pi.hProcess;
		return "";
	}
#else
	static std::string RunLogged(const std::vector<std::string>& args, const fs::path& dir, const char* missing)
	{
		pid = fork();
		if (pid == 0)
		{
			if (chdir(dir.c_str()) != 0 || !freopen(logFile.c_str(), "w", stdout) || !freopen(logFile.c_str(), "a", stderr))
				_exit(1);
			std::vector<char*> argv;
			for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
			argv.push_back(nullptr);
			execvp(argv[0], argv.data());
			printf("ERROR: %s\n", missing);
			_exit(1);
		}
		return pid < 0 ? "Could not start it" : "";
	}
#endif

	static void Started(Job j)
	{
		job = j;
		running = true;
		status.clear();
		fraction = 0;
		step = "Starting...";
	}

	static std::string Start(const fs::path& basePath, const fs::path& gameDir, const Game& g = Epic)
	{
		std::error_code ec;
		if (running)
			return "";
		std::string name = g.name;
		if (!fs::exists(gameDir / "table.ini", ec))
			return "No " + name + " found: copy your " + name + " folder (or CD image) into \"Put game files here\" and click "
				"\"Scan for new game files\" first.";
		auto tools = ToolsDir(basePath, g);
		if (tools.empty())
			return std::string("The ") + g.folder + " folder (build tools) is missing next to the launcher.";
		if (ToolsDir(basePath, Epic).empty())
			return "The epic folder (build tools) is missing next to the launcher.";
		auto script = (tools / "tools" / g.script).string();
		logFile = basePath / g.log;
		game = &g;
		ftlog::Line("Compiling " + name + ": " + script);
#ifdef _WIN32
		RefreshPath();
		auto py = FindPython();
		if (py.empty())
			return "Python 3 is needed to compile " + name + ": click \"Install build tools\" first.";
		auto err = RunLogged(py + " -u \"" + script + "\" --game \"" + gameDir.string() + "\" --out \"" + basePath.string() + "\"",
		                     basePath);
#else
		auto missing = "Python 3 is needed to compile " + name;
		auto err = RunLogged({"python3", "-u", script, "--game", gameDir.string(), "--out", basePath.string()}, basePath,
		                     missing.c_str());
#endif
		if (!err.empty())
			return "Could not start the build: " + err;
		Started(Job::Build);
		return "";
	}

	// "Install build tools": Python 3, a C compiler and capstone (Windows: winget, current user only)
	static std::string StartInstall(const fs::path& basePath)
	{
		if (running)
			return "";
		auto epic = ToolsDir(basePath);
		if (epic.empty())
			return "The epic folder (build tools) is missing next to the launcher.";
		logFile = basePath / "EpicTools.log";
#ifdef _WIN32
		auto script = (epic / "tools" / "install_build_tools.ps1").string();
		ftlog::Line("Installing build tools: " + script);
		auto err = RunLogged("powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script + "\"",
		                     basePath);
		if (!err.empty())
			return "Could not start the installer: " + err;
		Started(Job::Install);
		return "";
#else
		return "On Linux and macOS, install Python 3, a C compiler and SDL2 development files with your package manager "
			"(for example: sudo apt install python3 python3-pip gcc libsdl2-dev), then pip install capstone.";
#endif
	}

	// read the newest PROGRESS line of the log into fraction/step
	static void ReadProgress()
	{
		std::ifstream in(logFile);
		std::string line;
		while (std::getline(in, line))
		{
			if (line.rfind("PROGRESS ", 0) != 0)
				continue;
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			auto rest = line.substr(9);
			auto sp = rest.find(' ');
			fraction = std::strtof(rest.c_str(), nullptr);
			step = sp == std::string::npos ? "" : rest.substr(sp + 1);
		}
	}

	static std::string LastLine(bool errorsOnly)
	{
		std::ifstream in(logFile);
		std::string line, last;
		while (std::getline(in, line))
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			if (!line.empty() && line.rfind("PROGRESS ", 0) != 0 && (!errorsOnly || line.rfind("ERROR", 0) == 0))
				last = line;
		}
		return last;
	}

	// call every frame; returns true once when a build has just finished successfully
	static bool Poll()
	{
		if (!running)
			return false;
		bool done = false;
#ifdef _WIN32
		done = WaitForSingleObject(proc, 0) == WAIT_OBJECT_0;
		if (done)
		{
			CloseHandle(proc);
			proc = nullptr;
		}
#else
		done = waitpid(pid, nullptr, WNOHANG) == pid;
#endif
		ReadProgress();
		auto last = LastLine(false);
		if (!done)
			return false;
		running = false;
		if (last.rfind("DONE", 0) == 0)
		{
			status = job == Job::Install ? "Build tools are installed. Click a \"Compile\" button next."
			                             : std::string(game->name) + " is built. Click its card to play.";
			ftlog::Line(job == Job::Install ? "Build tools installed" : std::string(game->name) + " build finished");
			return job == Job::Build;
		}
		auto err = LastLine(true);
		status = std::string(job == Job::Install ? "Install failed: " : "Build failed: ") + (err.empty() ? last : err) +
			"  (details in " + logFile.filename().string() + ")";
		ftlog::Line(std::string(game->name) + " build failed: " + status);
		return false;
	}
}

// "Report a problem": gathers the logs and settings into one zip next to the programs, so it can be attached to a
// GitHub issue or sent along. Game data is never included.
static std::string MakeProblemReport(const fs::path& basePath, const std::vector<Table>& tables)
{
	std::error_code ec;
	auto folder = basePath / "Problem report";
	fs::remove_all(folder, ec);
	fs::create_directories(folder, ec);
	for (auto& entry : fs::directory_iterator(basePath, ec))
	{
		auto ext = entry.path().extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
		if (entry.is_regular_file(ec) && (ext == ".log" || entry.path().filename() == "FullTiltWindow.txt"))
			fs::copy_file(entry.path(), folder / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
	}
	if (char* pref = SDL_GetPrefPath("", "SpaceCadetPinball"))
	{
		fs::copy_file(fs::path(pref) / "imgui_pb.ini", folder / "settings (imgui_pb.ini).txt", fs::copy_options::overwrite_existing, ec);
		SDL_free(pref);
	}
	{
		std::ofstream info(folder / "summary.txt");
		info << "Full Tilt Native " << updater::CurrentVersion << "\n";
		info << "Program folder: " << basePath.string() << "\n\nTables:\n";
		for (auto& t : tables)
			info << "  " << t.Name << " (" << t.Data << ") - " << (t.DataFound ? "data found" : "DATA MISSING") << " - " << t.Status << "\n";
	}
	fs::copy_file(vpxtables::Home() / "_data" / "state.txt", folder / "visual pinball tables.txt", fs::copy_options::overwrite_existing, ec);
	auto zip = basePath / "FullTiltReport.zip";
	fs::remove(zip, ec);
#ifdef _WIN32
	auto tar = std::string(getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows") + "\\System32\\tar.exe";
	bool zipped = updater::RunHidden("\"" + tar + "\" -a -c -f \"" + zip.string() + "\" -C \"" + folder.string() + "\" *", basePath.string());
	if (zipped)
	{
		fs::remove_all(folder, ec);
		ShellExecuteA(nullptr, "open", "explorer.exe", ("/select,\"" + zip.string() + "\"").c_str(), nullptr, SW_SHOWNORMAL);
		return "Saved FullTiltReport.zip (logs and settings only). Attach it to a GitHub issue or send it along.";
	}
#endif
	OpenFolder(folder);
	return "Saved the \"Problem report\" folder (logs and settings only).";
}

#ifdef _WIN32
static const char* EpicExeName = "EpicPinball.exe";
static const char* UltraExeName = "UltraPinball.exe";
#else
static const char* EpicExeName = "EpicPinball";
static const char* UltraExeName = "UltraPinball";
#endif

static std::string Launch(const fs::path& engineExe, const Table& t, const std::string& windowSpot)
{
	fs::path exe = engineExe;
	if (t.Engine == "epic")
	{
		exe = engineExe.parent_path() / EpicExeName;
		if (!fs::exists(exe))
			return "Epic Pinball isn't built on this computer yet: click \"Compile Epic Pinball tables\" at the bottom.";
	}
	if (t.Engine == "sierra")
	{
		exe = engineExe.parent_path() / UltraExeName;
		if (!fs::exists(exe))
			return "3-D Ultra Pinball isn't built on this computer yet: click \"Compile 3-D Ultra Pinball\" at the bottom.";
	}
	ftlog::Line("Launching " + t.Name + " in " + t.Folder.string() + ": " + exe.string() + " " + t.Args);
	if (t.Engine == "addiction")
		return t.Name + " can't be played yet: Addiction Pinball needs its own engine (planned). Its files are stored and ready.";
	if (!fs::exists(exe))
		return "Game program not found: " + exe.string();
	if (!t.DataFound)
		return "Table data not found: " + (t.Folder / t.Data).string();
#ifdef _WIN32
	std::string cmd = "\"" + exe.string() + "\" " + t.Args + " --from-launcher --window " + windowSpot;
	std::string dir = t.Folder.string();
	STARTUPINFOA si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi))
		return "Could not start the game (error " + std::to_string(GetLastError()) + ")";
	CloseHandle(pi.hThread);
	if (RunningGame)
		CloseHandle(RunningGame);
	RunningGame = pi.hProcess;
#else
	auto pid = fork();
	if (pid > 0)
		RunningGame = pid;
	if (pid == 0)
	{
		if (chdir(t.Folder.c_str()) != 0)
			_exit(1);
		std::vector<std::string> parts;
		std::string part;
		for (char c : t.Args + " ")
			if (c == ' ') { if (!part.empty()) parts.push_back(part); part.clear(); }
			else part += c;
		std::vector<char*> argv{const_cast<char*>(exe.c_str())};
		parts.push_back("--from-launcher");
		parts.push_back("--window");
		parts.push_back(windowSpot);
		for (auto& p : parts) argv.push_back(p.data());
		argv.push_back(nullptr);
		execv(exe.c_str(), argv.data());
		_exit(1);
	}
#endif
	return "";
}

int main(int argc, char** argv)
{
	// --window x,y,w,h: started again after an update, in the place of the one before
	std::string commandLine;
#ifdef _WIN32
	(void)argc;
	(void)argv;
	commandLine = GetCommandLineA();
#else
	for (int i = 1; i < argc; i++)
		commandLine += std::string(argv[i]) + " ";
#endif
	ftlog::Init("FullTiltPinball.log", (std::string("Full Tilt Native launcher ") + updater::CurrentVersion).c_str());
	if (SDL_Init(SDL_INIT_VIDEO) != 0)
	{
		ftlog::Line(std::string("Could not start SDL: ") + SDL_GetError());
		return 1;
	}
	char* base = SDL_GetBasePath();
	fs::path basePath = base ? base : "./";
	SDL_free(base);
	updater::CleanupOldFiles(basePath);
	updater::CheckAsync();
#ifdef _WIN32
	fs::path gameExe = basePath / "FullTiltEngine.exe";
#else
	fs::path gameExe = basePath / "FullTiltEngine";
#endif

	auto window = SDL_CreateWindow("Full Tilt! Pinball - Table Library", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                               1120, 720, SDL_WINDOW_RESIZABLE);
	{
		int x, y, width, height;
		auto at = commandLine.find("--window ");
		if (at != std::string::npos && std::sscanf(commandLine.c_str() + at, "--window %d,%d,%d,%d", &x, &y, &width, &height) == 4 &&
			width > 100 && height > 100)
		{
			SDL_SetWindowSize(window, width, height);
			SDL_SetWindowPosition(window, x, y);
		}
	}
	SDL_SetWindowMinimumSize(window, 720, 500);
	auto renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!renderer)
		renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);

	std::vector<Table> tables;
	auto tablesDir = basePath / "tables";
	auto dropDir = basePath / "Put game files here";
	auto loadTables = [&]()
	{
		for (auto& t : tables)
			if (t.Texture)
				SDL_DestroyTexture(t.Texture);
		tables.clear();
		std::error_code ec;
		// Marble Drop file names, to hide level "tables" an earlier version imported by mistake (they are only copies
		// the importer made; nothing is deleted)
		std::set<std::string> marbleFiles;
		auto marbleStore = tablesDir / "_MarbleDrop";
		if (fs::exists(marbleStore, ec))
			for (auto it = fs::recursive_directory_iterator(marbleStore, fs::directory_options::skip_permission_denied, ec);
			     it != fs::recursive_directory_iterator(); it.increment(ec))
				if (!ec && it->is_regular_file(ec))
					marbleFiles.insert(Upper(it->path().filename().string()));
		if (fs::exists(tablesDir, ec))
			for (auto& entry : fs::directory_iterator(tablesDir, ec))
				if (entry.is_directory(ec) && entry.path().filename().string()[0] != '_')
				{
					auto t = ReadTable(entry.path());
					bool knownTable = false;
					for (auto& k : KnownTables)
						knownTable |= Upper(t.Data) == k.Dat;
					if (!knownTable && t.DataFound &&
						(marbleFiles.count(Upper(t.Data)) || IsMarbleDropData(t.Folder / t.Data)))
						continue;
					if (auto known = ImportedAsUnknown(t))
						if (fs::exists(tablesDir / known->Folder / known->Dat, ec) && !fs::equivalent(t.Folder, tablesDir / known->Folder, ec))
							continue; // the same table a second time, see AdoptOldImports
					tables.push_back(t);
				}
		for (auto& t : tables)
			for (auto& k : KnownTables)
				if (Upper(t.Data) == k.Dat)
					t.Status = OldNewYork(t) ? OldFilesStatus : OldConversion(t) ? OldFilesStatus : k.Status; // status follows the program version, not the table.ini written at import
		std::sort(tables.begin(), tables.end(), [](const Table& a, const Table& b)
		{
			return a.Order != b.Order ? a.Order < b.Order : a.Name < b.Name;
		});
		{
			// the user's own order and hidden tables; tables added later keep their default place after those
			auto prefs = LoadLibraryPrefs(tablesDir);
			auto rank = [&](const Table& t)
			{
				auto it = std::find(prefs.order.begin(), prefs.order.end(), t.Folder.filename().string());
				return it == prefs.order.end() ? prefs.order.size() : static_cast<size_t>(it - prefs.order.begin());
			};
			std::stable_sort(tables.begin(), tables.end(), [&](const Table& a, const Table& b) { return rank(a) < rank(b); });
			for (auto& t : tables)
				t.Hidden = prefs.hidden.count(t.Folder.filename().string()) > 0;
		}
		for (auto& t : tables)
			if (t.Engine != "sierra")
				EnsureMusicFolder(t.Folder, t.Name);
		LoadHighScores(tables);
		for (auto& t : tables)
			for (auto picture : {t.Preview, std::string("icon.bmp")})
			{
				if (picture.empty() || t.Texture)
					continue;
				if (auto surface = SDL_LoadBMP((t.Folder / picture).string().c_str()))
				{
					t.Texture = SDL_CreateTextureFromSurface(renderer, surface);
					SDL_FreeSurface(surface);
				}
			}
	};
	std::string importReport;
	auto scan = [&]()
	{
		std::string found;
		AdoptOldImports(tablesDir);
		int count = ImportGameFiles(dropDir, tablesDir, found);
		count += ImportConverted(tablesDir, found);
		importReport = count ? "Added: " + found : "";
		loadTables();
		ftlog::Line("Tables: " + std::to_string(tables.size()) + (count ? ", imported " + found : ""));
		for (auto& t : tables)
			if (!t.DataFound)
				ftlog::Line("Table " + t.Name + " is missing " + t.Data);
	};
	vpxtables::Init(basePath);
	scan();
	if (vpxtables::HasFiles() && vpxtables::ConverterReady())
		vpxtables::Check(); // a newer Full Tilt may convert them better

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	look::Style();
	ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
	ImGui_ImplSDLRenderer_Init(renderer);
	look::BuildFonts(1.0f, false);

	std::string message;
	bool running = true;
	bool updateLater = false, restartLater = false, askedForUpdates = false;
	bool cleaned = false;
	bool vpxScreen = commandLine.find("--vpx") != std::string::npos; // which of the two screens is shown
	bool vpxFind = commandLine.find("--find") != std::string::npos;  // its half with the list of tables to get
	bool tablesWaiting = false;                                      // converted while a table was played
	std::vector<fs::path> dropped;
	if (auto test = getenv("FTN_DROP")) // development: a file or folder, as if it were dropped on the window
		dropped.push_back(fs::u8path(test));
	while (running)
	{
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			ImGui_ImplSDL2_ProcessEvent(&event);
			if (event.type == SDL_QUIT)
				running = false;
			if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE && !ImGui::GetIO().WantTextInput &&
				!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
				running = false;
			if (event.type == SDL_DROPFILE)
			{
				dropped.push_back(fs::u8path(event.drop.file));
				SDL_free(event.drop.file);
			}
			// Back from a game: refresh the high scores shown on the cards
			if (event.type == SDL_WINDOWEVENT &&
				(event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || event.window.event == SDL_WINDOWEVENT_RESTORED))
				LoadHighScores(tables);
		}
		if (!dropped.empty())
		{
			vpxScreen = true;
			vpxFind = false;
			vpxtables::Take(dropped);
			dropped.clear();
		}
		switch (vpxtables::Poll())
		{
		case vpxtables::News::GameFiles:
			for (auto& k : KnownTables) // dropped in again on purpose
				vpxtables::SetRemoved(k.Dat, false);
			scan();
			if (importReport.empty())
				importReport = "Nothing new in it: those tables are in your library already, or it holds none.";
			vpxScreen = false;
			break;
		case vpxtables::News::Tables:
			tablesWaiting = true;
			break;
		default:
			break;
		}
		if (tablesWaiting && !RunningGame)
		{
			tablesWaiting = false;
			std::string found;
			if (ImportConverted(tablesDir, found))
			{
				importReport = "Ready to play: " + found;
				ftlog::Line("Converted " + found);
				loadTables();
			}
		}
		if (GameJustClosed())
		{
			ftlog::Line("Game closed, back to the table library");
			// Reappear where the table window was
			std::ifstream spot(basePath / "FullTiltWindow.txt");
			int x, y, width, height;
			char comma;
			if (spot >> x >> comma >> y >> comma >> width >> comma >> height && width > 100 && height > 100)
			{
				SDL_SetWindowSize(window, width, height);
				SDL_SetWindowPosition(window, x, y);
			}
			SDL_ShowWindow(window);
			SDL_RestoreWindow(window);
			SDL_RaiseWindow(window);
			LoadHighScores(tables);
		}
		if (!cleaned && SDL_GetTicks() > 5000 && updater::Get().state != updater::State::Installing)
		{
			cleaned = true; // the launcher before us has ended by now, so its file can go too
			updater::CleanupOldFiles(basePath);
		}
		int w, h;
		SDL_GetRendererOutputSize(renderer, &w, &h);
		{
			// Fonts follow the window size (rebuilt in steps, before the frame starts)
			float wanted = std::max(1.0f, std::min(w / 1120.0f, h / 720.0f));
			wanted = std::round(wanted * 4) / 4;
			if (wanted != look::BuiltScale)
				look::BuildFonts(wanted, true);
		}
		const float ui = look::BuiltScale;
		const float pad = 28 * ui;

		ImGui_ImplSDLRenderer_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({static_cast<float>(w), static_cast<float>(h)});
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
		ImGui::Begin("library", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();
		auto* draw = ImGui::GetWindowDrawList();
		static bool showHidden = false;
		int hiddenCount = 0;
		for (auto& t : tables)
			hiddenCount += t.Hidden ? 1 : 0;
		if (epicbuild::Poll())
			loadTables();

		// ---- Header: the title, the actions -----------------------------------------------------------------
		const float headerH = 84 * ui;
		draw->AddRectFilled({0, 0}, {static_cast<float>(w), headerH}, look::U32(look::Panel));
		draw->AddRectFilledMultiColor({0, headerH - 3 * ui}, {static_cast<float>(w), headerH}, look::U32(look::Gold),
		                              look::U32(look::Gold, 0.0f), look::U32(look::Gold, 0.0f), look::U32(look::Gold));
		ImGui::SetCursorPos({pad, 14 * ui});
		ImGui::PushFont(look::Title);
		ImGui::TextColored(look::Gold, "FULL TILT!");
		if (w >= 900 * ui) // else the two screens' names need the room
		{
			ImGui::SameLine(0, 10 * ui);
			ImGui::TextUnformatted("PINBALL");
		}
		ImGui::SameLine(0, 34 * ui);
		float tabX = ImGui::GetCursorPosX();
		ImGui::PopFont();
		ImGui::NewLine();
		ImGui::SetCursorPosY(14 * ui + look::Title->FontSize + ImGui::GetStyle().ItemSpacing.y);
		ImGui::SetCursorPosX(pad);
		ImGui::PushFont(look::Small);
		ImGui::TextDisabled("Table library  \xC2\xB7  %d table%s", static_cast<int>(tables.size() - hiddenCount),
		                    tables.size() - hiddenCount == 1 ? "" : "s");
		ImGui::PopFont();
		for (int n = 0; n < 2; n++)
		{
			// the two screens
			const char* name = n ? "Visual Pinball" : "Tables";
			bool here = vpxScreen == (n == 1);
			auto size = look::Bold->CalcTextSizeA(look::Bold->FontSize, FLT_MAX, 0, name);
			ImGui::SetCursorPos({tabX, 0});
			auto p = ImGui::GetCursorScreenPos();
			if (ImGui::InvisibleButton(name, {size.x + 28 * ui, headerH - 3 * ui}))
				vpxScreen = n == 1;
			bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
			draw->AddText(look::Bold, look::Bold->FontSize, {p.x + 14 * ui, p.y + (headerH - size.y) / 2},
			              look::U32(here || lit ? look::Text : look::Muted), name);
			if (here)
				draw->AddRectFilled({p.x + 8 * ui, p.y + headerH - 6 * ui}, {p.x + size.x + 20 * ui, p.y + headerH}, look::U32(look::Gold), 2 * ui);
			bool asks = false;
			for (auto& row : vpxtables::Rows)
				asks |= n == 1 && row.state == "missing";
			if (asks) // it waits for a file of the user's
				draw->AddCircleFilled({p.x + size.x + 20 * ui, p.y + (headerH - size.y) / 2 + 3 * ui}, 4 * ui, look::U32(look::Amber));
			tabX += size.x + 28 * ui;
		}
		{
			// Right side: add games (the drop folder and scanning), more (building, problems, updates)
			const char* addLabel = "+  Add games";
			const char* moreLabel = "More      ";
			float right = w - pad;
			float bw = ButtonWidth(moreLabel) + ButtonWidth(addLabel) + ImGui::GetStyle().ItemSpacing.x;
			ImGui::SetCursorPos({right - bw, (headerH - ImGui::GetFrameHeight()) / 2});
			if (look::Primary(addLabel))
				ImGui::OpenPopup("add games");
			ImGui::SameLine();
			if (ImGui::Button(moreLabel))
				ImGui::OpenPopup("more");
			{
				// a small down arrow on the button (the font has no arrow glyph)
				auto r = ImGui::GetItemRectMax();
				float s = 5 * ui, cx = r.x - ImGui::GetStyle().FramePadding.x - s, cy = (ImGui::GetItemRectMin().y + r.y) / 2;
				draw->AddTriangleFilled({cx - s, cy - s * 0.5f}, {cx + s, cy - s * 0.5f}, {cx, cy + s * 0.6f},
				                        look::U32(look::Text));
			}
			// both menus hang below the buttons and keep one width, whatever their entries say
			const float menuY = (headerH + ImGui::GetFrameHeight()) / 2 + 6 * ui;
			ImGui::SetNextWindowPos({right, menuY}, ImGuiCond_Always, {1, 0});
			ImGui::SetNextWindowSizeConstraints({400 * ui, 0}, {400 * ui, FLT_MAX});
			if (ImGui::BeginPopup("add games"))
			{
				ImGui::PushFont(look::Small);
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380 * ui);
				ImGui::TextDisabled("Drag a game's folder or a Visual Pinball table into this window. Or copy game folders into the drop folder, then scan.");
				ImGui::PopTextWrapPos();
				ImGui::PopFont();
				ImGui::Separator();
				if (ImGui::MenuItem("Find Visual Pinball tables"))
					vpxScreen = vpxFind = true;
				if (ImGui::MenuItem("Your Visual Pinball tables and ROM sets"))
				{
					vpxScreen = true;
					vpxFind = false;
				}
				if (ImGui::MenuItem("Open the \"Put game files here\" folder"))
					OpenFolder(dropDir);
				if (ImGui::MenuItem("Scan for new game files"))
					scan();
				ImGui::EndPopup();
			}
			ImGui::SetNextWindowPos({right, menuY}, ImGuiCond_Always, {1, 0});
			ImGui::SetNextWindowSizeConstraints({330 * ui, 0}, {330 * ui, FLT_MAX});
			if (ImGui::BeginPopup("more"))
			{
				bool busy = epicbuild::running;
				if (ImGui::MenuItem(busy && epicbuild::game == &epicbuild::Epic ? "Compiling Epic Pinball..." :
				                    "Compile Epic Pinball tables", nullptr, false, !busy))
				{
					auto err = epicbuild::Start(basePath, tablesDir / "EpicPinball");
					if (!err.empty())
						epicbuild::status = err;
				}
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip("Builds EpicPinball from your own Epic Pinball files (needs Python 3 and a C compiler).\n"
					                  "It takes a few minutes; nothing from the game is uploaded or shared.");
				std::error_code uec;
				if (fs::exists(tablesDir / UltraPinballFolder / "table.ini", uec))
				{
					if (ImGui::MenuItem(busy && epicbuild::game == &epicbuild::Sierra ? "Compiling 3-D Ultra Pinball..." :
					                    "Compile 3-D Ultra Pinball", nullptr, false, !busy))
					{
						auto err = epicbuild::Start(basePath, tablesDir / UltraPinballFolder, epicbuild::Sierra);
						if (!err.empty())
							epicbuild::status = err;
					}
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
						ImGui::SetTooltip("Builds UltraPinball from your own 3-D Ultra Pinball files (needs Python 3 and a C\n"
						                  "compiler; \"Install build tools\" sets them up). Takes a minute or two; nothing from\n"
						                  "the game is uploaded or shared.");
				}
				if (ImGui::MenuItem("Install build tools", nullptr, false, !busy))
				{
					auto err = epicbuild::StartInstall(basePath);
					if (!err.empty())
						epicbuild::status = err;
				}
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip("Installs what compiling Epic Pinball and 3-D Ultra Pinball needs, for your user only: Python 3, the GCC C\n"
					                  "compiler (WinLibs) and the capstone module. Uses winget; takes a few minutes.");
				ImGui::Separator();
				if (hiddenCount > 0 || showHidden)
				{
					char label[64];
					std::snprintf(label, sizeof label, "Show hidden tables (%d)", hiddenCount);
					ImGui::MenuItem(label, nullptr, &showHidden);
				}
				{
					auto update = updater::Get();
					bool checking = update.state == updater::State::Checking || update.state == updater::State::Downloading ||
						update.state == updater::State::Installing || update.state == updater::State::Done;
					if (ImGui::MenuItem("Check for updates", nullptr, false, !checking))
					{
						askedForUpdates = true;
						updateLater = false;
						updater::CheckAsync();
					}
				}
				if (ImGui::MenuItem("Report a problem"))
					importReport = MakeProblemReport(basePath, tables);
				ImGui::EndPopup();
			}
		}

		// ---- The message bar: always there and always as high, so nothing below it moves or changes its size -----
		const float contentW = w - pad * 2;
		const float barY = headerH + 12 * ui, barH = 46 * ui;
		{
			auto update = updater::Get();
			ImVec4 color = look::Muted;
			std::string text = vpxScreen ? vpxFind ? "Open a table's page, download it there, and it is added by itself." : "Your Visual Pinball tables. They are kept up to date by themselves." : "Click a table to play. Right-click it to move or hide it.";
			float progress = -1;
			const char *yes = nullptr, *no = nullptr; // the buttons
			std::function<void()> onYes, onNo;
			auto capital = [](std::string words)
			{
				if (!words.empty())
					words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
				return words;
			};
			// the most important one
			if (update.state == updater::State::Downloading || update.state == updater::State::Installing)
			{
				color = look::Gold;
				bool loading = update.state == updater::State::Downloading;
				progress = loading ? update.progress : 1.0f;
				text = loading ? "Downloading " + update.latestVersion + "... " + std::to_string(static_cast<int>(update.progress * 100)) + "%"
				               : "Installing " + update.latestVersion + "...";
				text += "  You can go on playing.";
			}
			else if (!message.empty())
			{
				color = look::Red;
				text = message;
				no = "Close";
				onNo = [&]() { message.clear(); };
			}
			else if (update.state == updater::State::Done && !restartLater)
			{
				color = look::Green;
				text = update.latestVersion + " is installed. It starts the next time you open Full Tilt.";
				yes = "Restart now";
				no = "Later";
				onYes = [&]()
				{
					int wx, wy, ww, wh;
					SDL_GetWindowPosition(window, &wx, &wy);
					SDL_GetWindowSize(window, &ww, &wh);
					SDL_HideWindow(window);
					if (updater::StartProgram(basePath, "FullTiltPinball.exe", "--window " + std::to_string(wx) + "," +
					                          std::to_string(wy) + "," + std::to_string(ww) + "," + std::to_string(wh)))
						running = false;
					else
					{
						SDL_ShowWindow(window);
						message = "Could not restart. Close this window and open Full Tilt again.";
					}
				};
				onNo = [&]() { restartLater = true; };
			}
			else if (epicbuild::running)
			{
				color = look::Gold;
				progress = epicbuild::fraction;
				text = std::to_string(static_cast<int>(epicbuild::fraction * 100 + 0.5f)) + "%  " + epicbuild::step;
			}
			else if (!epicbuild::status.empty())
			{
				bool bad = epicbuild::status.find("failed") != std::string::npos || epicbuild::status.find("needed") != std::string::npos ||
					epicbuild::status.rfind("No ", 0) == 0 || epicbuild::status.rfind("Could not", 0) == 0 ||
					epicbuild::status.find("missing") != std::string::npos;
				color = bad ? look::Red : look::Green;
				text = epicbuild::status;
				no = "Close";
				onNo = []() { epicbuild::status.clear(); };
			}
			else if (vpxtables::Busy() && (vpxScreen || !vpxtables::Rows.empty() || vpxtables::Progress() >= 0) && vpxtables::Step() != "")
			{
				color = look::Gold;
				progress = vpxtables::Progress();
				text = vpxtables::Step();
				if (progress >= 0)
					text += "  " + std::to_string(static_cast<int>(progress * 100 + 0.5f)) + "%   You can go on playing.";
			}
			else if (!vpxtables::Problem.empty())
			{
				color = look::Red;
				text = vpxtables::Problem;
				no = "Close";
				onNo = []() { vpxtables::Problem.clear(); };
			}
			else if (vpxScreen && !vpxtables::ConverterReady())
			{
				color = look::Gold;
				text = "The converter is fetched once, by itself, when you add the first table (about 30 MB).";
				yes = vpxtables::HasFiles() ? "Get it now" : nullptr;
				onYes = []() { vpxtables::GetConverter(); };
			}
			else if (update.state == updater::State::Available && !updateLater)
			{
				color = look::Gold;
				text = "Update available: " + update.latestVersion + "  (you have " + updater::CurrentVersion + ")";
				yes = "Update now";
				no = "Later";
				onYes = [&]()
				{
					askedForUpdates = true;
					updater::InstallAsync(basePath);
				};
				onNo = [&]() { updateLater = true; };
			}
			else if (!importReport.empty())
			{
				color = look::Green;
				text = importReport;
				no = "Close";
				onNo = [&]() { importReport.clear(); };
			}
			else if (askedForUpdates && update.state != updater::State::Available && update.state != updater::State::Done)
			{
				bool failed = update.state == updater::State::Failed;
				color = failed ? look::Red : update.state == updater::State::UpToDate ? look::Green : look::Muted;
				text = capital(update.message);
				no = update.state == updater::State::Checking ? nullptr : "Close";
				onNo = [&]() { askedForUpdates = false; };
			}
			else if (vpxFind && vpxScreen)
				for (auto& row : vpxtables::Rows)
					if (row.state == "missing") // the table came, its ROM set did not
					{
						color = look::Amber;
						text = row.title + ": " + row.message;
						std::string here = " Drop it here."; // that is the other half's place
						if (text.size() > here.size() && text.compare(text.size() - here.size(), here.size(), here) == 0)
							text.resize(text.size() - here.size());
						break;
					}
			std::replace(text.begin(), text.end(), '\n', ' ');

			bool quiet = color.x == look::Muted.x && color.y == look::Muted.y;
			ImGui::SetCursorPos({pad, barY});
			auto p = ImGui::GetCursorScreenPos();
			ImVec2 q{p.x + contentW, p.y + barH};
			const float round = 10 * ui;
			draw->AddRectFilled(p, q, look::U32(quiet ? look::Panel : color, quiet ? 0.55f : 0.10f), round);
			if (progress >= 0)
			{
				draw->PushClipRect(p, {p.x + contentW * std::clamp(progress, 0.0f, 1.0f), q.y}, true);
				draw->AddRectFilled(p, q, look::U32(color, 0.22f), round);
				draw->PopClipRect();
			}
			draw->AddRect(p, q, look::U32(quiet ? look::Line : color, quiet ? 0.6f : 0.45f), round);

			float right = q.x - 7 * ui;
			float buttonY = p.y + (barH - ImGui::GetFrameHeight()) / 2;
			ImGui::PushID("message bar");
			bool pressedNo = false, pressedYes = false;
			if (no)
			{
				right -= ButtonWidth(no);
				ImGui::SetCursorScreenPos({right, buttonY});
				pressedNo = ImGui::Button(no);
				right -= ImGui::GetStyle().ItemSpacing.x;
			}
			if (yes)
			{
				right -= ButtonWidth(yes);
				ImGui::SetCursorScreenPos({right, buttonY});
				pressedYes = look::Primary(yes);
				right -= ImGui::GetStyle().ItemSpacing.x;
			}
			ImGui::PopID();

			// the words on one line: what does not fit is cut, and shown in full under the mouse
			float r = quiet ? 0 : ImGui::GetFontSize() * 0.22f;
			float x = p.x + 16 * ui, ty = p.y + (barH - ImGui::GetTextLineHeight()) / 2;
			if (!quiet)
			{
				draw->AddCircleFilled({x + r, p.y + barH / 2}, r, look::U32(color));
				x += r * 2 + 8 * ui;
			}
			auto cut = look::Fit(look::Body, text, right - x);
			draw->AddText({x, ty}, look::U32(quiet ? look::Muted : color), cut.c_str());
			if (cut != text && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, {right, q.y}))
			{
				ImGui::BeginTooltip();
				ImGui::PushTextWrapPos(560 * ui);
				ImGui::TextUnformatted(text.c_str());
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}
			if (pressedYes && onYes)
				onYes();
			else if (pressedNo && onNo)
				onNo();
		}

		// ---- The cards ----------------------------------------------------------------------------------------
		const float footerH = 40 * ui;
		auto play = [&](const Table& t)
		{
			int wx, wy, ww, wh;
			SDL_GetWindowPosition(window, &wx, &wy);
			SDL_GetWindowSize(window, &ww, &wh);
			message = Launch(gameExe, t, std::to_string(wx) + "," + std::to_string(wy) + "," + std::to_string(ww) + "," +
			                 std::to_string(wh));
			if (!message.empty())
				ftlog::Line("Launch failed: " + message);
			if (message.empty())
				SDL_HideWindow(window); // one window: the table takes this spot until it closes
		};
		if (vpxScreen)
		{
			float from = barY + barH + 12 * ui;
			// its two halves
			static const char* const halves[] = {"My tables", "Find tables"};
			ImGui::SetCursorPos({pad, from});
			for (int n = 0; n < 2; n++)
			{
				if (n)
					ImGui::SameLine(0, 6 * ui);
				bool here = vpxFind == (n == 1);
				ImGui::PushStyleColor(ImGuiCol_Button, here ? look::CardHover : look::Bg);
				ImGui::PushStyleColor(ImGuiCol_Text, here ? look::Gold : look::Muted);
				if (ImGui::Button(halves[n]))
					vpxFind = n == 1;
				ImGui::PopStyleColor(2);
			}
			from += ImGui::GetFrameHeight() + 10 * ui;
			ImVec2 room{contentW, h - footerH - from - 12 * ui};
			auto wish = vpxFind ? DrawFindScreen(tables, {pad, from}, room, ui) : DrawVpxScreen(window, tables, {pad, from}, room, ui);
			if (!wish.play.empty())
				for (auto& t : tables)
					if (Upper(t.Data) == Upper(wish.play))
					{
						play(t);
						break;
					}
			if (!wish.remove.empty())
			{
				if (wish.card)
				{
					RemoveTable(tablesDir, wish.remove + ".DAT");
					vpxtables::SetRemoved(wish.remove + ".DAT", true);
					loadTables();
				}
				vpxtables::Forget(wish.remove);
			}
		}
		else
		{ // the library, up to the footer
		std::vector<size_t> shown;
		for (size_t i = 0; i < tables.size(); i++)
			if (!tables[i].Hidden || showHidden)
				shown.push_back(i);
		enum class CardAction { None, Left, Right, First, Last, Hide, Show };
		CardAction action = CardAction::None;
		size_t actionCard = 0;

		float top = barY + barH + 12 * ui;
		float availH = h - footerH - top - 16 * ui;
		float availW = contentW;
		if (tables.empty())
		{
			ImGui::SetCursorPos({pad, top + availH * 0.35f});
			ImGui::PushFont(look::Bold);
			float tw = ImGui::CalcTextSize("No tables yet").x;
			ImGui::SetCursorPosX((w - tw) / 2);
			ImGui::TextUnformatted("No tables yet");
			ImGui::PopFont();
			const char* how = "Drag a game's folder or a Visual Pinball table into this window, or click \"+ Add games\".";
			ImGui::SetCursorPosX((w - ImGui::CalcTextSize(how).x) / 2);
			ImGui::TextDisabled("%s", how);
		}

		// Size the cards so every table fits without scrolling: try 1-6 columns, keep the biggest cards
		const float gap = 18 * ui, inner = 10 * ui;
		float lineBold = look::Bold->FontSize, lineBody = ImGui::GetTextLineHeight(), lineSmall = look::Small->FontSize;
		float textH = inner + lineBold + 4 * ui + lineSmall + 8 * ui + lineSmall * 2 + 6 * ui + inner;
		int columns = 1;
		float imgH = 0;
		for (int c = 1; c <= 6; c++)
		{
			int r = std::max(1, static_cast<int>((shown.size() + c - 1) / c));
			float cardWc = (availW - gap * (c - 1)) / c;
			float byWidth = (cardWc - inner * 2) * 0.75f;
			float byHeight = (availH - gap * (r - 1)) / r - textH - inner;
			float candidate = std::min(byHeight, byWidth);
			if (candidate > imgH + 1)
			{
				imgH = candidate;
				columns = c;
			}
		}
		const float smallest = 190 * ui; // narrower cards can't hold a table's name: then fewer in a row, and scrolling
		if (imgH / 0.75f + inner * 2 < smallest)
		{
			columns = std::max(1, static_cast<int>((availW - 14 * ui + gap) / (smallest + gap)));
			imgH = (smallest - inner * 2) * 0.75f;
		}
		imgH = std::min(imgH, 360 * ui);
		float cardW = imgH / 0.75f + inner * 2;
		float cardH = inner + imgH + textH;
		int rows = std::max(1, static_cast<int>((shown.size() + columns - 1) / columns));
		float gridW = columns * cardW + (columns - 1) * gap;
		float gridH = rows * cardH + (rows - 1) * gap;
		// Cards live in their own scrolling area so a big library can never push the footer off the window
		ImGui::SetCursorPos({pad, top});
		ImGui::BeginChild("cards", {contentW, std::max(availH, 80 * ui)}, false);
		float left = std::max(0.0f, (contentW - (gridH > availH ? 14 * ui : 0) - gridW) / 2);
		float vtop = std::max(0.0f, (availH - gridH) / 2);
		auto* cdraw = ImGui::GetWindowDrawList();
		for (size_t k = 0; k < shown.size(); k++)
		{
			size_t i = shown[k];
			auto& t = tables[i];
			int col = static_cast<int>(k % columns), row = static_cast<int>(k / columns);
			ImGui::SetCursorPos({left + col * (cardW + gap), vtop + row * (cardH + gap)});
			ImGui::PushID(static_cast<int>(i));
			ImVec2 p0 = ImGui::GetCursorScreenPos();
			ImVec2 p1{p0.x + cardW, p0.y + cardH};
			bool clicked = ImGui::InvisibleButton("card", {cardW, cardH});
			bool hovered = ImGui::IsItemHovered();
			bool focused = ImGui::IsItemFocused();
			// right-click a card: move it or hide it
			if (ImGui::BeginPopupContextItem("card menu"))
			{
				ImGui::TextDisabled("%s", t.Name.c_str());
				ImGui::Separator();
				if (ImGui::MenuItem("Play"))
					clicked = true;
				ImGui::Separator();
				if (ImGui::MenuItem("Move left", nullptr, false, k > 0)) { action = CardAction::Left; actionCard = k; }
				if (ImGui::MenuItem("Move right", nullptr, false, k + 1 < shown.size())) { action = CardAction::Right; actionCard = k; }
				if (ImGui::MenuItem("Move to the start", nullptr, false, k > 0)) { action = CardAction::First; actionCard = k; }
				if (ImGui::MenuItem("Move to the end", nullptr, false, k + 1 < shown.size())) { action = CardAction::Last; actionCard = k; }
				ImGui::Separator();
				if (!t.Hidden && ImGui::MenuItem("Hide this table")) { action = CardAction::Hide; actionCard = k; }
				if (t.Hidden && ImGui::MenuItem("Show this table again")) { action = CardAction::Show; actionCard = k; }
				ImGui::EndPopup();
			}
			float alpha = t.Hidden ? 0.45f : 1.0f;
			const float round = 12 * ui;
			// shadow, card, outline
			cdraw->AddRectFilled({p0.x + 2 * ui, p0.y + 6 * ui}, {p1.x + 2 * ui, p1.y + 8 * ui}, IM_COL32(0, 0, 0, 90), round);
			cdraw->AddRectFilled(p0, p1, look::U32(hovered || focused ? look::CardHover : look::Card, alpha), round);
			cdraw->AddRect(p0, p1, (hovered || focused) ? look::U32(look::Gold, 0.85f) : look::U32(look::Line, alpha), round, 0,
			               (hovered || focused) ? 2 * ui : 1 * ui);
			// the art, on black, fitted
			ImVec2 a0{p0.x + inner, p0.y + inner}, a1{p1.x - inner, p0.y + inner + imgH};
			cdraw->AddRectFilled(a0, a1, IM_COL32(6, 7, 10, static_cast<int>(255 * alpha)), round - 4 * ui);
			if (t.Texture)
			{
				int tw, th;
				SDL_QueryTexture(t.Texture, nullptr, nullptr, &tw, &th);
				float fit = std::min((a1.x - a0.x) / tw, (a1.y - a0.y) / th);
				ImVec2 size{tw * fit, th * fit};
				ImVec2 i0{(a0.x + a1.x - size.x) / 2, (a0.y + a1.y - size.y) / 2};
				cdraw->AddImageRounded(t.Texture, i0, {i0.x + size.x, i0.y + size.y}, {0, 0}, {1, 1},
				                       IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)), round - 4 * ui);
			}
			else
			{
				// no picture: the name on a plate
				ImGui::PushFont(look::Title);
				auto ts = ImGui::CalcTextSize(t.Name.c_str(), nullptr, false, a1.x - a0.x - 20 * ui);
				cdraw->AddText(look::Title, look::Title->FontSize,
				               {(a0.x + a1.x - ts.x) / 2, (a0.y + a1.y - ts.y) / 2}, look::U32(look::Gold, alpha * 0.9f),
				               t.Name.c_str(), nullptr, a1.x - a0.x - 20 * ui);
				ImGui::PopFont();
			}
			if (hovered || focused)
			{
				// a play badge on the art
				float r = std::min(28 * ui, imgH * 0.16f);
				ImVec2 c{(a0.x + a1.x) / 2, (a0.y + a1.y) / 2};
				cdraw->AddCircleFilled(c, r, look::U32(look::Gold, 0.92f), 32);
				cdraw->AddTriangleFilled({c.x - r * 0.32f, c.y - r * 0.45f}, {c.x - r * 0.32f, c.y + r * 0.45f},
				                         {c.x + r * 0.52f, c.y}, IM_COL32(25, 20, 10, 255));
			}
			// the words
			float x = p0.x + inner + 2 * ui, y = a1.y + inner, textW = cardW - inner * 2 - 4 * ui;
			auto clipText = [&](ImFont* font, ImVec2 pos, ImU32 color, const std::string& text)
			{
				cdraw->PushClipRect(pos, {pos.x + textW, pos.y + font->FontSize * 2.2f}, true);
				cdraw->AddText(font, font->FontSize, pos, color, look::Fit(font, text, textW).c_str());
				cdraw->PopClipRect();
			};
			clipText(look::Bold, {x, y}, look::U32(look::Text, alpha), t.Name);
			y += lineBold + 4 * ui;
			clipText(look::Small, {x, y}, look::U32(look::Muted, alpha), t.Game);
			if (t.HighScore > 0)
			{
				std::string hs = WithCommas(t.HighScore);
				auto hw = look::Small->CalcTextSizeA(look::Small->FontSize, FLT_MAX, 0, hs.c_str()).x;
				if (hw < textW * 0.45f)
					cdraw->AddText(look::Small, look::Small->FontSize, {p1.x - inner - 2 * ui - hw, y},
					               look::U32(look::Gold, alpha), hs.c_str());
			}
			y += lineSmall + 8 * ui;
			{
				// the status: a dot and a word, the detail after it
				std::string label = t.Status, detail;
				ImVec4 color = look::Amber;
				if (!t.DataFound)
				{
					label = "Missing";
					detail = t.Data;
					color = look::Red;
				}
				else
				{
					auto dash = label.find(" - ");
					if (dash != std::string::npos)
					{
						detail = label.substr(dash + 3);
						label = label.substr(0, dash);
					}
					if (label.rfind("Playable", 0) == 0)
						color = look::Green;
				}
				float r = lineSmall * 0.2f;
				cdraw->AddCircleFilled({x + r, y + lineSmall * 0.55f}, r, look::U32(color, alpha));
				float lx = x + r * 2 + 6 * ui;
				cdraw->AddText(look::Small, lineSmall, {lx, y}, look::U32(color, alpha), label.c_str());
				if (!detail.empty())
				{
					float dx = lx + look::Small->CalcTextSizeA(lineSmall, FLT_MAX, 0, (label + "  ").c_str()).x;
					cdraw->PushClipRect({x, y}, {x + textW, y + lineSmall * 2.2f}, true);
					auto detailW = look::Small->CalcTextSizeA(lineSmall, FLT_MAX, 0, detail.c_str()).x;
					if (dx + detailW <= x + textW)
						cdraw->AddText(look::Small, lineSmall, {dx, y}, look::U32(look::Muted, alpha), detail.c_str());
					else
						cdraw->AddText(look::Small, lineSmall, {lx, y + lineSmall}, look::U32(look::Muted, alpha),
						               detail.c_str(), nullptr, textW - (lx - x));
					cdraw->PopClipRect();
				}
			}
			if (hovered && !ImGui::IsPopupOpen("card menu"))
			{
				if (t.HighScore > 0)
					ImGui::SetTooltip("High score %s %s", WithCommas(t.HighScore).c_str(), t.HighScoreName.c_str());
			}
			if (clicked)
				play(t);
			ImGui::PopID();
		}
		// room below the last row so a scrolled library ends cleanly
		if (gridH > availH)
		{
			ImGui::SetCursorPos({0, vtop + gridH + 8 * ui});
			ImGui::Dummy({1, 1});
		}
		ImGui::EndChild();
		if (action != CardAction::None)
		{
			// apply after drawing; positions are among the cards on screen
			size_t from = shown[actionCard];
			auto moveTo = [&](size_t to)
			{
				auto t = std::move(tables[from]);
				tables.erase(tables.begin() + static_cast<long>(from));
				tables.insert(tables.begin() + static_cast<long>(to), std::move(t));
			};
			switch (action)
			{
			case CardAction::Left: std::swap(tables[from], tables[shown[actionCard - 1]]); break;
			case CardAction::Right: std::swap(tables[from], tables[shown[actionCard + 1]]); break;
			case CardAction::First: moveTo(0); break;
			case CardAction::Last: moveTo(tables.size() - 1); break;
			case CardAction::Hide: tables[from].Hidden = true; break;
			case CardAction::Show: tables[from].Hidden = false; break;
			default: break;
			}
			SaveLibraryPrefs(tablesDir, tables);
		}

		} // the library

		// ---- Footer: the keys, the version -------------------------------------------------------------------
		float footerY = h - footerH;
		draw->AddRectFilled({0, footerY}, {static_cast<float>(w), static_cast<float>(h)}, look::U32(look::Panel));
		draw->AddLine({0, footerY}, {static_cast<float>(w), footerY}, look::U32(look::Line));
		ImGui::PushFont(look::Small);
		float ty = footerY + (footerH - ImGui::GetTextLineHeight()) / 2;
		ImGui::SetCursorPos({pad, ty});
		{
			// the keys as little caps
			struct Key { const char* key; const char* what; };
			static const Key keys[] = {{"Space", "plunger"}, {"Z  /", "flippers"}, {"F2", "new game"}, {"F3", "pause"},
			                           {"F4", "fullscreen"}, {"F12", "back here"}};
			float limit = w * 0.62f;
			for (auto& k : keys)
			{
				auto kw = ImGui::CalcTextSize(k.key).x, ww = ImGui::CalcTextSize(k.what).x;
				if (ImGui::GetCursorPosX() + kw + ww + 30 * ui > limit)
					break;
				auto p = ImGui::GetCursorScreenPos();
				draw->AddRectFilled({p.x - 5 * ui, p.y - 2 * ui}, {p.x + kw + 5 * ui, p.y + ImGui::GetTextLineHeight() + 2 * ui},
				                    look::U32(look::Card), 4 * ui);
				draw->AddRect({p.x - 5 * ui, p.y - 2 * ui}, {p.x + kw + 5 * ui, p.y + ImGui::GetTextLineHeight() + 2 * ui},
				              look::U32(look::Line), 4 * ui);
				ImGui::TextUnformatted(k.key);
				ImGui::SameLine(0, 10 * ui);
				ImGui::TextDisabled("%s", k.what);
				ImGui::SameLine(0, 18 * ui);
			}
			ImGui::TextDisabled("(?)");
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Full Tilt tables: F2 new game, Space plunger, Z and / or Shift flippers, F3 pause, F4 fullscreen,\n"
				                  "F12 back here.\n"
				                  "Epic Pinball: F11 whole table or original scrolling view, Alt+Enter fullscreen, F12 back here.\n"
				                  "3-D Ultra Pinball: the game's own keys and mouse menus, Alt+Enter fullscreen, F12 back here.\n"
				                  "Problems? \"More\" > \"Report a problem\", or send the .log files.");
		}
		{
			auto update = updater::Get();
			std::string right = std::string("Version ") + updater::CurrentVersion;
			ImVec4 color = look::Muted;
			// a word at most: what matters is in the message bar
			if (update.state == updater::State::Done)
			{
				right = "Restart to finish updating   \xC2\xB7   " + right;
				color = look::Green;
			}
			else if (update.state == updater::State::UpToDate)
				right = "Up to date   \xC2\xB7   " + right;
			float rw = ImGui::CalcTextSize(right.c_str()).x;
			ImGui::SetCursorPos({std::max(w * 0.62f, w - pad - rw), ty});
			ImGui::TextColored(color, "%s", right.c_str());
		}
		ImGui::PopFont();
		ImGui::End();

		ImGui::Render();
		SDL_SetRenderDrawColor(renderer, 17, 20, 28, 255);
		SDL_RenderClear(renderer);
		ImGui_ImplSDLRenderer_RenderDrawData(ImGui::GetDrawData());
		SDL_RenderPresent(renderer);
	}

	vpxtables::Stop();
	catalogue::Stop();
	ImGui_ImplSDLRenderer_Shutdown();
	ImGui_ImplSDL2_Shutdown();
	ImGui::DestroyContext();
	for (auto& t : tables)
		if (t.Texture)
			SDL_DestroyTexture(t.Texture);
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	SDL_SetMainReady();
	return main(0, nullptr);
}
#endif
