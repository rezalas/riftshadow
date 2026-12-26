#include <string>

#include <cstring>

#include "catch.hpp"
#include "world_fixture.h"
#include "../code/mprog.h"
#include "../code/enums.h"
#include "../code/mud.h"
#include "../code/recycle.h"

// mprog_give and mprog_drop queue the unlink and the relink as two separate
// events on the same tick, so their relative order decides which inventory the
// object ends up in. Both were inverted: obj_to_char/obj_to_room repoint
// carried_by, so the trailing obj_from_char acted on the destination instead of
// the mob, leaving the object linked in two lists at once.
SCENARIO("Testing a mob handing an object to a character", "[mprog_give]")
{
	GIVEN("a mob carrying an object, and a character in the same room")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto mob = world.CreateMob("Mob", room);
		auto ch = world.CreatePlayer("Player", room);
		auto obj = world.CreateItem("test_trinket", "a test trinket");

		obj_to_char(obj, mob);

		REQUIRE(mob->carrying == obj);

		WHEN("mprog_give queues the handover and the queue is processed")
		{
			mprog_give(1, nullptr, obj, mob, ch);
			RS.Queue.ProcessQueue();

			THEN("the object leaves the mob and is carried by the character")
			{
				REQUIRE(Deref(obj->carried_by) == ch);
				REQUIRE(ch->carrying == obj);
				REQUIRE(mob->carrying == nullptr);
			}
		}
	}
}

SCENARIO("Testing a mob dropping an object", "[mprog_drop]")
{
	GIVEN("a mob carrying an object")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto mob = world.CreateMob("Mob", room);
		auto obj = world.CreateItem("test_trinket", "a test trinket");

		obj_to_char(obj, mob);

		REQUIRE(mob->carrying == obj);

		WHEN("mprog_drop queues the drop and the queue is processed")
		{
			mprog_drop(1, nullptr, obj, mob, mob);
			RS.Queue.ProcessQueue();

			THEN("the object leaves the mob and lies in the room")
			{
				REQUIRE(Deref(obj->carried_by) == nullptr);
				REQUIRE(obj->in_room == room);
				REQUIRE(room->contents == obj);
				REQUIRE(mob->carrying == nullptr);
			}
		}
	}
}

//
// pulse_prog_demon -- the summoned demon's per-pulse behaviour.
//
// It gives up and returns to the Hells when its quarry is gone, and one of the
// ways "gone" is spelled is `hunting` no longer resolving to anybody. The
// give-up branch used to announce having taken the quarry's soul without
// checking there was a quarry to read.
//
// Reachability, stated because it changes what this test is worth: nothing in
// the tree spawns the mobs this prog is attached to (area/skills.are hangs it
// on vnums 2935-2937, which no code creates and no area resets), so the crash
// is latent rather than live. The guard is still wrong, and the call below is
// the branch nothing else reaches.
//

SCENARIO("a demon whose quarry is gone gives up without reading it", "[mprog_demon]")
{
	GIVEN("a demon with a master and no quarry")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		// Both NPCs: extract_char's die_follower walk reaches can_see, which
		// reads pcdata on anything that is not one.
		auto master = world.CreateMob("Summoner", room);
		auto demon = world.CreateMob("Demon", room);

		demon->master = master->self;

		REQUIRE(Deref(demon->hunting) == nullptr);

		WHEN("the pulse comes round")
		{
			pulse_prog_demon(demon);

			THEN("it runs the give-up branch through instead of dereferencing the quarry it does not have")
			{
				// Reaching char_from_room is the observable end of that branch.
				// The extract stops short of freeing here, since this demon was
				// never linked into char_list, so the room is what to assert on.
				REQUIRE(demon->in_room == nullptr);
			}
		}
	}
}

SCENARIO("a freshly allocated item program block is empty", "[new_iprog]")
{
	GIVEN("a block of memory that has been used and released")
	{
		// The allocator hands the next request of this size the block just
		// released, so the new block starts out holding whatever was written
		// here. Fresh pages come back zeroed, which is why the state this
		// checks for cannot be observed on the first allocation of a run.
		auto used = new IPROG_DATA;
		memset(used, 0xFF, sizeof(IPROG_DATA));
		delete used;

		WHEN("a program block is allocated")
		{
			IPROG_DATA *iprogs = new_iprog();

			THEN("both halves are null, the programs as well as their names")
			{
				REQUIRE(iprogs->wear_prog == nullptr);
				REQUIRE(iprogs->greet_prog == nullptr);
				REQUIRE(iprogs->hit_prog == nullptr);
				REQUIRE(iprogs->wear_name == nullptr);
				REQUIRE(iprogs->hit_name == nullptr);
			}

			delete iprogs;
		}
	}
}

