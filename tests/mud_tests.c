#include <string>

#include "catch.hpp"
#include "../code/db.h"
#include "../code/merc.h"
#include "../code/mud.h"
#include "../code/pstring.h"
#include "scratch_root.h"

// The login banner is a file, and what is in it is not the game's to choose.
// The loader read it into a buffer of 4096 without counting, and then took the
// last line break off whatever it had read, two characters back from the end,
// including when it had read nothing.

namespace
{
	const ScratchRoot scratchRoot;

	/// Loads the banner afresh and hands back what the game now greets with,
	/// or "(none)" when it has no banner.
	std::string LoadBanner()
	{
		help_greeting = nullptr;
		RS.LoadGreetingScreen();

		if (help_greeting == nullptr)
			return "(none)";

		std::string banner = help_greeting;

		free_pstring(help_greeting);
		help_greeting = nullptr;

		return banner;
	}
}

SCENARIO("the login banner is loaded whatever is in the file", "[LoadGreetingScreen]")
{
	GIVEN("a configuration directory of the test's own")
	{
		REQUIRE(scratchRoot.InUse());

		WHEN("there is no banner file")
		{
			scratchRoot.Remove("configs/login_banner.txt");

			THEN("the game has no banner")
			{
				REQUIRE(LoadBanner() == "(none)");
			}
		}

		WHEN("the banner is two short lines")
		{
			REQUIRE(scratchRoot.Write("configs/login_banner.txt", "Welcome\nto the Rift\n"));

			THEN("each line gets its carriage return, and the last line break is taken off")
			{
				REQUIRE(LoadBanner() == "Welcome\n\rto the Rift");
			}
		}

		WHEN("the banner file is empty")
		{
			REQUIRE(scratchRoot.Write("configs/login_banner.txt", ""));

			THEN("the banner is empty")
			{
				REQUIRE(LoadBanner().empty());
			}
		}

		WHEN("the banner is longer than the buffer it used to be read into")
		{
			std::string file;

			for (int line = 0; line < 200; line++)
				file += "A line of the banner, forty characters.\n";

			REQUIRE(file.size() > 4096);
			REQUIRE(scratchRoot.Write("configs/login_banner.txt", file));

			THEN("all of it is read")
			{
				auto banner = LoadBanner();

				// A carriage return more a line, and the last line break less.
				REQUIRE(banner.size() == file.size() + 200 - 2);
				REQUIRE(banner.rfind("A line of the banner, forty characters.") == banner.size() - 39);
			}
		}
	}
}
