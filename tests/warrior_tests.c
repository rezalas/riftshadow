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
