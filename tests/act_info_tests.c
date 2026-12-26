#include <algorithm>
#include <cstring>
#include <string>

#include "catch.hpp"
#include "../code/act_info.h"
#include "../code/db.h"
#include "../code/handler.h"
#include "../code/merc.h"
#include "../code/pstring.h"
#include "world_fixture.h"

// A character's description is never null. new_char points it at the shared
// empty string, every loader and every editing path stores a string, and the
// readers rely on that: looking at someone and saving a player both test
// description[0] without asking whether there is a description to index.
//
// "description clear" was the one path that stored null instead, so a player
// who cleared their description crashed the server for the next person to look
// at them, themselves included, or at their own next save.

SCENARIO("clearing a description leaves one that can still be read", "[do_description]")
{
	GIVEN("a player with a description, and somebody else in the room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Blank", room);
		auto onlooker = world.CreatePlayer("Watcher", room);

		player->race = race_lookup("human");
		onlooker->race = race_lookup("human");
		player->description = palloc_string("A tall figure in gray.\n\r");

		WHEN("the player clears it")
		{
			do_description(player, (char *)"clear");

			THEN("the description is empty, not missing")
			{
				REQUIRE(player->description != nullptr);
				REQUIRE(player->description[0] == '\0');
			}

			THEN("the player is told so, and shown that nothing is left")
			{
				REQUIRE(TestWorld::Heard(player, "Description cleared."));
				REQUIRE(TestWorld::Heard(player, "Your description is:"));
				REQUIRE(TestWorld::Heard(player, "(None)"));
			}

			AND_WHEN("somebody looks at them")
			{
				TestWorld::ClearOutput(onlooker);
				show_char_to_char_1(player, onlooker);

				THEN("they see nothing special, which is what an empty description shows")
				{
					REQUIRE(TestWorld::Heard(onlooker, "You see nothing special about"));
				}
			}

			AND_WHEN("the player looks at themselves")
			{
				TestWorld::ClearOutput(player);
				show_char_to_char_1(player, player);

				THEN("they see nothing special either")
				{
					REQUIRE(TestWorld::Heard(player, "You see nothing special about"));
				}
			}

			AND_WHEN("a line is added afterwards")
			{
				do_description(player, (char *)"+ A short figure in green.");

				THEN("the new description is just that line")
				{
					REQUIRE(std::strcmp(player->description, "A short figure in green.\n\r") == 0);
				}
			}
		}
	}
}

// "who <word>" tries the word as a class, then as a race, then as a cabal. A
// word that is no race looks up as -1, and the test that was meant to keep the
// index within the player races let -1 through and one past the end as well,
// so "who xyzzy" set a flag in front of the array of race flags and "who avian"
// set one behind it. Both are single bytes of the stack. A plain build cannot
// see either, so on the old code these fail only under the address sanitizer.
// What they pin in every build is what the player is shown, which the repair
// leaves alone: an unknown word still reads as a race nobody is.

SCENARIO("who with a word that is not a player race", "[do_who]")
{
	GIVEN("a player, and nobody connected")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Curious", room);

		WHEN("they ask who is a race that does not exist")
		{
			do_who(player, (char *)"xyzzy");

			THEN("the list is empty, as it is for any race nobody online has")
			{
				REQUIRE(TestWorld::Heard(player, "Players found: 0"));
				REQUIRE_FALSE(TestWorld::Heard(player, "That's not a valid race or cabal."));
			}
		}

		WHEN("they ask who is a race only a mob can be")
		{
			const int avian = race_lookup("avian");

			REQUIRE(avian == MAX_PC_RACE);

			do_who(player, (char *)"avian");

			THEN("the list is empty")
			{
				REQUIRE(TestWorld::Heard(player, "Players found: 0"));
			}
		}
	}
}

// Nothing holds a description to the length of a buffer. "description +" adds a
// whole input line at a time, and an input line is as long as
// MAX_STRING_LENGTH, so two long lines make a description that no buffer of
// that size holds. Three things copied it into one anyway: taking the last line
// off again, formatting it, and an immortal's xlook.

