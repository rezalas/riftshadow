#include "catch.hpp"
#include "../code/act_ente.h"
#include "../code/merc.h"
#include "world_fixture.h"

// get_random_room picks a room number at random and keeps picking until one of
// them is a room a character may be sent to. A rewrite in 2019 turned "keep
// picking until" into "keep picking while": the loop ended, with no room, the
// first time a number had no room behind it. Most numbers do not, so most calls
// came back empty, and the spells that send a caster somewhere at random put
// them in the room they were handed without checking that there was one.

SCENARIO("a random room is found however many numbers have no room behind them", "[get_random_room]")
{
	GIVEN("a world in which exactly one room number leads anywhere")
	{
		TestWorld world;
		auto start = world.CreateRoom("Where the Caster Stands");
		auto elsewhere = world.CreateRoom("The Only Other Place");
		RoomInVnumTable listed(elsewhere, 31337);
		auto player = world.CreatePlayer("Wanderer", start);

		// The search does not end in a world with no room that qualifies, so
		// what makes this one qualify is asserted first: a change that breaks
		// it then fails here, and does not hang.
		REQUIRE(get_room_index(31337) == elsewhere);
		REQUIRE(can_see_room(player, elsewhere));
		REQUIRE_FALSE(room_is_private(elsewhere));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_PRIVATE));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_SOLITARY));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_SAFE));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_HEROES_ONLY));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_GODS_ONLY));
		REQUIRE_FALSE(IS_SET(elsewhere->room_flags, ROOM_NO_GATE));

		WHEN("a random room is asked for, several times")
		{
			THEN("it is that room every time, never nothing")
			{
				for (int draw = 0; draw < 5; draw++)
					REQUIRE(get_random_room(player) == elsewhere);
			}
		}
	}
}
