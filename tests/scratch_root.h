#ifndef TESTS_SCRATCH_ROOT_H
#define TESTS_SCRATCH_ROOT_H

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

//
// A root directory of the test's own for the game to find its files under.
//
// The game finds everything it reads and writes (areas, player files, logs,
// the login banner) from one root, which it takes from RIFT_ROOT the first
// time anything asks for a path, and otherwise from the source tree. A test of
// code that writes under the root would write into the source tree, and some
// of what is there is tracked. A test of code that reads from it would read
// whatever the tree happens to hold.
//
// Declare one of these at file scope in a test file:
//
//     namespace { const ScratchRoot scratchRoot; }
//
// File scope is what makes it work: the variable has to be set before the
// first path is resolved, and a file-scope object is built before main. Each
// test file is its own executable, so one test's root is nobody else's.
//
// A test that is about to read or write through the root should first
//
//     REQUIRE(scratchRoot.InUse());
//
// which fails, loudly and before any harm, if the redirection did not take.
//
// The directory starts with the game's usual subdirectories, all empty, and is
// removed when the test binary exits normally. A binary that is killed leaves
// its directory behind in the system's temporary directory.
//

#include "../code/rift.h"

class ScratchRoot
{
public:
	ScratchRoot()
	{
		// This runs before main, where an exception would end the binary with
		// no report from any test in it. So nothing here throws: a failure
		// leaves path empty, and InUse says so.
		std::error_code failed;
		auto temp = std::filesystem::temp_directory_path(failed);

		if (failed)
			return;

		auto pattern = (temp / "rift-test-root-XXXXXX").string();

		if (mkdtemp(pattern.data()) == nullptr)
			return;

		for (const char *subdirectory : {"logs", "player", "configs", "area"})
		{
			std::filesystem::create_directory(std::filesystem::path(pattern) / subdirectory, failed);

			if (failed)
				return;
		}

		if (setenv("RIFT_ROOT", pattern.c_str(), 1) != 0)
			return;

		path = pattern;
	}

	~ScratchRoot()
	{
		std::error_code ignored;

		if (!path.empty())
			std::filesystem::remove_all(path, ignored);
	}

	ScratchRoot(const ScratchRoot &) = delete;
	ScratchRoot &operator=(const ScratchRoot &) = delete;

	/// Whether the game is really using this directory as its root.
	bool InUse() const
	{
		return !path.empty() && path == RIFT_ROOT_DIR;
	}

	/// Writes a file under the root, replacing what was there.
	bool Write(const std::string &relative, const std::string &text) const
	{
		FILE *fp = fopen((path + "/" + relative).c_str(), "w");

		if (fp == nullptr)
			return false;

		const bool written = fwrite(text.data(), 1, text.size(), fp) == text.size();

		return fclose(fp) == 0 && written;
	}

	/// Everything in a file under the root, or nothing if there is no file.
	std::string Read(const std::string &relative) const
	{
		std::string text;
		FILE *fp = fopen((path + "/" + relative).c_str(), "r");

		if (fp == nullptr)
			return text;

		char block[4096];

		for (size_t got = fread(block, 1, sizeof(block), fp); got > 0; got = fread(block, 1, sizeof(block), fp))
			text.append(block, got);

		fclose(fp);

		return text;
	}

	/// Removes a file under the root, if it is there.
	void Remove(const std::string &relative) const
	{
		std::error_code ignored;

		std::filesystem::remove(std::filesystem::path(path) / relative, ignored);
	}

	std::string path;
};

#endif /* TESTS_SCRATCH_ROOT_H */
