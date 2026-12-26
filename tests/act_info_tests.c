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
