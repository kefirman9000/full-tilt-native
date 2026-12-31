#pragma once
// In-app updater: checks the latest GitHub release of Full Tilt Native and, only when the user agrees,
// downloads it and replaces the program files (never tables/ or "Put game files here"). The launcher does all that in
// its own window; the new version runs from the next start, or at once when the user chooses to restart.
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>

namespace updater
{
	enum class State { Idle, Checking, UpToDate, Available, Downloading, Installing, Done, Failed, Unsupported };

	struct Status
	{
		State state = State::Idle;
		std::string latestVersion;  // e.g. v0.2.0
		std::string downloadUrl;    // release zip
		std::string releaseNotes;
		std::string message;        // human readable status / error
		float progress = 0;         // of the download, 0..1
	};

	extern const char* CurrentVersion;

	Status Get();
	void CheckAsync();                                   // look for a newer release (background)
	void InstallAsync(const std::filesystem::path& appDir); // download + replace files (background)
	void CleanupOldFiles(const std::filesystem::path& appDir); // remove *.old left by a previous update
	// Put the files of source in place of appDir's; a running program's file is renamed to *.old. All or nothing: when one
	// can't be replaced, those already done are put back and its name is returned; "" when all went well
	std::string ReplaceFiles(const std::filesystem::path& source, const std::filesystem::path& appDir);
	// Close Full Tilt programs (launcher, engine) running from appDir so their files can be replaced; returns how many
	int CloseRunningPrograms(const std::filesystem::path& appDir, const std::string& except);
	// Start a program from appDir with arguments; returns true if started
	bool StartProgram(const std::filesystem::path& appDir, const std::string& exeName, const std::string& args);
	// Download a file over HTTPS (Windows only) and wait for it; returns "" or what went wrong
	std::string Download(const std::string& url, const std::filesystem::path& file, const std::function<void(float)>& progress);
	// Run a command line without a window and wait for it (Windows); returns true on exit code 0
	bool RunHidden(const std::string& commandLine, const std::string& workDir);
}
