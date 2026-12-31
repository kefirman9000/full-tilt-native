#pragma once
// The launcher's side of the Visual Pinball tables: takes in dropped files, runs the converter (vpx/library.py, shipped as
// FullTiltTables.pyz) in the background and reads what it says about each table. Everything stays on the user's computer.
#include <filesystem>
#include <string>
#include <vector>

namespace vpxtables
{
	struct Row { std::string id, title, maker, state, message, vpx, rom, where; }; // state: see library.py
	struct Other { std::string name, message; };

	extern std::vector<Row> Rows;     // the tables
	extern std::vector<Other> Others; // files that are no table, or wait for one
	extern std::string Problem;       // what went wrong, for the user; "" when nothing did

	void Init(const std::filesystem::path& basePath);
	std::filesystem::path Home();     // "VPX tables": the user's own files
	std::filesystem::path Ready();    // finished tables, one folder each, waiting to be put into the library
	bool HasFiles();                  // is there anything for the converter to look at
	bool ConverterReady();            // the converter's own Python (Windows: downloaded once)

	// Files and folders dropped on the window, or chosen: copied to where they belong, then looked at
	void Take(const std::vector<std::filesystem::path>& dropped);
	// New downloads: tables, backglasses and ROM sets for them that arrive in the user's Downloads folder are taken in by
	// themselves. It begins with the first page opened from "Find tables", unless the user said no.
	bool WatchWanted();
	void SetWatch(bool on);
	void PageOpened();
	void Check();                     // look at the files, convert what needs it
	void Again(const std::string& id);
	void Forget(const std::string& id); // delete the kept .vpx
	std::vector<std::string> Folders(); // the user's own folders to read from; nothing in them is copied or changed
	void AddFolder(const std::filesystem::path& folder);
	void DropFolder(const std::string& folder);
	void GetConverter();              // download it, then Check

	enum class News { None, GameFiles, Tables }; // files for "Put game files here" came in; tables are ready
	News Poll();                      // call every frame
	bool Busy();
	float Progress();                 // 0..1, or -1
	std::string Step();               // what it is doing
	void Stop();                      // the launcher closes

	bool Removed(const std::string& dat);              // the user removed this converted table: old copies stay out
	void SetRemoved(const std::string& dat, bool removed);
}
