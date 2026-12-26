#include <string>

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

// An exit can lead nowhere: its far room is a number the area data does not
// have. The door commands work on both sides of a door, and they read the far
// side's exits before asking whether there was a far side.

SCENARIO("locking a door that leads to a room that does not exist", "[do_lock]")
{
	GIVEN("a closed door with nothing behind it, and somebody holding its key")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto locksmith = world.CreatePlayer("Locksmith", room);
		auto key = world.CreateItem("key", "a small key");
		auto door = world.LinkRooms(room, nullptr, 0);

		obj_to_char(key, locksmith);
		door->key = key->pIndexData->vnum;
		door->keyword = (char *)"door";
		SET_BIT(door->exit_info, EX_ISDOOR);
		SET_BIT(door->exit_info, EX_CLOSED);

		WHEN("they lock it")
		{
			std::string direction = "north";

			do_lock(locksmith, direction.data());

			THEN("this side is locked")
			{
				REQUIRE(TestWorld::Heard(locksmith, "*Click*"));
				REQUIRE(IS_SET(door->exit_info, EX_LOCKED));
			}
		}

		door->keyword = nullptr;
	}
}

// Bear call first asks whether the caller already has bears, by looking at the
// prototype of everyone who follows them. A player has no prototype.

SCENARIO("calling bears with a player following", "[do_bear_call]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a ranger followed by a player and by a bear")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto ranger = world.CreatePlayer("Warden", room, CLASS_RANGER);
		auto companion = world.CreatePlayer("Companion", room);
		auto bear = world.CreateMob("bear", room);

		// The skill table gives bear call to no class below level 53, so the
		// caller here is at that level. Nothing in the command cares why.
		ranger->level = 53;
		ranger->pcdata->learned[gsn_bear_call] = 100;
		ranger->mana = 500;

		companion->master = ranger->self;
		bear->master = ranger->self;
		bear->pIndexData->vnum = MOB_VNUM_BEAR;

		world.LinkToCharList(companion);
		world.LinkToCharList(bear);

		WHEN("they call for bears")
		{
			std::string nothing;

			do_bear_call(ranger, nothing.data());

			THEN("the bear they have is counted, and the player is passed over")
			{
				REQUIRE(TestWorld::Heard(ranger, "You already have bears to care for."));
			}
		}
	}
}
