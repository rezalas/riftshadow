#include <cstring>
#include <string>

#include "catch.hpp"
#include "../code/alias.h"
#include "../code/merc.h"
#include "../code/pstring.h"
#include "world_fixture.h"

// An alias swaps the first word of a line for a stored substitution and keeps
// the rest of the line. Both halves can be nearly as long as an input line, and
// the expansion used to be assembled with strcat in a buffer one line long. The
// test that was meant to catch an over-long result sat after the break that
// leaves the loop on a match, so it never ran for a substitution at all: the
// two halves together wrote up to twice the buffer.
//
// The expansion is handed to interpret, and what interpret does with it is not
// the subject here. These tests park the player in a wait state, where
// interpret files the line in the command queue instead of running it, so the
// expansion can be read back as the game was about to use it.

namespace
{
	/// The longest text the buffers a line is held in have room for. The
	/// reader accepts less than this now (MAX_INPUT_LINE), but the alias code
	/// is handed its line in one of those buffers and has to be safe for all of
	/// it, so that is the length these tests are built from.
	constexpr size_t LongestLine = MAX_INPUT_LENGTH - 2;

	/// What an expansion is cut to: the longest line the reader accepts.
	constexpr size_t LongestAccepted = MAX_INPUT_LINE;

	/// Gives the player one alias, the way do_alias stores it.
	void GiveAlias(CHAR_DATA *player, const char *word, const std::string &substitution)
	{
		player->pcdata->alias[0] = palloc_string(word);
		player->pcdata->alias_sub[0] = palloc_string(substitution.c_str());
	}

	/// Runs a line through alias expansion as the game loop does for a playing
	/// connection, with the player waiting, and returns what was queued.
	std::string ExpandWhileWaiting(CHAR_DATA *player, std::string line)
	{
		DESCRIPTOR_DATA *connection = Deref(player->desc);

		REQUIRE(connection != nullptr);

		player->wait = 12;
		player->pcdata->write_next = 0;
		player->pcdata->queue[0][0] = '\0';

		substitute_alias(connection, line.data());

		return player->pcdata->queue[0];
	}
}

SCENARIO("an alias swaps the first word and keeps the rest of the line", "[substitute_alias]")
{
	GIVEN("a player with an alias")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Shorthand", room);

		GiveAlias(player, "gg", "say hello");

		WHEN("a line starts with the alias")
		{
			auto queued = ExpandWhileWaiting(player, "gg there");

			THEN("the substitution takes its place")
			{
				REQUIRE(queued == "say hello there");
				REQUIRE_FALSE(TestWorld::Heard(player, "Alias substitution too long"));
			}
		}

		WHEN("a line starts with a longer word that the alias is only a prefix of")
		{
			auto queued = ExpandWhileWaiting(player, "ggg there");

			THEN("the line is left alone")
			{
				REQUIRE(queued == "ggg there");
			}
		}
	}
}

SCENARIO("an alias expansion is cut to the length of an input line", "[substitute_alias]")
{
	GIVEN("a player whose alias stands for most of a line")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Longhand", room);

		// "alias a <substitution>" has to fit on a line the reader accepts.
		std::string substitution = "say " + std::string(LongestAccepted - std::strlen("alias a ") - 4, 'b');

		GiveAlias(player, "a", substitution);

		WHEN("the rest of the line is as long as a line can make it")
		{
			std::string rest(LongestLine - 2, 'c');
			auto queued = ExpandWhileWaiting(player, "a " + rest);

			THEN("the player is told, and what runs is the front of the expansion")
			{
				REQUIRE(TestWorld::Heard(player, "Alias substitution too long. Truncated."));
				REQUIRE(queued.size() == LongestAccepted);
				REQUIRE(queued == (substitution + " " + rest).substr(0, LongestAccepted));
			}
		}

		WHEN("the rest of the line is short enough for the expansion to fit")
		{
			auto queued = ExpandWhileWaiting(player, "a cc");

			THEN("nothing is cut")
			{
				REQUIRE(queued == substitution + " cc");
				REQUIRE_FALSE(TestWorld::Heard(player, "Alias substitution too long"));
			}
		}
	}
}

SCENARIO("the alias command can show an alias as long as a line allows", "[do_alias]")
{
	GIVEN("a player who defines the longest alias one line can carry")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Longhand", room);

		std::string substitution(LongestLine - std::strlen("alias a "), 'b');
		std::string define = "a " + substitution;

		do_alias(player, define.data());

		REQUIRE(player->pcdata->alias_sub[0] != nullptr);
		REQUIRE(substitution == player->pcdata->alias_sub[0]);

		WHEN("they list their aliases")
		{
			TestWorld::ClearOutput(player);
			do_alias(player, (char *)"");

			THEN("the whole alias is shown")
			{
				REQUIRE(TestWorld::Heard(player, "Your current aliases are:"));
				REQUIRE(TestWorld::Heard(player, ("    a:  " + substitution + "\n\r").c_str()));
			}
		}

		WHEN("they ask what it stands for")
		{
			TestWorld::ClearOutput(player);
			do_alias(player, (char *)"a");

			THEN("the whole alias is shown")
			{
				REQUIRE(TestWorld::Heard(player, ("a aliases to '" + substitution + "'.\n\r").c_str()));
			}
		}
	}
}
