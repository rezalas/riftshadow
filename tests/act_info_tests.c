#include <cstring>

#include "catch.hpp"
#include "../code/act_info.h"
#include "../code/db.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "world_fixture.h"

// A character's description is never null. new_char points it at the shared
// empty string, every loader and every editing path stores a string, and the
// readers rely on that: looking at someone and saving a player both test
// description[0] without asking whether there is a description to index.
//
// "description clear" was the one path that stored null instead, so a player
// who cleared their description crashed the server for the next person to look
// at them, themselves included, or at their own next save.

SCENARIO("clearing a description leaves one that can still be read", "[do_description]")
{
	GIVEN("a player with a description, and somebody else in the room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Blank", room);
		auto onlooker = world.CreatePlayer("Watcher", room);

		player->race = race_lookup("human");
		onlooker->race = race_lookup("human");
		player->description = palloc_string("A tall figure in gray.\n\r");

		WHEN("the player clears it")
		{
			do_description(player, (char *)"clear");

			THEN("the description is empty, not missing")
			{
				REQUIRE(player->description != nullptr);
				REQUIRE(player->description[0] == '\0');
			}

			THEN("the player is told so, and shown that nothing is left")
			{
				REQUIRE(TestWorld::Heard(player, "Description cleared."));
				REQUIRE(TestWorld::Heard(player, "Your description is:"));
				REQUIRE(TestWorld::Heard(player, "(None)"));
			}

			AND_WHEN("somebody looks at them")
			{
				TestWorld::ClearOutput(onlooker);
				show_char_to_char_1(player, onlooker);

				THEN("they see nothing special, which is what an empty description shows")
				{
					REQUIRE(TestWorld::Heard(onlooker, "You see nothing special about"));
				}
			}

			AND_WHEN("the player looks at themselves")
			{
				TestWorld::ClearOutput(player);
				show_char_to_char_1(player, player);

				THEN("they see nothing special either")
				{
					REQUIRE(TestWorld::Heard(player, "You see nothing special about"));
				}
			}

			AND_WHEN("a line is added afterwards")
			{
				do_description(player, (char *)"+ A short figure in green.");

				THEN("the new description is just that line")
				{
					REQUIRE(std::strcmp(player->description, "A short figure in green.\n\r") == 0);
				}
			}
		}
	}
}

// "who <word>" tries the word as a class, then as a race, then as a cabal. A
// word that is no race looks up as -1, and the test that was meant to keep the
// index within the player races let -1 through and one past the end as well,
// so "who xyzzy" set a flag in front of the array of race flags and "who avian"
// set one behind it. Both are single bytes of the stack. A plain build cannot
// see either, so on the old code these fail only under the address sanitizer.
// What they pin in every build is what the player is shown, which the repair
// leaves alone: an unknown word still reads as a race nobody is.

SCENARIO("who with a word that is not a player race", "[do_who]")
{
	GIVEN("a player, and nobody connected")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Curious", room);

		WHEN("they ask who is a race that does not exist")
		{
			do_who(player, (char *)"xyzzy");

			THEN("the list is empty, as it is for any race nobody online has")
			{
				REQUIRE(TestWorld::Heard(player, "Players found: 0"));
				REQUIRE_FALSE(TestWorld::Heard(player, "That's not a valid race or cabal."));
			}
		}

		WHEN("they ask who is a race only a mob can be")
		{
			const int avian = race_lookup("avian");

			REQUIRE(avian == MAX_PC_RACE);

			do_who(player, (char *)"avian");

			THEN("the list is empty")
			{
				REQUIRE(TestWorld::Heard(player, "Players found: 0"));
			}
		}
	}
}
