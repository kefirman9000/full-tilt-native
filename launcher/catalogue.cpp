#include "catalogue.h"
#include "updater.h"
#include "../SpaceCadetPinball/ft_log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

namespace catalogue
{
	static const char* const Source = "https://raw.githubusercontent.com/VirtualPinballSpreadsheet/vps-db/main/db/vpsdb.json";

	// The tables with full rules: how the list calls them, and the page of the version the converter was made with (the end
	// of its address; "" when the list does not have that version). A new converted table gets a line here.
	struct Known { const char *dat, *name; int year; const char *page, *madeFor, *needs, *rom; };
	static const Known KnownList[] = {
		{"NEWYORK.DAT", "New York", 1976, "/files/file/33804-", "1.2.1", "its .directb2s, which comes with it", ""},
		{"ADDAMS.DAT", "The Addams Family", 1992, "", "2.3.2", "the ROM set taf_l7.zip", "taf_l7"},
		{"TWILIGHT.DAT", "Twilight Zone", 1993, "/files/file/5500-", "2.1 by Ninuzzu", "the ROM set tz_94ch.zip", "tz_94ch"},
		{"SIMPSONS.DAT", "The Simpsons Pinball Party", 2003, "showfile=14736", "4.0 by Bigus1", "the ROM set simpprty.zip", "simpprty"},
		{"GODZILLA.DAT", "Godzilla Remix (Limited Edition)", 2021, "/files/file/8449-", "2.6 by Marty02", "the ROM set godzilla.zip", "godzilla"},
		{"CUEBALL.DAT", "Cue Ball Wizard", 1992, "showfile=14296", "5.0 by Bigus1", "the ROM set cueball.zip", "cueball"},
		{"MEDIEVAL.DAT", "Medieval Madness", 1997, "", "VP91x 2.4.3 by JPSalas, a .vpt", "the ROM set mm_109c.zip", "mm_109c"},
	};

	std::vector<std::string> RomSets()
	{
		std::vector<std::string> names;
		for (auto& k : KnownList)
			if (*k.rom)
				names.push_back(k.rom);
		return names;
	}

