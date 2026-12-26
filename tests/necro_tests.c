#include <string>

#include "catch.hpp"
#include "../code/characterClasses/necro.h"
#include "../code/magic.h"
#include "../code/merc.h"
#include "world_fixture.h"

// Dark vessel makes a necromancer's urn out of a corpse. Its first question is
// whether the urn the caster already has is at least as strong as the corpse,
// and it asked that before it had looked to see whether a corpse was found.

SCENARIO("dark vessel on a corpse that is not there", "[spell_dark_vessel]")
{
	GIVEN("a necromancer who already carries an urn")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto necromancer = world.CreatePlayer("Mortician", room, CLASS_NECROMANCER);
		auto urn = world.CreateItem("urn", "a dark urn");

		urn->item_type = ITEM_URN;
		urn->value[3] = 10;
		obj_to_char(urn, necromancer);

		WHEN("they name a corpse that is not in the room")
		{
			std::string name = "nothing";
			char *before = target_name;

			target_name = name.data();
			spell_dark_vessel(0, 50, necromancer, SpellTarget(), CastMode());
			target_name = before;

			THEN("they are told no corpse was selected, and the urn is as it was")
			{
				REQUIRE(TestWorld::Heard(necromancer, "You fail to select a corpse"));
				REQUIRE(urn->value[3] == 10);
			}
		}
	}
}
