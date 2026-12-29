#include "catch.hpp"
#include "../code/characterClasses/paladin.h"
#include "../code/fight.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "world_fixture.h"

// Indomitable spirit keeps a paladin on their feet below zero hit points, and
// its end function kills them if it runs out while they are down there. The
// same function also runs when they die some other way, because death strips
// every affect. It killed them again from inside that strip, the second death
// stripped the same affect again, and so on until the stack was gone.
//
// raw_kill marks its victim as being killed for as long as it runs, and the
// end function asks. A death needs the database and the corpse prototypes,
// which the fixture does not have, so the mark is made here by hand: what is
// tested is that the end function does nothing for a character who carries it.

SCENARIO("the end of an indomitable spirit does not kill the dead a second time", "[ispirit_end]")
{
	GIVEN("a paladin below zero hit points with the spirit on them")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto paladin = world.CreatePlayer("Stalwart", room, CLASS_PALADIN);
		auto witness = world.CreatePlayer("Witness", room);

		AFFECT_DATA af;

		init_affect(&af);
		af.end_fun = ispirit_end;

		paladin->hit = -200;
		paladin->mana = 100;

		WHEN("the spirit ends because they are being killed, whatever their position says")
		{
			// stop_fighting, the first thing raw_kill does, stands a dying
			// character up, and a cleave never marked them dead to begin with.
			paladin->position = POS_STANDING;

			REQUIRE_FALSE(is_being_killed(paladin));

			{
				KillInProgress dying(paladin);

				REQUIRE(is_being_killed(paladin));
				REQUIRE_FALSE(is_being_killed(witness));

				ispirit_end(paladin, &af);
			}

			THEN("nothing more happens to them, and the mark is gone when the kill is over")
			{
				REQUIRE_FALSE(TestWorld::Heard(witness, "collapses under the strain"));
				REQUIRE_FALSE(TestWorld::Heard(witness, "is DEAD"));
				REQUIRE_FALSE(is_being_killed(paladin));
			}
		}

		WHEN("the spirit ends while they are above zero")
		{
			paladin->hit = 5;
			paladin->position = POS_STANDING;

			ispirit_end(paladin, &af);

			THEN("they live")
			{
				REQUIRE_FALSE(TestWorld::Heard(witness, "collapses under the strain"));
			}
		}
	}
}