	std::string Lower(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	// ---- just enough JSON ----

	struct Value
	{
		std::string text;                                  // a string, or a number's or word's characters
		std::vector<std::pair<std::string, Value>> fields; // an object
		std::vector<Value> items;                          // an array

		const Value& operator[](const char* name) const
		{
			static const Value none;
			for (auto& f : fields)
				if (f.first == name)
					return f.second;
			return none;
		}
	};

	class Reader
	{
	public:
		explicit Reader(const std::string& text) : t(text) {}

		Value Read(int depth = 0)
		{
			if (depth > 40)
				throw std::runtime_error("nested too deep");
			Value v;
			auto c = Next();
			if (c == '"')
				v.text = Text();
			else if (c == '{')
			{
				at++;
				while (Next() != '}')
				{
					auto name = Text();
					Expect(':');
					v.fields.emplace_back(std::move(name), Read(depth + 1));
					if (Next() == ',')
						at++;
					else if (Next() != '}')
						throw std::runtime_error("not a list of fields");
				}
				at++;
			}
			else if (c == '[')
			{
				at++;
				while (Next() != ']')
				{
					v.items.push_back(Read(depth + 1));
					if (Next() == ',')
						at++;
					else if (Next() != ']')
						throw std::runtime_error("not a list");
				}
				at++;
			}
			else
			{
				auto start = at;
				while (at < t.size() && (std::isalnum(static_cast<unsigned char>(t[at])) || t[at] == '-' || t[at] == '+' || t[at] == '.'))
					at++;
				if (at == start)
					throw std::runtime_error("unexpected character");
				v.text = t.substr(start, at - start);
			}
			return v;
		}

	private:
		char Next()
		{
			while (at < t.size() && std::isspace(static_cast<unsigned char>(t[at])))
				at++;
			if (at >= t.size())
				throw std::runtime_error("ends too early");
			return t[at];
		}

		void Expect(char c)
		{
			if (Next() != c)
				throw std::runtime_error("unexpected character");
			at++;
		}

		unsigned Hex()
		{
			if (at + 4 > t.size())
				throw std::runtime_error("ends too early");
			auto code = static_cast<unsigned>(std::strtoul(t.substr(at, 4).c_str(), nullptr, 16));
			at += 4;
			return code;
		}

		std::string Text()
		{
			Expect('"');
			std::string out;
			for (;;)
			{
				if (at >= t.size())
					throw std::runtime_error("ends too early");
				char c = t[at++];
				if (c == '"')
					return out;
				if (c != '\\')
				{
					out += c;
					continue;
				}
				if (at >= t.size())
					throw std::runtime_error("ends too early");
				c = t[at++];
				if (c == 'u')
				{
					auto code = Hex();
					if (code >= 0xD800 && code < 0xDC00 && t.compare(at, 2, "\\u") == 0)
					{
						at += 2;
						code = 0x10000 + ((code - 0xD800) << 10) + ((Hex() - 0xDC00) & 0x3FF);
					}
					if (code < 0x80)
						out += static_cast<char>(code);
					else if (code < 0x800)
						(out += static_cast<char>(0xC0 | code >> 6)) += static_cast<char>(0x80 | (code & 63));
					else if (code < 0x10000)
						((out += static_cast<char>(0xE0 | code >> 12)) += static_cast<char>(0x80 | (code >> 6 & 63))) += static_cast<char>(0x80 | (code & 63));
					else
						(((out += static_cast<char>(0xF0 | (code >> 18 & 7))) += static_cast<char>(0x80 | (code >> 12 & 63))) +=
							static_cast<char>(0x80 | (code >> 6 & 63))) += static_cast<char>(0x80 | (code & 63));
				}
				else
					out += c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f' ? ' ' : c;
			}
		}

		const std::string& t;
		size_t at = 0;
	};

	// ---- the list ----

	static std::string Line(std::string text) // one line, nothing the screen can not show
	{
		std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < 32; }, ' ');
		auto from = text.find_first_not_of(' ');
		return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(' ') - from + 1);
	}

	static std::string Site(const std::string& url)
	{
		auto at = url.find("://");
		auto name = at == std::string::npos ? "" : url.substr(at + 3, url.find('/', at + 3) - at - 3);
		return name.rfind("www.", 0) == 0 ? name.substr(4) : name;
	}

	// a web page's address and nothing else: it is handed to the system
	static bool GoodUrl(const std::string& url)
	{
		return (url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0) && url.size() < 500 && Site(url).find('.') != std::string::npos &&
			std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 32 && c < 127 && c != '"' && c != '\'' && c != '<' && c != '>' && c != '\\' && c != '`' && c != '|' && c != '^'; });
	}

	static std::vector<Entry> Parse(const std::string& text)
	{
		std::vector<Entry> list;
		auto all = Reader(text).Read();
		for (auto& game : all.items)
		{
			Entry e;
			e.name = Line(game["name"].text);
			auto year = game["year"].text;
			e.maker = Line(game["manufacturer"].text + (year.empty() || year == "null" ? "" : " " + year));
			const Known* known = nullptr;
			for (auto& k : KnownList)
				if (Lower(e.name) == Lower(k.name) && std::atoi(year.c_str()) == k.year)
					known = &k;
			for (auto& file : game["tableFiles"].items)
			{
				if (file["tableFormat"].text != "VPX")
					continue;
				bool patch = false; // only the changes to another table
				for (auto& f : file["features"].items)
					patch |= f.text == "VPU Patch";
				if (patch)
					continue;
				Version v;
				v.name = Line(file["version"].text);
				v.about = Line(file["comment"].text);
				size_t authors = 0;
				for (auto& a : file["authors"].items)
					if (++authors <= 3)
						v.authors += (v.authors.empty() ? "" : ", ") + Line(a.text);
				if (authors > 3)
					v.authors += " and others";
				for (auto& u : file["urls"].items)
				{
					auto url = u["url"].text;
					if (u["broken"].text == "true" || !GoodUrl(url))
						continue;
					v.url = url;
					v.site = Site(url);
					v.tested = known && *known->page && (url + "\n").find(std::string(known->page) + (std::string(known->page).back() == '-' ? "" : "\n")) != std::string::npos;
					if (v.tested)
						break;
				}
				if (!v.url.empty())
					e.versions.push_back(v);
			}
			if (e.versions.empty() || e.name.empty())
				continue;
			std::stable_sort(e.versions.begin(), e.versions.end(), [](const Version& a, const Version& b) { return a.tested && !b.tested; });
			if (known)
			{
				e.dat = known->dat;
				e.needs = known->needs;
				e.madeFor = known->madeFor;
			}
			e.search = Lower(e.name + " " + e.maker);
			list.push_back(std::move(e));
		}
		auto key = [](const Entry& e) { return e.search.rfind("the ", 0) == 0 ? e.search.substr(4) : e.search; };
		std::sort(list.begin(), list.end(), [&](const Entry& a, const Entry& b)
		{
			return a.dat.empty() != b.dat.empty() ? b.dat.empty() : key(a) < key(b);
		});
		return list;
	}

	static std::vector<Entry> entries, fresh;
	static std::string error, freshError;
	static State state = State::None;
	static std::atomic<bool> finished{false};
	static std::thread worker;

	static std::vector<Entry> ReadFile(const fs::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		std::string text{std::istreambuf_iterator<char>(in), {}};
		return Parse(text);
	}

	void Open(const fs::path& folder)
	{
		if (state == State::Loading || state == State::Ready)
			return;
		if (worker.joinable())
			worker.join();
		state = State::Loading;
		finished = false;
		worker = std::thread([folder]
		{
			std::error_code ec;
			fs::create_directories(folder, ec);
			auto file = folder / "catalogue.json", part = folder / "catalogue.new";
			fresh.clear();
			freshError.clear();
			auto age = fs::file_time_type::clock::now() - fs::last_write_time(file, ec);
			if (ec || age > std::chrono::hours(24))
			{
				freshError = updater::Download(Source, part, nullptr);
				if (freshError.empty())
				{
					try
					{
						fresh = ReadFile(part);
						if (fresh.empty())
							freshError = "it was empty";
						else
							fs::rename(part, file, ec);
					}
					catch (const std::exception& e) { freshError = std::string("it could not be read (") + e.what() + ")"; }
				}
				fs::remove(part, ec);
			}
			if (fresh.empty() && fs::exists(file, ec)) // yesterday's is better than none
			{
				try { fresh = ReadFile(file); }
				catch (const std::exception&)
				{
					fs::remove(file, ec);
					if (freshError.empty())
						freshError = "it was damaged; try again";
				}
			}
			finished = true;
		});
	}

	State Poll()
	{
		if (state == State::Loading && finished)
		{
			worker.join();
			entries.swap(fresh);
			error = freshError;
			state = entries.empty() ? State::Failed : State::Ready;
			ftlog::Line("Table catalogue: " + std::to_string(entries.size()) + " tables" + (error.empty() ? "" : ", " + error));
		}
		return state;
	}

	const std::vector<Entry>& Entries() { return entries; }
	std::string Error() { return error; }

	void Stop()
	{
		if (!worker.joinable())
			return;
		if (finished)
			worker.join();
		else
			worker.detach();
	}
}
