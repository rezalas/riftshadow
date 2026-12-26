#include <cstdio>
#include <string>

#include "catch.hpp"
#include "../code/db.h"
#include "../code/devextra.h"
#include "../code/tables.h"
#include "../code/merc.h"
#include "../code/save.h"
#include "scratch_root.h"
#include "world_fixture.h"

// A player's file is read at the name prompt, before any password. Two things
// about that read could end the game for everybody.
//
// A save that was cut short: depending on where it stops, the readers exit,
// wait for ever for a line break, or hand back nothing where a string was
// expected. save_char_obj writes "#END" and a line break last, so a file
// without them near its end was not finished, and such a file is now told
// apart from no file at all and is not read. The loader matches the marker in
// any case and ignores what follows it, so the test for a whole file does too.
//
// And a saved pet or follower whose prototype is gone. The loader made a
// stand-in from a second prototype without asking whether that one was there
// either, and making a mob from no prototype ends the game.

namespace
{
	const ScratchRoot scratchRoot;

	/// A temporary file holding the text given, positioned at its start.
	FILE *FileHolding(const std::string &text)
	{
		FILE *fp = tmpfile();

		fputs(text.c_str(), fp);
		rewind(fp);

		return fp;
	}
}

SCENARIO("a player file is whole, damaged or not there", "[player_file_state]")
{
	GIVEN("a player directory of the test's own")
	{
		REQUIRE(scratchRoot.InUse());

		THEN("a name with no file is missing")
		{
			REQUIRE(player_file_state("Nobody") == PlayerFileState::Missing);
		}

		THEN("a file that ends with the marker and a line break is whole")
		{
			REQUIRE(scratchRoot.Write("player/Whole.plr", "#PLAYER\nName Whole~\nEnd\n\n#END\n"));
			REQUIRE(player_file_state("Whole") == PlayerFileState::Whole);

			REQUIRE(scratchRoot.Write("player/Padded.plr", "#PLAYER\nName Padded~\nEnd\n\n#END\r\n\n  \n"));
			REQUIRE(player_file_state("Padded") == PlayerFileState::Whole);

			REQUIRE(scratchRoot.Write("player/Short.plr", "#END\n"));
			REQUIRE(player_file_state("Short") == PlayerFileState::Whole);
		}

		THEN("so is one a person has edited, in the ways the loader has always put up with")
		{
			// The loader matches the marker in any case...
			REQUIRE(scratchRoot.Write("player/Lower.plr", "#PLAYER\nName Lower~\nEnd\n\n#End\n"));
			REQUIRE(player_file_state("Lower") == PlayerFileState::Whole);

			// ...and stops reading at it, whatever comes after.
			REQUIRE(scratchRoot.Write("player/Noted.plr",
				"#PLAYER\nName Noted~\nEnd\n\n#END\nrestored from the 2004 backup, see the wiki\n"));
			REQUIRE(player_file_state("Noted") == PlayerFileState::Whole);

			REQUIRE(scratchRoot.Write("player/Blank.plr", "#PLAYER\nEnd\n\n#END\n" + std::string(500, '\n')));
			REQUIRE(player_file_state("Blank") == PlayerFileState::Whole);
		}

		THEN("the marker with nothing at all after it is not: the loader reads it as a word and cannot stop")
		{
			REQUIRE(scratchRoot.Write("player/Bare.plr", "#PLAYER\nEnd\n\n#END"));
			REQUIRE(player_file_state("Bare") == PlayerFileState::Damaged);
		}

		THEN("nor is the marker in the middle of a line of somebody's description")
		{
			REQUIRE(scratchRoot.Write("player/Quoted.plr", "#PLAYER\nDesc he wrote #END on the wall\n~\nLevl "));
			REQUIRE(player_file_state("Quoted") == PlayerFileState::Damaged);
		}

		THEN("the name is matched the way the game writes it, capital first")
		{
			REQUIRE(scratchRoot.Write("player/Mixed.plr", "#END\n"));
			REQUIRE(player_file_state("mixed") == PlayerFileState::Whole);
		}

		THEN("a file that stops anywhere short of the marker is damaged")
		{
			REQUIRE(scratchRoot.Write("player/Cut.plr", "#PLAYER\nName Cut~\nLevl "));
			REQUIRE(player_file_state("Cut") == PlayerFileState::Damaged);

			REQUIRE(scratchRoot.Write("player/Section.plr", "#PLAYER\nName Section~\nEnd\n\n#O\nVnum 1\nEnd\n"));
			REQUIRE(player_file_state("Section") == PlayerFileState::Damaged);

			REQUIRE(scratchRoot.Write("player/Empty.plr", ""));
			REQUIRE(player_file_state("Empty") == PlayerFileState::Damaged);

			REQUIRE(scratchRoot.Write("player/Almost.plr", "#PLAYER\nEnd\n\n#EN"));
			REQUIRE(player_file_state("Almost") == PlayerFileState::Damaged);
		}

		THEN("a long file is judged by its end alone")
		{
			REQUIRE(scratchRoot.Write("player/Long.plr", std::string(5000, 'x') + "\n#END\n"));
			REQUIRE(player_file_state("Long") == PlayerFileState::Whole);

			REQUIRE(scratchRoot.Write("player/Longcut.plr", "#END\n" + std::string(5000, 'x')));
			REQUIRE(player_file_state("Longcut") == PlayerFileState::Damaged);
		}
	}
}

