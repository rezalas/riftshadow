#include "catch.hpp"
#include "../code/dioextra.h"
#include "../code/merc.h"
#include "../code/utility.h"
#include "world_fixture.h"

// A cabal member can ask their guardian where the cabal's item is, and the
// guardian answers with who is carrying it. When nobody is, nothing filled in
// the answer, and the guardian was made to say it anyway whenever the first
// byte of the unwritten buffer was not zero: stack contents, read out to the
// room for as far as it took to reach a zero.

namespace
{
	/// Leaves the stack below the caller full of bytes that are not zero, so a
	/// buffer that is read without being written is seen to hold something. It
	/// has no effect under the address sanitizer, which gives each function a
	/// frame of its own.
	[[gnu::noinline]] void DirtyTheStack()
	{
		volatile char scratch[6 * MAX_STRING_LENGTH];

		for (size_t i = 0; i < sizeof(scratch) - 1; i++)
			scratch[i] = 'x';

		scratch[sizeof(scratch) - 1] = '\0';
	}
}

SCENARIO("asking a cabal guardian where an item is when nobody carries it", "[report_cabal_items]")
{
	GIVEN("a cabal member in the room with their guardian, and no cabal item in anyone's hands")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom("The Inner Sanctum");
		auto member = world.CreatePlayer("Member", room);
		auto guardian = world.CreateMob("the guardian", room);

		member->cabal = 1;
		guardian->cabal = 1;
		SET_BIT(guardian->act, ACT_INNER_GUARDIAN);

		// What gets the question as far as the answer: a guardian in the room,
		// of the asker's cabal. Without these the guardian says nothing for a
		// reason that has nothing to do with the buffer.
		REQUIRE(is_cabal_guard(guardian));
		REQUIRE(member->cabal == guardian->cabal);
		REQUIRE_FALSE(is_npc(member));

		WHEN("the member asks where it is")
		{
			TestWorld::ClearOutput(member);

			DirtyTheStack();
			report_cabal_items(member, (char *)"where is the item");

			THEN("the guardian has nothing to say")
			{
				REQUIRE_FALSE(TestWorld::Heard(member, "says"));
			}
		}
	}
}
