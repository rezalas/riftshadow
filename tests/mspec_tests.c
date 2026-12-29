#include "catch.hpp"
#include "../code/merc.h"
#include "../code/mspec.h"
#include "../code/mud.h"
#include "../code/queue.h"
#include "world_fixture.h"

// The academy pet answers a new player who asks it for food, water, a boat or
// a guild by walking them there and making them type the command. The line
// that tells the player so was a format string with one closing brace too
// many. fmt does not print a malformed format, it throws, and nothing between
// here and the game loop catches: the first new player to ask their pet for
// help ended the process.

SCENARIO("the academy pet makes its owner run a command", "[apet_force]")
{
	GIVEN("a player")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Pupil", room);

		player->wait = 40;

		// The queued entries hold the player, who does not outlive the test, so
		// they are cancelled on the way out whether or not an assertion failed.
		struct CancelQueued
		{
			CHAR_DATA *ch;
			~CancelQueued() { RS.Queue.DeleteQueuedEventsInvolving(ch); }
		} cancel{player};

		WHEN("the pet forces a command on them")
		{
			THEN("the command and the message about it are queued, and nothing is thrown")
			{
				REQUIRE_NOTHROW(apet_force(player, "list", 2));
				REQUIRE(RS.Queue.HasQueuePending(player));
				REQUIRE(player->wait == 20);
			}
		}
	}
}
