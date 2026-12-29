#include <unistd.h>

#include "catch.hpp"
#include "../code/characterClasses/sorcerer.h"
#include "../code/fight.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "world_fixture.h"

// When a vacuum collapses the air rushes back in: everyone in the room is hurt,
// and light things in the rooms next door are sucked in and thrown at somebody.
// Two things went wrong at the edges.
//
// The damage is divided by the number of open ways the air has in. A room with
// every door shut, or with no exits, has none.
//
// And the somebody is picked by drawing a place in the room's list until the
// draw lands on a person the debris may strike. With only protected people in
// reach of the draw it never does, and the loop it sat in was the game's.

SCENARIO("a vacuum collapses on a room where nobody can be struck", "[vacuum_end_fun]")
{
	GIVEN("a room holding one ghost, with something light lying next door")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto nextDoor = world.CreateRoom("Next Door");
		auto elsewhere = world.CreateRoom("Far Away");
		auto sorcerer = world.CreatePlayer("Caster", elsewhere, CLASS_SORCERER);
		auto ghost = world.CreatePlayer("Shade", room);
		auto feather = world.CreateItem("feather", "a feather");

		world.LinkRooms(room, nextDoor, 0);
		ghost->pcdata->death_status = HAS_DIED;
		SET_BIT(feather->wear_flags, ITEM_TAKE);
		feather->weight = 1;
		obj_to_room(feather, nextDoor);

		ROOM_AFFECT_DATA vacuum;

		vacuum.owner = sorcerer->self;
		vacuum.level = 50;

		WHEN("the vacuum ends")
		{
			// What this guards against is a loop that never ends, and a test
			// that never ends is no use to anybody: the alarm ends the process
			// if the call has not come back in twenty seconds.
			alarm(20);
			vacuum_end_fun(room, &vacuum);
			alarm(0);

			THEN("the feather is pulled in and strikes nobody, and the game goes on")
			{
				REQUIRE(feather->in_room == room);
				REQUIRE(TestWorld::Heard(ghost, "Air rushes back into the area"));
				REQUIRE_FALSE(TestWorld::Heard(ghost, "striking you"));
			}
		}
	}
}

SCENARIO("a vacuum collapses on a room the air has no way back into", "[vacuum_end_fun]")
{
	GIVEN("a room with no exits, holding a mob the caster may harm")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto elsewhere = world.CreateRoom("Far Away");
		auto sorcerer = world.CreatePlayer("Caster", elsewhere, CLASS_SORCERER);
		auto mob = world.CreateMob("rat", room);

		mob->hit = mob->max_hit = 10000;

		ROOM_AFFECT_DATA vacuum;

		vacuum.owner = sorcerer->self;
		vacuum.level = 2;

		REQUIRE_FALSE(is_safe(sorcerer, mob));

		WHEN("the vacuum ends")
		{
			vacuum_end_fun(room, &vacuum);

			THEN("the damage is worked out, and the game goes on")
			{
				// How much lands is the damage code's business and not this
				// test's. What used to happen is that the share was divided
				// by the number of ways in, which was nought.
				REQUIRE(mob->in_room == room);
			}
		}
	}
}

// Scramble neurons turns the spell a caster meant into another of the same
// kind, drawn from the spells they have learned.

SCENARIO("scrambling a spell for a caster with nothing to scramble it into", "[scramble_sn]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a mob, which has no list of learned spells")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto mob = world.CreateMob("shaman", room);

		THEN("it casts what it meant to")
		{
			REQUIRE(scramble_sn(mob, gsn_blindness) == gsn_blindness);
		}
	}

	GIVEN("a player who has learned no spells at all")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Novice", room, CLASS_SORCERER);

		THEN("they cast what they meant to")
		{
			REQUIRE(scramble_sn(player, gsn_blindness) == gsn_blindness);
		}
	}
}
