#include <string>

#include "catch.hpp"
#include "../code/const.h"
#include "../code/merc.h"
#include "../code/skills.h"
#include "world_fixture.h"

// A skill can improve when its use fails, by one to three points at a time,
// and the player is told which of two things happened: it improved, or it
// reached 100 and is perfected. The second message was written only for a gain
// that lands on 100 exactly. From 98 or 99 a gain of two or three goes past
// it, neither message was written, and what was sent to the player was the
// message buffer as the stack had left it.
//
// Whether a use improves a skill is a roll, so the test keeps failing at a
// skill until it improves. It alternates between two skills, because the
// buffer that was sent unwritten sits where the last call left it, and would
// otherwise still hold the right words from the round before.

namespace
{
	/// The first skills a character of this class and level can improve at.
	std::vector<int> ImprovableSkills(CHAR_DATA *ch, size_t wanted)
	{
		std::vector<int> found;

		for (int sn = 1; sn < MAX_SKILL && found.size() < wanted; sn++)
		{
			if (skill_table[sn].name == nullptr)
				break;

			if (skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())] <= ch->level)
				found.push_back(sn);
		}

		return found;
	}
}

SCENARIO("a skill that improves past 100 on a failure is reported as perfected", "[check_improve]")
{
	GIVEN("a player one point short of perfecting two skills")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Student", room);
		auto skills = ImprovableSkills(player, 2);

		REQUIRE(skills.size() == 2);

		WHEN("they fail at each in turn until it improves, many times over")
		{
			bool everyMessageNamedItsSkill = true;
			int improvements = 0;

			for (int round = 0; round < 40; round++)
			{
				const int sn = skills[round % 2];
				const std::string expected = std::string("manage to perfect ") + skill_table[sn].name + "!";

				player->pcdata->learned[sn] = 99;
				TestWorld::ClearOutput(player);

				for (int attempt = 0; attempt < 100000 && player->pcdata->learned[sn] == 99; attempt++)
					check_improve(player, sn, false, 1);

				if (player->pcdata->learned[sn] != 100)
					continue;

				improvements++;

				if (!TestWorld::Heard(player, expected.c_str()))
					everyMessageNamedItsSkill = false;
			}

			THEN("every improvement is announced as perfecting that skill")
			{
				REQUIRE(improvements == 40);
				REQUIRE(everyMessageNamedItsSkill);
			}
		}
	}
}
