#include "catch.hpp"
#include "../code/characterClasses/ap.h"
#include "../code/merc.h"
#include "world_fixture.h"

// Insanity sends its victim running in a direction, and when there is no exit
// that way it draws another direction by calling itself again. In a room with
// no exits every draw fails.

SCENARIO("insanity in a room with no way out", "[insanity_two]")
{
	GIVEN("a character in a room with no exits")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto victim = world.CreatePlayer("Raving", room);

		WHEN("the insanity tells them to run")
		{
			for (int direction = 0; direction < 6; direction++)
				insanity_two(victim, direction);

			THEN("they stay where they are")
			{
				REQUIRE(victim->in_room == room);
			}
		}
	}
}