namespace
{
	/// Runs a command on a line the command may write to, as interpret does.
	void Run(void (*command)(CHAR_DATA *, char *), CHAR_DATA *ch, std::string line)
	{
		command(ch, line.data());
	}

	/// Two lines of a description, each more than half a buffer long.
	const std::string FirstLongLine(2400, 'a');
	const std::string SecondLongLine(2400, 'b');
}

SCENARIO("the last line of a description can be taken off again", "[do_description]")
{
	GIVEN("a player")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Wordy", room);

		player->description = palloc_string("");

		WHEN("they add two short lines and take one off")
		{
			Run(do_description, player, "+ tall and thin");
			Run(do_description, player, "+ with a limp");

			REQUIRE(std::string(player->description) == "tall and thin\n\rwith a limp\n\r");

			Run(do_description, player, "-");

			THEN("the first line is what is left")
			{
				REQUIRE(std::string(player->description) == "tall and thin\n\r");
			}
		}

		WHEN("they take off the only line")
		{
			Run(do_description, player, "+ tall and thin");
			Run(do_description, player, "-");

			THEN("the description is empty, and still there to be read")
			{
				REQUIRE(player->description != nullptr);
				REQUIRE(std::string(player->description).empty());
			}
		}

		WHEN("the only line is an empty one, and they take it off")
		{
			// "description +" with nothing after it stores a bare line break.
			// Taking that off again counted an unsigned index down past zero
			// and went looking for the line before it in whatever memory
			// lies below the text.
			Run(do_description, player, "+");

			REQUIRE(std::string(player->description) == "\n\r");

			TestWorld::ClearOutput(player);
			Run(do_description, player, "-");

			THEN("the description is empty, as it is when any other only line is taken off")
			{
				REQUIRE(std::string(player->description).empty());
				REQUIRE(TestWorld::Heard(player, "Ok"));
			}
		}

		WHEN("they add two lines that together are longer than a buffer, and take one off")
		{
			Run(do_description, player, "+ " + FirstLongLine);
			Run(do_description, player, "+ " + SecondLongLine);

			REQUIRE(strlen(player->description) > MAX_STRING_LENGTH);

			Run(do_description, player, "-");

			THEN("the first line is what is left")
			{
				REQUIRE(std::string(player->description) == FirstLongLine + "\n\r");
			}
		}

		WHEN("they format a description that is longer than a buffer")
		{
			Run(do_description, player, "+ " + FirstLongLine);
			Run(do_description, player, "+ " + SecondLongLine);
			Run(do_description, player, "format");

			THEN("all of it is still there, broken into lines")
			{
				std::string formatted = player->description;

				REQUIRE(TestWorld::Heard(player, "Description formatted."));
				// One 'a' in each cut is lost to its hyphen, and the first is a capital.
				REQUIRE(std::count(formatted.begin(), formatted.end(), 'a') > 2300);
				REQUIRE(std::count(formatted.begin(), formatted.end(), 'b') > 2300);
				REQUIRE(formatted.find("-\n\r") != std::string::npos);
			}
		}
	}
}

SCENARIO("xlook shows an immortal a description of any length", "[do_xlook]")
{
	GIVEN("an immortal, and a player whose description is longer than a buffer")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto immortal = world.CreatePlayer("Warden", room);
		auto player = world.CreatePlayer("Wordy", room);

		immortal->level = MAX_LEVEL;
		immortal->description = palloc_string("");
		player->description = palloc_string("");
		room->area->name = palloc_string("Testing Grounds");

		Run(do_description, player, "+ " + FirstLongLine);
		Run(do_description, player, "+ " + SecondLongLine);

		WHEN("the immortal uses xlook on the player")
		{
			Run(do_xlook, immortal, "wordy");

			THEN("the whole description is shown, under its heading")
			{
				auto shown = "\n\rDescription: " + FirstLongLine + "\n\r" + SecondLongLine + "\n\r";

				REQUIRE(TestWorld::Heard(immortal, "Wordy is at 'The Testing Room'"));
				REQUIRE(TestWorld::Heard(immortal, shown.c_str()));
				REQUIRE(TestWorld::Heard(immortal, "Equipment:"));
			}
		}

		free_pstring(room->area->name);
		room->area->name = nullptr;
	}
}

