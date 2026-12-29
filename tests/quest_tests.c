#include <string>

#include "catch.hpp"
#include "../code/handler.h"
#include "../code/merc.h"
#include "../code/mspec.h"
#include "../code/mud.h"
#include "../code/quest.h"
#include "../code/queue.h"
#include "world_fixture.h"

// The Academy weaponsmith takes a new player's academy weapon, reforges it and
// hands it back under a new name. The name was built in a std::string local to
// the function, and the weapon was pointed at that string's own storage rather
// than at a copy. The storage went when the function returned, so the player
// got back a weapon whose name was freed memory, and destroying the weapon
// later freed that memory a second time.

SCENARIO("the academy smith hands back a weapon that owns its new name", "[academy_smith_give]")
{
	GIVEN("a young player whose academy sword the smith is holding, at the reforging step")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom("The Forge");
		auto player = world.CreatePlayer("Apprentice", room);
		auto smith = world.CreateMob("the weaponsmith", room);
		auto sword = world.CreateItem("sword", "an Academy sword");

		player->level = 5;
		player->pcdata->quests[SMITH_QUEST] = 3;
		sword->pIndexData->vnum = OBJ_VNUM_SCHOOL_SWORD;
		sword->item_type = ITEM_WEAPON;
		sword->value[0] = WEAPON_SWORD;
		obj_to_char(sword, smith);

		// The component the player handed over at the step before. 24500 is the
		// first of the four metals.
		store_quest_val(player, (char *)"Smith Quest Last Component", 24500);

		REQUIRE(can_do_quest(player, SMITH_QUEST));

		WHEN("the smith reforges it, and the scene he was queued to play has run")
		{
			academy_smith_give(player, smith, sword);

			// The hand-back is the last thing queued, ten ticks out.
			for (int tick = 0; tick < 12; tick++)
				RS.Queue.ProcessQueue();

			THEN("the weapon is back with the player under a name it owns")
			{
				REQUIRE(Deref(sword->carried_by) == player);
				REQUIRE(sword->short_descr != nullptr);
				REQUIRE(std::string(sword->short_descr).rfind("a reinforced Academy ", 0) == 0);
			}

			THEN("the player moves on to finding the next metal")
			{
				REQUIRE(player->pcdata->quests[SMITH_QUEST] == 2);
			}
		}
	}
}

// A quest that walks a player somewhere does it with two queued events on one
// tick: take them out of the room they are in, put them in the next. Four
// scripts queued the pair the other way round. They were written for a queue
// that ran the newest entry first; the queue runs a tick in the order it was
// filled. Put in the new room first and then taken out of "their room", the
// player ended in no room at all, and the next thing to read their room --
// their own "look" -- went through a null pointer.

SCENARIO("the Ilopheth hermit sends the player outside when he is done talking", "[give_prog_ilopheth_hermit]")
{
	GIVEN("a player on the moss step of the quest, handing the hermit the moss in his shack")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto shack = world.CreateRoom("A Ramshackle Shack");
		auto outside = world.CreateRoom("Outside the Shack");
		RoomInVnumTable listed(outside, 9147);

		auto player = world.CreatePlayer("Seeker", shack);
		auto hermit = world.CreateMob("the hermit", shack);
		auto moss = world.CreateItem("moss", "a clump of white moss");

		moss->pIndexData->vnum = 230;
		obj_to_char(moss, hermit);
		player->pcdata->quests[TALISMANIC_QUEST] = 3;

		WHEN("the hermit's whole speech has played out")
		{
			give_prog_ilopheth_hermit(hermit, player, moss);

			// The walk outside is queued for tick 71.
			for (int tick = 0; tick < 75; tick++)
				RS.Queue.ProcessQueue();

			THEN("the player is standing outside")
			{
				REQUIRE(player->in_room == outside);
			}

			THEN("they are in the new room's list of people and out of the old one's")
			{
				bool inShack = false, isOutside = false;

				for (CHAR_DATA *rch = shack->people; rch != nullptr; rch = rch->next_in_room)
					inShack = inShack || rch == player;

				for (CHAR_DATA *rch = outside->people; rch != nullptr; rch = rch->next_in_room)
					isOutside = isOutside || rch == player;

				REQUIRE(isOutside);
				REQUIRE_FALSE(inShack);
			}

			THEN("the quest has moved on to finding the page")
			{
				REQUIRE(player->pcdata->quests[TALISMANIC_QUEST] == 4);
			}
		}
	}
}

// The doll quest is kept in the pcdata of whoever hands the doll over, and a
// charmed follower can be ordered to do the handing.

SCENARIO("the doll girl is handed her doll by a mob", "[give_prog_cimar_dollgirl]")
{
	GIVEN("the girl, and a mob holding the doll")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto girl = world.CreateMob("girl", room);
		auto follower = world.CreateMob("follower", room);
		auto witness = world.CreatePlayer("Witness", room);
		auto doll = world.CreateItem("doll", "a rag doll");

		doll->pIndexData->vnum = 2298;

		WHEN("the mob gives it to her")
		{
			give_prog_cimar_dollgirl(girl, follower, doll);

			THEN("she does not take it for the end of anybody's quest")
			{
				REQUIRE(girl->in_room == room);
				REQUIRE_FALSE(TestWorld::Heard(witness, "snatches the doll"));
			}
		}
	}
}
