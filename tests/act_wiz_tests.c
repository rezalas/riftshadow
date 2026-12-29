#include <string>

#include "catch.hpp"
#include "../code/act_wiz.h"
#include "../code/merc.h"
#include "world_fixture.h"

// wiznet is how the game tells the immortals what the players are doing, and
// most of what it is handed is a player's own input line with something in
// front of it: "Log <name>: " for a logged command, "<name> is SAYING: " for a
// watched word. An input line can be as long as MAX_STRING_LENGTH (the two
// limits are the same number), and wiznet copied its text, with the listener's
// color codes around it, into a buffer of that size.
//
// The overrun was a few dozen bytes and landed in the locals behind the
// buffer, so an ordinary build went on without a sign. The long case fails on
// the old code only in the sanitizer build, where the write itself is reported.

SCENARIO("wiznet shows an immortal a line of any length", "[wiznet]")
{
	GIVEN("an immortal with wiznet on, listening for logged commands")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Bard", room);
		auto watcher = world.CreatePlayer("Warden", room);
		ListedConnection listed(Deref(watcher->desc));

		watcher->level = MAX_LEVEL;
		SET_BIT(watcher->wiznet, WIZ_ON);
		SET_BIT(watcher->wiznet, WIZ_SECURE);

		WHEN("a short line is reported")
		{
			std::string line = "Log Bard: pray for rain";

			wiznet(line.data(), player, nullptr, WIZ_SECURE, 0, 0);

			THEN("the watcher is shown all of it")
			{
				REQUIRE(TestWorld::Heard(watcher, "Log Bard: pray for rain\n\r"));
			}
		}

		WHEN("the line reported is a logged command that filled the input line")
		{
			// What interpret builds for a command that is always logged.
			std::string line = "Log Bard: pray " + std::string(MAX_INPUT_LENGTH - 2 - strlen("pray "), 'a');

			wiznet(line.data(), player, nullptr, WIZ_SECURE, 0, 0);

			THEN("the watcher is shown the start of it, cut to one message")
			{
				REQUIRE(TestWorld::Heard(watcher, "Log Bard: pray aaaa"));
				// MAX_STRING_LENGTH less the terminator, behind the line break a
				// connection puts in front of the first thing it is sent.
				REQUIRE(strlen(TestWorld::Output(watcher)) == MAX_STRING_LENGTH + 1);
			}
		}

		WHEN("the watcher has the prefix on")
		{
			SET_BIT(watcher->wiznet, WIZ_PREFIX);

			std::string line = "Log Bard: pray for rain";

			wiznet(line.data(), player, nullptr, WIZ_SECURE, 0, 0);

			THEN("the arrow comes first")
			{
				REQUIRE(TestWorld::Heard(watcher, "--> "));
				REQUIRE(TestWorld::Heard(watcher, "Log Bard: pray for rain\n\r"));
			}
		}
	}
}