// Three mob progs that read something on the far side of a search or a handle
// without asking whether it was there.

SCENARIO("the ranger guildguard dies away from its ward", "[death_prog_cim]")
{
	GIVEN("the guard in a room that does not hold the ward")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto guard = world.CreateMob("guildguard", room);
		auto killer = world.CreatePlayer("Slayer", room);

		WHEN("its death prog runs")
		{
			bool handled = death_prog_cim(guard, killer);

			THEN("there is no ward to remove, and the prog answers as it always does")
			{
				REQUIRE(handled);
				REQUIRE(guard->in_room == room);
			}
		}
	}
}

SCENARIO("a lesser demon is attacked after its summoner has left the game", "[attack_prog_lesser_demon]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a summoned demon whose summoner is gone, and somebody attacking it")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto limbo = world.CreateRoom("Limbo");
		RoomInVnumTable listed(limbo, 3);
		auto demon = world.CreateMob("furcas", room);
		auto attacker = world.CreatePlayer("Slayer", room);

		demon->pIndexData->vnum = MOB_VNUM_FURCAS;

		AFFECT_DATA af;

		init_affect(&af);
		af.type = gsn_lesser_demon;
		af.where = TO_AFFECTS;
		af.duration = 12;
		affect_to_char(demon, &af);

		WHEN("the attack prog runs")
		{
			attack_prog_lesser_demon(demon, attacker);

			// Read before anything is asserted. The prog queues the demon's
			// removal, which holds the demon by pointer, and that has to be
			// run whether or not the assertions pass, so nothing is left
			// waiting on a mob the fixture has freed.
			const bool sentToLimbo = demon->in_room == limbo;

			RS.Queue.ProcessQueue();

			THEN("the demon curses its attacker and leaves, with nobody to send word to")
			{
				REQUIRE(TestWorld::Heard(attacker, "you fool, you'll pay for this!"));
				REQUIRE(TestWorld::Heard(attacker, "vanishes in a crimson flash!"));
				REQUIRE(sentToLimbo);
			}
		}
	}
}

SCENARIO("the Arangird patrol cannot take its step", "[pulse_prog_arangird_patrol]")
{
	GIVEN("the patrol at a post on its route, in a room with no exits")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto patrol = world.CreateMob("patrol", room);

		room->vnum = 21847;

		WHEN("its pulse comes round often enough for it to try")
		{
			// It tries three times in ten.
			for (int pulse = 0; pulse < 80; pulse++)
				pulse_prog_arangird_patrol(patrol);

			THEN("it stays at its post")
			{
				REQUIRE(patrol->in_room == room);
			}
		}

		room->vnum = 0;
	}
}

// Malaphar grants or withholds a favor according to what he is given, and the
// favor is kept in the giver's pcdata. "give" is one of the things a charmed
// follower can be ordered to do, and a follower is a mob.

SCENARIO("Malaphar is handed something by a mob", "[give_prog_malaphar][bribe_prog_malaphar]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("Malaphar, summoned, and a mob with something to give him")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto malaphar = world.CreateMob("malaphar", room);
		auto follower = world.CreateMob("follower", room);
		auto witness = world.CreatePlayer("Witness", room);
		auto gift = world.CreateItem("bauble", "a bauble");

		AFFECT_DATA af;

		init_affect(&af);
		af.type = gsn_lesser_demon;
		af.where = TO_AFFECTS;
		af.duration = 12;
		affect_to_char(malaphar, &af);

		WHEN("the mob gives him a thing")
		{
			give_prog_malaphar(malaphar, follower, gift);

			THEN("he takes no notice and stays")
			{
				REQUIRE(malaphar->in_room == room);
				REQUIRE_FALSE(TestWorld::Heard(witness, "Malaphar"));
				REQUIRE_FALSE(TestWorld::Heard(witness, "pauper"));
			}
		}

		WHEN("the mob gives him gold")
		{
			bribe_prog_malaphar(malaphar, follower, 20000);

			THEN("he takes no notice and stays")
			{
				REQUIRE(malaphar->in_room == room);
				REQUIRE_FALSE(TestWorld::Heard(witness, "Malaphar"));
			}
		}
	}
}
