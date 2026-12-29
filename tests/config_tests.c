#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <sys/wait.h>
#include <unistd.h>

#include "catch.hpp"
#include "../code/config.h"

// The configuration is the first thing the game reads. A file that did not
// parse was marked as loaded all the same, and a setting that was not there
// came back as a null pointer turned into a string, which ended the game with
// nothing to say which setting it had wanted.

namespace
{
	/// A configuration file with the text given, removed when it goes.
	class ConfigFile
	{
	public:
		explicit ConfigFile(const std::string &text)
		{
			std::error_code failed;
			auto temp = std::filesystem::temp_directory_path(failed);

			if (failed)
				return;

			std::string pattern = (temp / "rift-config-XXXXXX").string();
			int fd = mkstemp(pattern.data());

			if (fd < 0)
				return;

			path = pattern;

			if (write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size()))
				path.clear();

			close(fd);
		}

		~ConfigFile()
		{
			if (!path.empty())
				unlink(path.c_str());
		}

		ConfigFile(const ConfigFile &) = delete;
		ConfigFile &operator=(const ConfigFile &) = delete;

		std::string path;
	};

	/// What became of a child process that asked the configuration for
	/// something: how it ended, and what it said on the way.
	struct Outcome
	{
		bool exited = false;
		int status = -1;
		std::string said;
	};

	/// Asks for a setting in a child process, because asking for one that is
	/// not there stops the process that asked.
	template <typename Ask>
	Outcome InChild(Ask ask)
	{
		Outcome outcome;
		int ends[2];

		if (pipe(ends) != 0)
			return outcome;

		// Whatever this process has waiting to be written is written now. The
		// child leaves through exit, which writes out what it inherited, and
		// that would be this process's output a second time.
		fflush(nullptr);

		pid_t child = fork();

		if (child == 0)
		{
			dup2(ends[1], STDERR_FILENO);
			close(ends[0]);
			close(ends[1]);
			ask();
			_exit(0);
		}

		close(ends[1]);

		char block[256];

		for (ssize_t got = read(ends[0], block, sizeof(block)); got > 0; got = read(ends[0], block, sizeof(block)))
			outcome.said.append(block, got);

		close(ends[0]);

		int status = 0;

		if (child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status))
		{
			outcome.exited = true;
			outcome.status = WEXITSTATUS(status);
		}

		return outcome;
	}
}

SCENARIO("a configuration file that is not a configuration", "[config]")
{
	GIVEN("a file that is not there")
	{
		Config config("/tmp/rift-config-there-is-no-such-file.json");

		THEN("it is not loaded")
		{
			REQUIRE_FALSE(config.isLoaded());
		}
	}

	GIVEN("a file that does not parse")
	{
		ConfigFile file("{ \"Port\" : 9999, \"Gold\" ");
		Config config(file.path.c_str());

		THEN("it is not loaded")
		{
			REQUIRE_FALSE(file.path.empty());
			REQUIRE_FALSE(config.isLoaded());
		}
	}

	GIVEN("a file that parses to something other than a set of settings")
	{
		ConfigFile file("[ 1, 2, 3 ]");
		Config config(file.path.c_str());

		THEN("it is not loaded")
		{
			// Without this, a file that could not be made would pass for the
			// reason the first case does.
			REQUIRE_FALSE(file.path.empty());
			REQUIRE_FALSE(config.isLoaded());
		}
	}
}

SCENARIO("asking a configuration for its settings", "[config]")
{
	GIVEN("a configuration with a port, a directory and one database connection")
	{
		ConfigFile file(
			"{ \"Port\" : 9999, \"BaseDir\" : \"./\", \"Ratio\" : 1.5, \"Gold\" : \"80000\","
			"  \"Hoard\" : 3000000000, \"Rumor\" : \"lots\","
			"  \"DbConnections\" : {"
			"    \"rift\" : { \"Host\" : \"h\", \"User\" : \"u\", \"Pwd\" : \"p\", \"Db\" : \"d\" },"
			"    \"half\" : { \"Host\" : \"h\" },"
			"    \"odd\" : { \"Host\" : \"h\", \"User\" : \"u\", \"Pwd\" : \"p\", \"Db\" : \"d\","
			"                \"Port\" : \"3306\" } } }");
		Config config(file.path.c_str());

		REQUIRE_FALSE(file.path.empty());
		REQUIRE(config.isLoaded());

		THEN("a number and a piece of text both come back as text")
		{
			REQUIRE(config.GetValue("Port") == "9999");
			REQUIRE(config.GetValue("BaseDir") == "./");
		}

		THEN("a database connection comes back whole")
		{
			auto connection = config.GetDbConnection("rift");

			REQUIRE(connection.Host == "h");
			REQUIRE(connection.User == "u");
			REQUIRE(connection.Pwd == "p");
			REQUIRE(connection.Db == "d");
		}

		THEN("a number comes back as a number, whether it was written as one or as text, and however large")
		{
			REQUIRE(config.GetNumber("Port") == 9999);
			REQUIRE(config.GetNumber("Gold") == 80000);
			REQUIRE(config.GetNumber("Hoard") == 3000000000L);
			REQUIRE(config.GetValue("Hoard") == "3000000000");
		}

		THEN("a setting that is not there stops the game and says which")
		{
			auto outcome = InChild([&config]() { config.GetValue("Silver"); });

			REQUIRE(outcome.exited);
			REQUIRE(outcome.status == 1);
			REQUIRE(outcome.said.find("'Silver'") != std::string::npos);
			REQUIRE(outcome.said.find(file.path) != std::string::npos);
		}

		THEN("so does a setting that has to be a number and is not one")
		{
			auto outcome = InChild([&config]() { config.GetNumber("Rumor"); });

			REQUIRE(outcome.exited);
			REQUIRE(outcome.status == 1);
			REQUIRE(outcome.said.find("'Rumor'") != std::string::npos);
		}

		THEN("a setting that is neither text nor a whole number does the same")
		{
			auto outcome = InChild([&config]() { config.GetValue("Ratio"); });

			REQUIRE(outcome.exited);
			REQUIRE(outcome.status == 1);
			REQUIRE(outcome.said.find("'Ratio'") != std::string::npos);
		}

		THEN("so does a database connection that is not there, or is missing a field")
		{
			auto missing = InChild([&config]() { config.GetDbConnection("rift_core"); });

			REQUIRE(missing.exited);
			REQUIRE(missing.status == 1);
			REQUIRE(missing.said.find("'rift_core'") != std::string::npos);

			auto half = InChild([&config]() { config.GetDbConnection("half"); });

			REQUIRE(half.exited);
			REQUIRE(half.status == 1);
			REQUIRE(half.said.find("'Db'") != std::string::npos);

			auto odd = InChild([&config]() { config.GetDbConnection("odd"); });

			REQUIRE(odd.exited);
			REQUIRE(odd.status == 1);
			REQUIRE(odd.said.find("'Port'") != std::string::npos);
		}
	}
}
