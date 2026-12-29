#include <string>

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

// A portal can have a number of charges, and it closes behind whoever uses the
// last one. Followers go through after their leader, each by a call back into
// the same function, and the leader's copy of that function went on walking
// the room it had left and reading the portal after a follower had used it up.

SCENARIO("a follower uses a portal's last charge", "[do_enter]")
{
	GIVEN("a leader and a follower at a portal with two charges")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto here = world.CreateRoom("Here");
		auto there = world.CreateRoom("There");
		RoomInVnumTable listed(there, 4321);
		auto leader = world.CreatePlayer("Leader", here);
		auto follower = world.CreatePlayer("Follower", here);
		auto bystander = world.CreatePlayer("Bystander", here);
		auto portal = world.CreateItem("portal", "a shimmering portal");
		auto portalHandle = portal->self;

		portal->item_type = ITEM_PORTAL;
		portal->value[0] = 2;
		portal->value[3] = 4321;
		obj_to_room(portal, here);

		// On the list of every object in the game, as a real one is. That list
		// owns what is on it, and extract_obj destroys an object by taking it
		// off; a fixture object that is not listed is only unlinked, and the
		// portal has to really go for this to be the case in the game.
		object_list.push_front(std::unique_ptr<OBJ_DATA>(portal));
		portal->globalNode = object_list.begin();

		follower->master = leader->self;

		WHEN("the leader steps in")
		{
			std::string name = "portal";

			do_enter(leader, name.data());

			// Looked at before anything is asserted, so that a failure below
			// cannot skip the tidying up.
			const bool portalGone = Deref(portalHandle) == nullptr;

			// If a regression left the portal alive, the list must give it up
			// before the fixture frees it, or both would own it.
			if (!portalGone)
			{
				portal->globalNode->release();
				object_list.erase(portal->globalNode);
				portal->globalNode = {};
			}

			THEN("both arrive, the bystander stays, and the portal is gone")
			{
				REQUIRE(leader->in_room == there);
				REQUIRE(follower->in_room == there);
				REQUIRE(bystander->in_room == here);
				REQUIRE(portalGone);
				REQUIRE(TestWorld::Heard(follower, "You follow Leader."));
			}
		}

		WHEN("nobody uses it")
		{
			THEN("it is still there, and is handed back to the fixture")
			{
				REQUIRE(Deref(portalHandle) == portal);
			}

			portal->globalNode->release();
			object_list.erase(portal->globalNode);
			portal->globalNode = {};
		}
	}
}
