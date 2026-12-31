#include "vpx_tables.h"
#include "updater.h"
#include "catalogue.h"
#include "../SpaceCadetPinball/ft_log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace vpxtables
{
	std::vector<Row> Rows;
	std::vector<Other> Others;
	std::string Problem;

	static fs::path base;
	static const char* const ConverterUrl =
		"https://github.com/kefirman9000/full-tilt-native/releases/latest/download/FullTiltConverter.zip";

	// the converter's program
	static bool running = false;
	static std::vector<std::string> nextRun; // its arguments; "" alone: a plain look
	static bool again = false;
	static float fraction = -1;
	static std::string step;
	static std::chrono::steady_clock::time_point lastRead;
#ifdef _WIN32
	static HANDLE proc = nullptr;
#else
	static pid_t proc = 0;
#endif

	// copying and downloading, in a thread
	static std::thread worker;
	static std::atomic<bool> working{false}, finished{false};
	static std::atomic<float> workPart{-1};
	static std::mutex lock;
	static std::string workStep, workProblem;
	static bool gotGameFiles = false, gotTables = false;
	static std::vector<fs::path> waiting; // dropped while the thread was busy

	static std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	static std::string Ending(const fs::path& p) { return Lower(p.extension().u8string()); }

	static void ResumeWatch();

	void Init(const fs::path& basePath)
	{
		base = basePath;
		ResumeWatch();
	}

	fs::path Home() { return base / "VPX tables"; }
	fs::path Ready() { return Home() / "_data" / "ready"; }

	static fs::path Tool()
	{
		std::error_code ec;
		for (auto file : {base / "FullTiltTables.pyz", base / "vpx" / "library.py", base.parent_path().parent_path() / "vpx" / "library.py",
		                  base.parent_path().parent_path().parent_path() / "vpx" / "library.py"})
			if (fs::exists(file, ec))
				return file;
		return {};
	}

	static fs::path FolderList() { return Home() / "_data" / "folders.txt"; }

	std::vector<std::string> Folders()
	{
		std::vector<std::string> list;
		std::ifstream in(FolderList(), std::ios::binary);
		for (std::string line; std::getline(in, line);)
			if (!line.empty())
				list.push_back(line);
		return list;
	}

	static void WriteFolders(const std::vector<std::string>& list)
	{
		std::error_code ec;
		fs::create_directories(FolderList().parent_path(), ec);
		std::ofstream out(FolderList(), std::ios::binary);
		for (auto& folder : list)
			out << folder << "\n";
	}

	// only the list; AddFolder looks at it too
	static void Remember(const fs::path& folder)
	{
		auto list = Folders();
		auto name = folder.u8string();
		if (std::find(list.begin(), list.end(), name) != list.end())
			return;
		list.push_back(name);
		WriteFolders(list);
	}

	void AddFolder(const fs::path& folder)
	{
		Problem.clear();
		Remember(folder);
		Check();
	}

	void DropFolder(const std::string& folder)
	{
		auto list = Folders();
		list.erase(std::remove(list.begin(), list.end(), folder), list.end());
		WriteFolders(list);
		Check();
	}

	bool HasFiles()
	{
		std::error_code ec;
		if (!Folders().empty())
			return true;
		for (auto& entry : fs::directory_iterator(Home(), ec))
			if (entry.path().filename() != "_data" && entry.path().filename() != "README.txt")
				return true;
		for (auto it = fs::recursive_directory_iterator(base / "Put game files here", fs::directory_options::skip_permission_denied, ec);
		     it != fs::recursive_directory_iterator(); it.increment(ec))
		{
			if (ec)
				break;
			if (Ending(it->path()) == ".vpx" || Ending(it->path()) == ".vpt")
				return true;
		}
		return false;
	}

	bool ConverterReady()
	{
#ifdef _WIN32
		std::error_code ec;
		return fs::exists(base / "converter" / "python.exe", ec);
#else
		return true; // the system's python3, with numpy, pillow and olefile
#endif
	}

	static void ReadState()
	{
		std::ifstream in(Home() / "_data" / "state.txt", std::ios::binary);
		std::string line;
		std::vector<Row> rows;
		std::vector<Other> others;
		float part = -1;
		std::string doing;
		bool whole = false;
		while (std::getline(in, line))
		{
			std::vector<std::string> w;
			std::stringstream words(line);
			for (std::string word; std::getline(words, word, '\t');)
				w.push_back(word);
			w.resize(9);
			if (w[0] == "T")
				rows.push_back({w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]});
			else if (w[0] == "F")
				others.push_back({w[1], w[2]});
			else if (w[0] == "P")
			{
				part = std::strtof(w[1].c_str(), nullptr);
				doing = w[2];
			}
			else if (w[0] == "END")
				whole = true;
		}
		if (!whole)
			return;
		Rows = rows;
		Others = others;
		fraction = part;
		step = doing;
	}

	static void Run(const std::vector<std::string>& extra)
	{
		auto tool = Tool();
		if (tool.empty())
		{
			Problem = "FullTiltTables.pyz is missing next to the launcher. Install the newest version again.";
			return;
		}
		std::error_code ec;
		fs::create_directories(Home(), ec);
		auto log = base / "TablesConvert.log";
		if (fs::exists(log, ec) && fs::file_size(log, ec) > 1000000)
			fs::remove(log, ec);
		fraction = -1;
		step.clear();
#ifdef _WIN32
		auto baseText = base.wstring();
		while (!baseText.empty() && (baseText.back() == L'\\' || baseText.back() == L'/'))
			baseText.pop_back(); // a \ before the closing " would swallow it
		auto cmd = L"\"" + (base / "converter" / "python.exe").wstring() + L"\" -I -u -X utf8 \"" + tool.wstring() + L"\" \"" + baseText + L"\"";
		for (auto& a : extra)
			cmd += L" " + std::wstring(a.begin(), a.end()); // --again and an id: plain letters
		SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
		HANDLE out = CreateFileW(log.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		STARTUPINFOW si{};
		si.cb = sizeof si;
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = si.hStdError = out;
		PROCESS_INFORMATION pi{};
		// below normal: a table can be played meanwhile
		BOOL ok = out != INVALID_HANDLE_VALUE && CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE,
		                                                        CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, base.wstring().c_str(), &si, &pi);
		auto error = GetLastError();
		if (out != INVALID_HANDLE_VALUE)
			CloseHandle(out);
		if (!ok)
		{
			Problem = "Could not start the converter (error " + std::to_string(error) + ").";
			return;
		}
		CloseHandle(pi.hThread);
		proc = pi.hProcess;
#else
		std::vector<std::string> args{"python3", "-u", tool.string(), base.string()};
		args.insert(args.end(), extra.begin(), extra.end());
		proc = fork();
		if (proc == 0)
		{
			int out = open(log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
			dup2(out, 1);
			dup2(out, 2);
			if (nice(10) == -1) {}
			std::vector<char*> argv;
			for (auto& a : args)
				argv.push_back(const_cast<char*>(a.c_str()));
			argv.push_back(nullptr);
			execvp(argv[0], argv.data());
			_exit(127);
		}
		if (proc < 0)
		{
			proc = 0;
			Problem = "Could not start the converter.";
			return;
		}
#endif
		running = true;
	}

	static void Start(const std::vector<std::string>& extra)
	{
		if (!ConverterReady())
		{
			if (!working)
				GetConverter();
			return;
		}
		if (running || working)
		{
			// after this run; a wish for one table is not lost to a plain look
			if (!again || !extra.empty())
				nextRun = extra;
			again = true;
			return;
		}
		Run(extra);
	}

	void Check() { Start({}); }
	void Again(const std::string& id) { Start({"--again", id}); }
	void Forget(const std::string& id) { Start({"--forget", id}); }

	static void Say(const std::string& words, float part = -1)
	{
		std::lock_guard<std::mutex> guard(lock);
		workStep = words;
		workPart = part;
	}

	static void Complain(const std::string& words)
	{
		std::lock_guard<std::mutex> guard(lock);
		workProblem = words;
	}

	// copies a file under its name, or "name (2)" when another one has it
	static void Copy(const fs::path& from, const fs::path& folder)
	{
		std::error_code ec;
		fs::create_directories(folder, ec);
		auto to = folder / from.filename();
		if (fs::equivalent(from, to, ec))
			return;
		auto size = fs::file_size(from, ec);
		for (int n = 2; fs::exists(to, ec); n++)
		{
			if (fs::file_size(to, ec) == size)
			{
				// the same one again, as a rule; compared, as two versions can have one size
				std::ifstream a(from, std::ios::binary), b(to, std::ios::binary);
				std::vector<char> x(1 << 20), y(1 << 20);
				bool same = true;
				while (same && a && b)
				{
					a.read(x.data(), static_cast<std::streamsize>(x.size()));
					b.read(y.data(), static_cast<std::streamsize>(y.size()));
					same = a.gcount() == b.gcount() && std::equal(x.begin(), x.begin() + a.gcount(), y.begin());
				}
				if (same)
					return;
			}
			to = folder / from.stem();
			to += " (" + std::to_string(n) + ")";
			to += from.extension();
		}
		Say("Copying " + from.filename().u8string() + "...");
		auto part = to;
		part += ".part";
		if (fs::copy_file(from, part, fs::copy_options::overwrite_existing, ec))
			fs::rename(part, to, ec);
		if (ec)
		{
			std::error_code ignored;
			fs::remove(part, ignored);
			Complain("Could not copy " + from.filename().u8string() + ": " + ec.message());
		}
	}

	// what a zip holds, by the names in it: they are readable in its directory, at its end
	static bool ZipHas(const fs::path& zip, const std::string& ending)
	{
		std::error_code ec;
		auto size = fs::file_size(zip, ec);
		if (ec)
			return false;
		std::ifstream in(zip, std::ios::binary);
		auto length = std::min<uintmax_t>(size, 1 << 22);
		in.seekg(static_cast<std::streamoff>(size - length));
		std::string end(static_cast<size_t>(length), '\0');
		in.read(&end[0], static_cast<std::streamsize>(length));
		for (size_t at = 0; (at = end.find("PK\1\2", at)) != std::string::npos && at + 46 <= end.size(); at += 4)
		{
			size_t name = static_cast<unsigned char>(end[at + 28]) | static_cast<unsigned char>(end[at + 29]) << 8;
			if (at + 46 + name <= end.size() && name >= ending.size() && Lower(end.substr(at + 46 + name - ending.size(), ending.size())) == ending)
				return true;
		}
		return false;
	}

	static void TakeNow(std::vector<fs::path> dropped)
	{
		std::error_code ec;
		auto games = base / "Put game files here";
		for (auto& path : dropped)
		{
			if (fs::is_directory(path, ec))
			{
				// a folder with a Visual Pinball table or only ROM sets in it, or a game's folder
				std::vector<fs::path> ours;
				bool table = false, game = false;
				for (auto it = fs::recursive_directory_iterator(path, fs::directory_options::skip_permission_denied, ec);
				     it != fs::recursive_directory_iterator(); it.increment(ec))
				{
					if (ec)
						break;
					auto end = Ending(it->path());
					if (!it->is_regular_file(ec))
						continue;
					table |= end == ".vpx" || end == ".vpt";
					game |= end == ".dat" || end == ".exe" || end == ".iso";
					if (end == ".vpx" || end == ".vpt" || end == ".directb2s" || end == ".zip")
						ours.push_back(it->path());
				}
				if (ours.size() > 12 && (table || !game))
				{
					Remember(path); // someone's whole collection: read where it is, not copied
					gotTables = true;
				}
				else if (table || (!game && !ours.empty()))
				{
					for (auto& file : ours)
						Copy(file, Home());
					gotTables = true;
				}
				else if (game)
				{
					Say("Copying " + path.filename().u8string() + "...");
					ec.clear();
					fs::copy(path, games / path.filename(), fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
					if (ec)
						Complain("Could not copy " + path.filename().u8string() + ": " + ec.message());
					gotGameFiles = true;
				}
				else
					Complain("No tables, ROM sets or game files in " + path.filename().u8string() + ".");
				continue;
			}
			auto end = Ending(path);
			if (end == ".iso" || (end == ".zip" && !ZipHas(path, ".vpx") && !ZipHas(path, ".vpt") && ZipHas(path, ".dat")))
			{
				Copy(path, games);
				gotGameFiles = true;
			}
			else if (end == ".7z" || end == ".rar")
			{
				// newer Windows can unpack these
				auto temp = Home() / "_data" / "work_unpack";
				fs::remove_all(temp, ec);
				fs::create_directories(temp, ec);
				Say("Unpacking " + path.filename().u8string() + "...");
#ifdef _WIN32
				auto tar = "\"" + std::string(getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows") + "\\System32\\tar.exe\"";
#else
				std::string tar = "bsdtar";
#endif
				bool any = false;
				if (updater::RunHidden(tar + " -xf \"" + path.u8string() + "\"", temp.u8string()))
					for (auto it = fs::recursive_directory_iterator(temp, ec); it != fs::recursive_directory_iterator(); it.increment(ec))
					{
						if (ec)
							break;
						auto inside = Ending(it->path());
						if (it->is_regular_file(ec) && (inside == ".vpx" || inside == ".vpt" || inside == ".directb2s" || inside == ".zip"))
						{
							Copy(it->path(), Home());
							any = gotTables = true;
						}
					}
				fs::remove_all(temp, ec);
				if (!any)
					Complain("Unpack " + path.filename().u8string() + " first, then drop in what was inside.");
			}
			else if (end == ".dat" || end == ".exe")
				Complain("Drop the game's whole folder, not single files of it.");
			else
			{
				Copy(path, Home());
				gotTables = true;
			}
		}
	}

	template <class Job>
	static void Work(Job job)
	{
		if (worker.joinable())
			worker.join();
		working = true;
		finished = false;
		workPart = -1;
		worker = std::thread([job]
		{
			try { job(); }
			catch (const std::exception& e) { Complain(std::string("That did not work: ") + e.what()); }
			finished = true;
		});
	}

	void Take(const std::vector<fs::path>& dropped)
	{
		Problem.clear();
		if (working)
		{
			waiting.insert(waiting.end(), dropped.begin(), dropped.end());
			return;
		}
		Say("Copying...");
		Work([dropped] { TakeNow(dropped); });
	}

	void GetConverter()
	{
		if (working)
			return;
		Problem.clear();
		Say("Getting the converter (once)...", 0);
		Work([]
		{
#ifdef _WIN32
			std::error_code ec;
			auto zip = base / "converter.zip", fresh = base / "converter_new", target = base / "converter";
			auto error = updater::Download(ConverterUrl, zip, [](float part) { Say("Getting the converter (once)...", part); });
			if (!error.empty())
			{
				Complain("Could not get the converter: " + error);
				return;
			}
			Say("Unpacking the converter...");
			fs::remove_all(fresh, ec);
			fs::create_directories(fresh, ec);
			auto tar = std::string(getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows") + "\\System32\\tar.exe";
			bool ok = updater::RunHidden("\"" + tar + "\" -xf \"" + zip.u8string() + "\"", fresh.u8string());
			fs::remove(zip, ec);
			if (!ok || !fs::exists(fresh / "python.exe", ec))
			{
				Complain("Could not unpack the converter.");
				return;
			}
			fs::remove_all(target, ec);
			fs::rename(fresh, target, ec);
			if (ec)
				Complain("Could not put the converter in place: " + ec.message());
			else
				gotTables = true;
#else
			Complain("The converter needs Python 3 with numpy, pillow and olefile.");
#endif
		});
	}

	// ---- new downloads ----

	static bool watching = false, pageOpened = false;
	static fs::path downloads;
	static fs::file_time_type since;                     // files older than this were there before
	static std::map<std::string, uintmax_t> sizes;       // at the last look: a file still growing is not ready
	static std::set<std::string> looked;                 // done, or not for us
	static std::chrono::steady_clock::time_point lastLook;

	static fs::path WatchFile() { return Home() / "_data" / "downloads.txt"; }

	static std::string WatchSetting()
	{
		std::ifstream in(WatchFile());
		std::string word;
		in >> word;
		return word;
	}

	static fs::path DownloadsFolder()
	{
#ifdef _WIN32
		PWSTR path = nullptr;
		fs::path folder;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path)))
			folder = path;
		CoTaskMemFree(path);
		return folder;
#else
		return getenv("HOME") ? fs::path(getenv("HOME")) / "Downloads" : fs::path();
#endif
	}

	static void SaveWatch(bool on)
	{
		std::error_code ec;
		fs::create_directories(WatchFile().parent_path(), ec);
		// and when it was: what arrives while the launcher is closed is found at the next start
		std::ofstream(WatchFile()) << (on ? "on " : "off ") << fs::file_time_type::clock::now().time_since_epoch().count() << "\n";
	}

	static void StartWatch(fs::file_time_type from)
	{
		downloads = DownloadsFolder();
		since = from;
		sizes.clear();
		looked.clear();
		watching = !downloads.empty();
	}

	bool WatchWanted() { return WatchSetting() != "off"; }

	void SetWatch(bool on)
	{
		SaveWatch(on);
		if (on)
			StartWatch(fs::file_time_type::clock::now());
		else
			watching = false;
	}

	void PageOpened()
	{
		pageOpened = true;
		if (!watching && WatchWanted())
			SetWatch(true);
	}

	static void ResumeWatch()
	{
		std::ifstream in(WatchFile());
		std::string word;
		long long when = 0;
		if (in >> word >> when && word == "on")
			StartWatch(fs::file_time_type(fs::file_time_type::duration(when)));
	}

	// a table or something for one? Other downloads are left alone.
	static bool ForUs(const fs::path& file)
	{
		auto end = Ending(file);
		if (end == ".vpx" || end == ".vpt" || end == ".directb2s")
			return true;
		if (end == ".7z" || end == ".rar")
			return pageOpened; // what is in it shows when it is unpacked
		if (end != ".zip")
			return false;
		if (ZipHas(file, ".vpx") || ZipHas(file, ".vpt") || ZipHas(file, ".directb2s"))
			return true;
		auto name = Lower(file.stem().u8string());
		for (auto& rom : catalogue::RomSets()) // "tz_94ch.zip", "tz_94ch (1).zip"
			if (name == rom || name.rfind(rom + " ", 0) == 0 || name.rfind(rom + "(", 0) == 0)
				return true;
		return false;
	}

	static void LookAtDownloads()
	{
		std::vector<fs::path> found;
		std::map<std::string, uintmax_t> now;
		std::error_code ec;
		for (auto it = fs::directory_iterator(downloads, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
		{
			std::error_code fileError;
			auto name = it->path().filename().u8string();
			if (looked.count(name) || !it->is_regular_file(fileError))
				continue;
			auto written = it->last_write_time(fileError);
			if (fileError || written < since)
				continue;
			auto size = it->file_size(fileError);
			auto before = sizes.find(name);
			if (fileError || size == 0 || before == sizes.end() || before->second != size)
			{
				now[name] = size;
				continue;
			}
			looked.insert(name);
			if (ForUs(it->path()))
				found.push_back(it->path());
		}
		sizes = now;
		if (found.empty())
			return;
		auto folders = Folders();
		if (std::find(folders.begin(), folders.end(), downloads.u8string()) != folders.end())
			Check(); // it is read where it is
		else
			Take(found);
	}

	News Poll()
	{
		auto news = News::None;
		if (watching && std::chrono::steady_clock::now() - lastLook > std::chrono::seconds(2))
		{
			lastLook = std::chrono::steady_clock::now();
			LookAtDownloads();
		}
		if (working && finished)
		{
			worker.join();
			working = false;
			{
				std::lock_guard<std::mutex> guard(lock);
				if (!workProblem.empty())
					Problem = workProblem;
				workProblem.clear();
			}
			if (gotGameFiles)
				news = News::GameFiles;
			if (gotTables)
			{
				if (!running) nextRun.clear();
				again = true;
			}
			gotGameFiles = gotTables = false;
			if (!waiting.empty())
			{
				auto more = waiting;
				waiting.clear();
				Say("Copying...");
				Work([more] { TakeNow(more); });
			}
		}
		if (running)
		{
			auto now = std::chrono::steady_clock::now();
			if (now - lastRead > std::chrono::milliseconds(300))
			{
				lastRead = now;
				ReadState();
			}
			int code = 0;
#ifdef _WIN32
			bool ended = WaitForSingleObject(proc, 0) == WAIT_OBJECT_0;
			if (ended)
			{
				DWORD exitCode = 1;
				GetExitCodeProcess(proc, &exitCode);
				CloseHandle(proc);
				proc = nullptr;
				code = static_cast<int>(exitCode);
			}
#else
			int status = 0;
			bool ended = waitpid(proc, &status, WNOHANG) == proc;
			if (ended)
			{
				proc = 0;
				code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
			}
#endif
			if (ended)
			{
				running = false;
				ReadState();
				fraction = -1;
				step.clear();
				if (code != 0)
				{
					Problem = "The converter stopped. \"More\" > \"Report a problem\" saves its log (TablesConvert.log).";
					ftlog::Line("Table converter ended with code " + std::to_string(code));
				}
				if (news == News::None)
					news = News::Tables;
			}
		}
		if (!running && !working && again)
		{
			again = false;
			auto extra = nextRun;
			nextRun.clear();
			Start(extra);
		}
		return news;
	}

	bool Busy() { return running || working; }

	float Progress() { return working ? workPart.load() : running ? fraction : -1; }

	std::string Step()
	{
		if (working)
		{
			std::lock_guard<std::mutex> guard(lock);
			return workStep;
		}
		return running ? step.empty() ? "Looking at your files..." : step : "";
	}

	void Stop()
	{
		if (watching)
			SaveWatch(true);
		if (running)
		{
			// a table half done is made again at the next start
#ifdef _WIN32
			TerminateProcess(proc, 1);
			WaitForSingleObject(proc, 3000);
			CloseHandle(proc);
#else
			kill(proc, SIGTERM);
			waitpid(proc, nullptr, 0);
#endif
			running = false;
		}
		if (worker.joinable())
		{
			if (finished)
				worker.join();
			else
				worker.detach();
		}
	}

	// ---- tables the user removed ----

	static fs::path RemovedList() { return Home() / "_data" / "removed.txt"; }

	static std::set<std::string> ReadRemoved()
	{
		std::ifstream in(RemovedList());
		return {std::istream_iterator<std::string>(in), {}};
	}

	bool Removed(const std::string& dat) { return ReadRemoved().count(dat) > 0; }

	void SetRemoved(const std::string& dat, bool removed)
	{
		auto list = ReadRemoved();
		if (removed ? !list.insert(dat).second : !list.erase(dat))
			return;
		std::error_code ec;
		fs::create_directories(RemovedList().parent_path(), ec);
		std::ofstream out(RemovedList());
		for (auto& name : list)
			out << name << "\n";
	}
}
