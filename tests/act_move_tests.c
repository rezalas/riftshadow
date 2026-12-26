#include "catch.hpp"
#include "../code/act_move.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "world_fixture.h"

// Somebody who bashes a door open and stumbles through it is announced twice
// to the room they leave: once crashing through the door, and once leaving, by
// whatever verb suits how they move. The verb "leave" was set on the else of
// the door-bash test, so for a basher on foot it was never set, and the second
// line was built from an uninitialized buffer.

SCENARIO("a door basher on foot leaves the room by name and verb", "[move_char]")
{
	GIVEN("a player who has just bashed the north door, and somebody watching")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom("This Side");
		auto beyond = world.CreateRoom("That Side");
		auto basher = world.CreatePlayer("Basher", room);
		auto watcher = world.CreatePlayer("Watcher", room);

		world.LinkRooms(room, beyond, 0);
		basher->move = basher->max_move = 500;
		basher->legs = 2;

		AFFECT_DATA af;

		init_affect(&af);
		af.type = gsn_door_bash;
		af.duration = 1;
		affect_to_char(basher, &af);

		WHEN("they go through")
		{
			TestWorld::ClearOutput(watcher);

			move_char(basher, 0, false, true);

			THEN("they are on the other side")
			{
				REQUIRE(basher->in_room == beyond);
			}

			THEN("the watcher sees them crash through the door, and then leave")
			{
				REQUIRE(TestWorld::Heard(watcher, "Basher goes crashing through the door north."));
				REQUIRE(TestWorld::Heard(watcher, "Basher leaves north."));
			}
		}
	}
}