SCENARIO("a saved follower whose prototype is gone", "[fread_charmie]")
{
	GIVEN("a player, and a follower record naming a mob that no longer exists")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Keeper", room);

		// vnum, room, name, short, long, then the nine numbers of the record.
		FILE *fp = FileHolding("64999 1 zombie~ a zombie~\nA zombie stands here.~\n10 100 100 2 0 3 4 5 6\n#END\n");

		WHEN("the record is read")
		{
			const size_t before = char_list.size();

			fread_charmie(player, fp);

			THEN("no follower is made, and the reader is left at the next section")
			{
				// A follower that is made goes on the list of everyone in the
				// game, so nothing new on it is nothing made.
				REQUIRE(char_list.size() == before);
				REQUIRE(fread_letter(fp) == '#');
				REQUIRE(std::string(fread_word(fp)) == "END");
			}
		}

		fclose(fp);
	}
}

SCENARIO("a saved pet whose prototype is gone", "[fread_pet]")
{
	GIVEN("a player, and a pet section naming a mob that no longer exists")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Keeper", room);

		FILE *fp = FileHolding(
			"Vnum 64999\nName fido~\nShD a small dog~\nLnD A small dog is here.~\n"
			"Levl 5\nHMV 10 10 10 10 10 10\nEnd\n\n#END\n");

		WHEN("the section is read")
		{
			fread_pet(player, fp);

			THEN("no pet is made, and the reader is left at the next section")
			{
				REQUIRE(Deref(player->pet) == nullptr);
				REQUIRE(fread_letter(fp) == '#');
				REQUIRE(std::string(fread_word(fp)) == "END");
			}
		}

		fclose(fp);
	}

	GIVEN("such a section whose description has a line that starts with End, and one that starts with a quote")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Keeper", room);

		FILE *fp = FileHolding(
			"Vnum 64999\nName fido~\n"
			"Desc A small dog.\nEnd of the line for this one.\n'Woof, it says, and never closes the quote.\n~\n"
			"Levl 5\nEnd\n\n#END\n");

		WHEN("the section is read")
		{
			fread_pet(player, fp);

			THEN("the description is read past as one string, and the reader is left at the next section")
			{
				REQUIRE(Deref(player->pet) == nullptr);
				REQUIRE(fread_letter(fp) == '#');
				REQUIRE(std::string(fread_word(fp)) == "END");
			}
		}

		fclose(fp);
	}

	GIVEN("a pet section that is empty")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Keeper", room);

		FILE *fp = FileHolding("End\n\n#END\n");

		WHEN("the section is read")
		{
			fread_pet(player, fp);

			THEN("its End is the end of it, and the reader is left at the next section")
			{
				REQUIRE(Deref(player->pet) == nullptr);
				REQUIRE(fread_letter(fp) == '#');
				REQUIRE(std::string(fread_word(fp)) == "END");
			}
		}

		fclose(fp);
	}

	GIVEN("a pet section with no number in it at all")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Keeper", room);

		FILE *fp = FileHolding("Name fido~\nLevl 5\nEnd\n\n#END\n");

		WHEN("the section is read")
		{
			fread_pet(player, fp);

			THEN("no pet is made, and the reader is left at the next section")
			{
				REQUIRE(Deref(player->pet) == nullptr);
				REQUIRE(fread_letter(fp) == '#');
			}
		}

		fclose(fp);
	}
}

// A player's colors are saved one to a line, "CScheme <event> <color>", and
// were read back by two calls in one assignment: the event on the left, the
// color on the right. The right side of an assignment is worked out first, so
// the two words went to each other's lookups, the event lookup answered that
// there is no event called "red", and each line wrote in front of the array.
// Nobody's colors came back, and it happened at every login.

SCENARIO("a player's saved colors are read back", "[fread_char][CScheme]")
{
	GIVEN("a player, and a player section that sets two colors")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Painter", room);

		const int speech = get_event_number((char *)"speech");
		const int tells = get_event_number((char *)"tells");
		const int song = get_event_number((char *)"song");

		REQUIRE(speech >= 0);
		REQUIRE(tells >= 0);
		REQUIRE(song >= 0);

		for (int event = 0; event < MAX_EVENTS; event++)
			player->pcdata->color_scheme[event] = color_event[event].default_color;

		// The field that stands in front of the array, to see that it is left
		// alone.
		char logon[] = "Sat Dec 26";

		player->pcdata->logon_time = logon;

		FILE *fp = FileHolding(
			"CScheme speech red\nCScheme tells white\nCScheme oldevent blue\nCScheme song nocolor\nEnd\n");

		WHEN("the section is read")
		{
			fread_char(player, fp);

			THEN("each event has the color saved for it")
			{
				REQUIRE(std::string(player->pcdata->color_scheme[speech]) == "red");
				REQUIRE(std::string(player->pcdata->color_scheme[tells]) == "white");
			}

			THEN("an event or a color the game does not have changes nothing")
			{
				REQUIRE(player->pcdata->color_scheme[song] == color_event[song].default_color);
				REQUIRE(player->pcdata->logon_time == logon);
			}
		}

		player->pcdata->logon_time = nullptr;
		fclose(fp);
	}
}
