#include <string>

#include "catch.hpp"
#include "../code/iprog.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "world_fixture.h"

// The fight progs of everything a character carries run one after another in
// the same round, so an earlier one can have killed the opponent by the time a
// later one's turn comes. These four reached for the opponent without asking.
// Each fires on a roll, so each is run often enough to be sure it has fired.

namespace
{
	/// Something worn, which is all a fight prog asks of its object.
	OBJ_DATA *WornItem(TestWorld &world, CHAR_DATA *wearer, WearLocation where)
	{
		auto item = world.CreateItem("relic", "a relic");

		obj_to_char(item, wearer);
		item->wear_loc = where;

		return item;
	}
}

SCENARIO("an item's fight prog runs when the opponent is already gone", "[fight_prog]")
{
	GIVEN("a character in a fighting stance with nobody left to fight")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto wearer = world.CreatePlayer("Bearer", room);
		auto witness = world.CreatePlayer("Witness", room);

		wearer->position = POS_FIGHTING;

		WHEN("the Devil's Eye has its turn")
		{
			auto eye = WornItem(world, wearer, WEAR_HOLD);

			for (int round = 0; round < 400; round++)
				fight_prog_devils_eye(eye, wearer);

			THEN("it does nothing")
			{
				// The Eye's lines go to the room, not to its wearer.
				REQUIRE_FALSE(TestWorld::Heard(witness, "Devil's Eye"));
			}
		}

		WHEN("the Cankerworm has its turn")
		{
			auto axe = WornItem(world, wearer, WEAR_WIELD);

			for (int round = 0; round < 200; round++)
				fight_prog_cankerworm(axe, wearer);

			THEN("it does nothing")
			{
				REQUIRE_FALSE(TestWorld::Heard(wearer, "Cankerworm"));
				REQUIRE_FALSE(TestWorld::Heard(witness, "Cankerworm"));
			}
		}

		WHEN("a tattoo of scales that drains its opponent has its turn")
		{
			auto tattoo = WornItem(world, wearer, WEAR_BRAND);

			tattoo->value[2] = 1;

			for (int round = 0; round < 200; round++)
				fight_prog_scales(tattoo, wearer);

			THEN("it does nothing")
			{
				REQUIRE_FALSE(TestWorld::Heard(wearer, "begins to glow"));
			}
		}

		WHEN("a tattoo of scales that refreshes its wearer has its turn")
		{
			auto tattoo = WornItem(world, wearer, WEAR_BRAND);

			tattoo->value[2] = 2;

			for (int round = 0; round < 200; round++)
				fight_prog_scales(tattoo, wearer);

			THEN("it still works, because it needs no opponent")
			{
				REQUIRE(TestWorld::Heard(wearer, "you feel invigorated!"));
			}
		}

		WHEN("they invoke the mandala of Zethus")
		{
			auto tattoo = WornItem(world, wearer, WEAR_BRAND);
			std::string nothing;

			tattoo->value[0] = 5;
			invoke_prog_tattoo_zethus(tattoo, wearer, nothing.data());

			THEN("they are told they must be fighting, and the tattoo keeps its energy")
			{
				REQUIRE(TestWorld::Heard(wearer, "You must be fighting to invoke the mandala."));
				REQUIRE(tattoo->value[0] == 5);
			}
		}

		WHEN("they try to sap an opponent's strength into the tattoo")
		{
			auto tattoo = WornItem(world, wearer, WEAR_BRAND);
			std::string nothing;

			verb_prog_energize_tattoo(tattoo, wearer, nothing.data());

			THEN("they are told they must be fighting")
			{
				REQUIRE(TestWorld::Heard(wearer, "You must be fighting to sap your opponent's strength."));
			}
		}

		WHEN("the thing invoked is worn somewhere other than as a brand")
		{
			auto ring = WornItem(world, wearer, WEAR_HOLD);
			std::string nothing;

			invoke_prog_tattoo_zethus(ring, wearer, nothing.data());
			verb_prog_energize_tattoo(ring, wearer, nothing.data());

			THEN("neither prog has a tattoo to work with, and neither says anything")
			{
				REQUIRE(std::string(TestWorld::Output(wearer)).empty());
			}
		}
	}
}
