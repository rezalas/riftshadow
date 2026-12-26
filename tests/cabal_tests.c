#include <string>

#include "catch.hpp"
#include "../code/merc.h"
#include "../code/cabal.h"
#include "../code/lookup.h"
#include "../code/magic.h"
#include "../code/tables.h"
#include "../code/db.h"
#include "world_fixture.h"

char_data* TestHelperCreatePlayer(char *name = "player 1")
{
	auto player = new char_data();
	player->pcdata = std::make_unique<pc_data>();
	player->name = name;
	auto dnew = new descriptor_data();
	dnew->self = descriptorHandles.Add(dnew);	// as new_descriptor would
	dnew->showstr_head = nullptr;
	dnew->showstr_point = nullptr;
	dnew->outsize = 2000;
	dnew->pEdit = nullptr;	  /* OLC */
	dnew->pString = nullptr; /* OLC */
	dnew->editor = 0;	  /* OLC */
	dnew->outbuf = new char[dnew->outsize];
	dnew->outtop = 0;	
	player->desc = dnew->self;

	return player;
}

void TestHelperAddPlayerToCabal(char_data* player, char *cabalName = "guild")
{
	auto cabalCode = cabal_lookup(cabalName);
	player->cabal = cabalCode;
	player->pcdata->cabal_level = cabal_table[cabalCode].start_level;
	cabal_members[cabalCode]++;
}

SCENARIO("testing cabal horde check", "[check_horde]")
{
    GIVEN("a character in horde")
    {
        char_data* player = TestHelperCreatePlayer("player 1");
        player->cabal = CABAL_HORDE;

        WHEN("check_horde is called")
        {
            bool result = check_horde(player);

            THEN("it should return true")
            {
                REQUIRE(result == true);
            }
        }
    }
    GIVEN("a character not in horde but in another cabal")
    {
        char_data* player = new char_data();
        player->cabal = CABAL_BOUNTY;

        WHEN("check_horde is called")
        {
            bool result = check_horde(player);

            THEN("it should return false")
            {
                REQUIRE(result == false);
            }
        }
    }
    GIVEN("a character not in any cabal")
    {
        char_data* player = new char_data();

        WHEN("check_horde is called")
        {
            bool result = check_horde(player);

            THEN("it should return false")
            {
                REQUIRE(result == false);
            }
        }
    }
}

SCENARIO("testing update cabal skills","[update_cskills]")
{
	GIVEN("a null value instead of a character")
	{
		WHEN("update_cskills is called ")
		{
			THEN("it should return without crashing")
			{				
				REQUIRE_NOTHROW(update_cskills(nullptr));
			}
		}
	}
	GIVEN("a character not in a cabal")
	{
		WHEN("update_cskills is called")
		{
			auto player = TestHelperCreatePlayer("player 1");

			for (auto skill : cabal_skills)
			{
				auto sn = skill_lookup(skill.skill);
				if (sn < 0)
					continue;
				player->pcdata->learned[sn] = 70;
			}

			update_cskills(player);
			THEN("it should set all cabal skills to zero")
			{
				for(auto skill : cabal_skills)
				{
					auto sn = skill_lookup(skill.skill);
					if (sn < 0)
						continue;
					REQUIRE(player->pcdata->learned[sn] == 0);
				}
			}
		}
	}
	GIVEN("a character in a cabal")
	{
		WHEN("update_cskills is called")
		{
			auto player = TestHelperCreatePlayer("player 1");
			TestHelperAddPlayerToCabal(player);

			update_cskills(player);
			THEN("only skills associated with that cabal should increase, and only skills the player has levels for.")
			{
				for(auto skill : cabal_skills)
				{
					auto sn = skill_lookup(skill.skill);
					if (sn < 0) // "isolation"/"hunters stealth" have no skill; learned[-1] is UB
						continue;

					if(skill.cabal != player->cabal)
					{
						REQUIRE(player->pcdata->learned[sn] == 0);
					}
					else if(player->pcdata->cabal_level < skill.level)
					{
						REQUIRE(player->pcdata->learned[sn] == 0);
					}
					else
					{
						REQUIRE(player->pcdata->learned[sn] > 0);
					}
				}
			}
		
		}
	}
}
// Hiring a mercenary first looks through everyone in the game for one the
// caster already has. The search kept what it found in a variable of its own,
// and the test after it read a different one, which nothing had ever written.

namespace
{
	/// Leaves a pattern where the next call's locals will be, so that a local
	/// which is read without being written is seen to hold something. It has
	/// no effect under the address sanitizer, which gives each function a
	/// clean frame.
	[[gnu::noinline]] void DirtyTheStack()
	{
		volatile char scratch[6 * MAX_STRING_LENGTH];

		for (size_t i = 0; i < sizeof(scratch) - 1; i++)
			scratch[i] = 'x';

		scratch[sizeof(scratch) - 1] = '\0';
	}
}

SCENARIO("hiring a mercenary when the caster has none", "[spell_hire_mercenary]")
{
	GIVEN("a bounty hunter with no mercenary anywhere in the game")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto hunter = world.CreatePlayer("Hunter", room);

		WHEN("they ask for a kind of mercenary that does not exist")
		{
			std::string name = "dragon";
			char *before = target_name;

			target_name = name.data();
			DirtyTheStack();
			spell_hire_mercenary(skill_lookup("hire mercenary"), 50, hunter, SpellTarget(), CastMode());
			target_name = before;

			THEN("they are told so, not that they already have one")
			{
				REQUIRE(TestWorld::Heard(hunter, "Invalid mercenary choice."));
				REQUIRE_FALSE(TestWorld::Heard(hunter, "You already have a mercenary."));
			}
		}
	}
}
