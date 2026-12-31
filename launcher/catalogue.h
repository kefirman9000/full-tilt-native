#pragma once
// "Find tables": the community's list of Visual Pinball tables (Virtual Pinball Spreadsheet), read from its public file.
// It only shows what there is and opens the authors' pages in the browser: nothing is downloaded from them, and the list's
// ROM entries are not used.
#include <filesystem>
#include <string>
#include <vector>

namespace catalogue
{
	struct Version { std::string name, authors, about, url, site; bool tested = false; };
	struct Entry
	{
		std::string name, maker; // "Godzilla", "Sega 1998"
		std::string search;      // lower case, for the search field
		std::string dat;         // the .DAT of a table with full rules, "" for the others
		std::string needs;       // what such a table needs besides its .vpx
		std::string madeFor;     // the version Full Tilt's converter was made with
		std::vector<Version> versions;
	};
	enum class State { None, Loading, Ready, Failed };

	void Open(const std::filesystem::path& folder); // read the list, fetching it when it is older than a day (background)
	State Poll();                                   // call every frame the list is shown
	const std::vector<Entry>& Entries();            // valid until the next Poll
	std::string Error();
	std::string Lower(std::string text);
	std::vector<std::string> RomSets();             // names of the ROM sets of tables with full rules
	void Stop();
}
