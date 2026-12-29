#include <string>

#include "catch.hpp"
#include "../code/characterClasses/warrior.h"
#include "../code/magic.h"
#include "../code/merc.h"
#include "../code/tables.h"
#include "world_fixture.h"

// "style <name>" looks the name up and, before it asks whether the name was a
// style at all, makes sure the character has at least 2% in the skill the style
// is named after. A word that is no style looks up as row 0, whose name is
// "none"; there is no skill called that, so the skill number came back -1 and
// the 2 was written one short before the start of learned[]. That short is the
// last of the hunger and thirst counters, so any character of any class typing
// "style foo" set their own dehydration.

SCENARIO("naming a fighting style that does not exist", "[do_style]")
{
	GIVEN("a player who knows no fighting styles and is not dehydrated")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Stylist", room);

		for (short &condition : player->pcdata->condition)
			condition = 0;

		REQUIRE(skill_lookup(style_table[0].name) == -1);

		WHEN("they ask for a style by a word that is not one")
		{
			do_style(player, (char *)"foo");

			THEN("they are told so")
			{
				REQUIRE(TestWorld::Heard(player, "You aren't familiar with any such style."));
			}

			THEN("nothing next to their skills is written")
			{
				for (short condition : player->pcdata->condition)
					REQUIRE(condition == 0);
			}
		}
	}
}

SCENARIO("naming a fighting style the character has not learned", "[do_style]")
{
	GIVEN("a player who knows no fighting styles")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Stylist", room);

		const int styleSkill = skill_lookup(style_table[1].name);

		REQUIRE(styleSkill >= 0);
		REQUIRE(player->pcdata->learned[styleSkill] == 0);

		WHEN("they ask for a real style by name")
		{
			std::string name = style_table[1].name;

			do_style(player, name.data());

			THEN("they are told they are not familiar with it")
			{
				REQUIRE(TestWorld::Heard(player, "You aren't familiar with any such style."));
			}

			THEN("the skill it is named after is still raised to the 2% floor, as it always was")
			{
				// Odd, and kept: the floor is applied before the test for whether
				// the character has the style. Only the write for a name that is
				// no style was a defect.
				REQUIRE(player->pcdata->learned[styleSkill] == 2);
			}
		}
	}
}

// Offhand disarm takes whatever the opponent has in their off hand: a second
// weapon, a shield, something held, or a light. The search marked the light as
// found whether or not there was one, so an opponent with nothing in any of the
// four had "nothing" disarmed.

SCENARIO("offhand disarm against an opponent with nothing in the off hand", "[do_offhand]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a warrior with a weapon, fighting an opponent who holds nothing")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto warrior = world.CreatePlayer("Duelist", room);
		auto opponent = world.CreatePlayer("Target", room);
		auto sword = world.CreateItem("sword", "a plain sword");

		sword->item_type = ITEM_WEAPON;
		obj_to_char(sword, warrior);
		sword->wear_loc = WEAR_WIELD;

		warrior->pcdata->learned[skill_lookup("offhand disarm")] = 100;
		warrior->fighting = opponent->self;
		opponent->fighting = warrior->self;

		WHEN("they try it, as often as it takes for the attempt to succeed")
		{
			for (int attempt = 0; attempt < 40; attempt++)
			{
				std::string nothing;

				TestWorld::ClearOutput(warrior);
				do_offhand(warrior, nothing.data());

				REQUIRE(TestWorld::Heard(warrior, "Your opponent is not wielding anything in their off hand."));
			}

			THEN("the opponent is still there with nothing")
			{
				REQUIRE(opponent->carrying == nullptr);
			}
		}

		warrior->fighting = {};
		opponent->fighting = {};
	}
}

// Entwine puts an affect on both ends of the whip, and uncoil takes both off.
// The two can part: ending a fight strips entwine from the fighters it ends it
// for, and the coiler need not be one of them. Uncoil then found the coiler,
// did not find their half, and removed "no affect" from them.

SCENARIO("uncoiling from somebody who no longer has their half of the whip", "[do_uncoil]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a warrior whose whip is round somebody, and that somebody with no affect of their own")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto coiler = world.CreatePlayer("Lasher", room);
		auto held = world.CreatePlayer("Held", room);

		AFFECT_DATA af;

		init_affect(&af);
		af.type = gsn_entwine;
		af.where = TO_AFFECTS;
		af.duration = 5;
		af.modifier = 0;
		af.owner = held->self;
		affect_to_char(coiler, &af);

		// Something else on the one who was held. With no affects at all the
		// removal gives up before it looks at what it was asked to remove, and
		// most characters in a fight have something on them.
		AFFECT_DATA other;

		init_affect(&other);
		other.type = gsn_blindness;
		other.where = TO_AFFECTS;
		other.duration = 5;
		affect_to_char(held, &other);

		REQUIRE(is_affected(coiler, gsn_entwine));
		REQUIRE_FALSE(is_affected(held, gsn_entwine));

		WHEN("the warrior uncoils")
		{
			std::string nothing;

			do_uncoil(coiler, nothing.data());

			THEN("their own half comes off, and that is all")
			{
				REQUIRE_FALSE(is_affected(coiler, gsn_entwine));
				REQUIRE(is_affected(held, gsn_blindness));
			}
		}
	}
}