// A role is written a line at a time into an entry in progress, and the entry
// and the role together are held to MAX_BUF less a thousand. The test for that
// ran after the entry and the new line had been copied into a buffer of
// MAX_BUF, and an entry just inside the limit with a full line added is longer
// than the buffer.

SCENARIO("a role entry in progress is refused when it is too long, before it is copied anywhere", "[do_role]")
{
	GIVEN("a player with nothing written yet")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Wordy", room);

		// A line as long as "role + " leaves room for.
		const std::string line(MAX_INPUT_LENGTH - 2 - strlen("role + "), 'a');

		WHEN("they add two short lines and take one off")
		{
			Run(do_role, player, "+ born in Cimar");
			Run(do_role, player, "+ raised by wolves");

			REQUIRE(std::string(player->pcdata->temp_role) == "born in Cimar\n\rraised by wolves\n\r");

			Run(do_role, player, "-");

			THEN("the first line is what is left")
			{
				REQUIRE(TestWorld::Heard(player, "Line deleted."));
				REQUIRE(std::string(player->pcdata->temp_role) == "born in Cimar\n\r");
			}
		}

		WHEN("they add an empty line and take it off")
		{
			Run(do_role, player, "+");

			REQUIRE(std::string(player->pcdata->temp_role) == " \n\r");

			TestWorld::ClearOutput(player);
			Run(do_role, player, "-");

			THEN("the entry is empty")
			{
				REQUIRE(TestWorld::Heard(player, "Line deleted."));
				REQUIRE(std::string(player->pcdata->temp_role).empty());
			}
		}

		WHEN("they add full lines until the entry passes the limit")
		{
			Run(do_role, player, "+ " + line);
			Run(do_role, player, "+ " + line);
			Run(do_role, player, "+ " + line);

			const size_t held = strlen(player->pcdata->temp_role);

			REQUIRE(held == 3 * (line.size() + 2));

			TestWorld::ClearOutput(player);
			Run(do_role, player, "+ " + line);

			THEN("the line that would pass it is refused, and the entry is as it was")
			{
				REQUIRE(TestWorld::Heard(player, "Sorry, your role is too long."));
				REQUIRE(strlen(player->pcdata->temp_role) == held);
			}
		}

		WHEN("the entry in progress is longer than a buffer, as formatting can leave it")
		{
			// Formatting puts two spaces after every sentence, so an entry of
			// short sentences comes out twice the length it went in.
			std::string sentences;

			while (sentences.size() < 4000)
				sentences += "a.";

			Run(do_role, player, "+ " + sentences);
			Run(do_role, player, "+ " + sentences);
			Run(do_role, player, "+ " + sentences);
			Run(do_role, player, "format");

			REQUIRE(TestWorld::Heard(player, "Your role in progress has been formatted."));
			REQUIRE(strlen(player->pcdata->temp_role) > MAX_BUF);

			const std::string entry = player->pcdata->temp_role;

			AND_WHEN("they add it to their role")
			{
				Run(do_role, player, "add");

				THEN("the role is the heading and the whole entry")
				{
					std::string role = player->pcdata->role;

					REQUIRE(role.rfind("Role entry added on ", 0) == 0);
					REQUIRE(role.find(" at level 50 (") != std::string::npos);
					REQUIRE(role.size() > entry.size());
					REQUIRE(role.compare(role.size() - entry.size() - 2, entry.size(), entry) == 0);
					REQUIRE(player->pcdata->temp_role == nullptr);
				}
			}

			AND_WHEN("they take its last line off")
			{
				TestWorld::ClearOutput(player);
				Run(do_role, player, "-");

				THEN("the entry is shorter by one line")
				{
					REQUIRE(TestWorld::Heard(player, "Line deleted."));
					REQUIRE(strlen(player->pcdata->temp_role) < entry.size());
					REQUIRE(entry.compare(0, strlen(player->pcdata->temp_role), player->pcdata->temp_role) == 0);
				}
			}
		}
	}
}
