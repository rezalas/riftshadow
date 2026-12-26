#include <string>

#include "catch.hpp"
#include "../code/act_comm.h"
#include "../code/merc.h"
#include "world_fixture.h"

// do_sing breaks a song into lines at each '/', and every break grows the text:
// a newline and enough spaces to line the next verse up under the first, which
// comes to the length of the singer's name plus ten bytes in the listeners'
// copy and a flat twelve in the singer's. It used to build both copies in fixed
// buffers, and only asked whether there were too many lines after the copying
// was finished. So the limit of nine lines protected nothing: a few hundred
// slashes ran off the end of the buffer before the question was put, and a full
// input line with only eight could do the same.
//
// The filler is 'a' throughout because the song goes through check_ooc first,
// and that scans for words such as "hp" and "play".

namespace
{
	/// do_sing takes a writable line, as every command does.
	void Sing(CHAR_DATA *ch, std::string song)
	{
		do_sing(ch, song.data());
	}
}

SCENARIO("a song is laid out the way it always was", "[do_sing]")
{
	GIVEN("a singer and a listener in a room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto singer = world.CreatePlayer("Bard", room);
		auto listener = world.CreatePlayer("Crowd", room);

		WHEN("the song has two verses")
		{
			Sing(singer, "la/la");

			THEN("the listener's second verse sits under the first, past the singer's name")
			{
				// "Bard sings '" is twelve characters wide: the name, plus eight.
				REQUIRE(TestWorld::Heard(listener, "Bard sings '"));
				REQUIRE(TestWorld::Heard(listener, "la\n\r            la'"));
			}

			THEN("the singer's second verse sits under \"You sing '\"")
			{
				REQUIRE(TestWorld::Heard(singer, "You sing '"));
				REQUIRE(TestWorld::Heard(singer, "la\n\r          la'"));
			}

			THEN("the singer waits two pulses a line")
			{
				REQUIRE(singer->wait == 4);
			}
		}

		WHEN("the song has nine verses")
		{
			Sing(singer, "a/a/a/a/a/a/a/a/a");

			THEN("it is sung")
			{
				REQUIRE(TestWorld::Heard(listener, "Bard sings '"));
				REQUIRE(singer->wait == 18);
			}
		}

		WHEN("the song has ten verses")
		{
			Sing(singer, "a/a/a/a/a/a/a/a/a/a");

			THEN("it is refused, and nobody hears it")
			{
				REQUIRE(TestWorld::Heard(singer, "You can't sing all that in one breath!"));
				REQUIRE_FALSE(TestWorld::Heard(listener, "sings"));
				REQUIRE(singer->wait == 0);
			}
		}
	}
}

SCENARIO("a song cannot outgrow the room it is built in", "[do_sing]")
{
	GIVEN("a singer and a listener in a room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto singer = world.CreatePlayer("Bard", room);
		auto listener = world.CreatePlayer("Crowd", room);

		WHEN("the song is four thousand line breaks and nothing else")
		{
			Sing(singer, std::string(4000, '/'));

			THEN("it is refused for its length, and nobody hears it")
			{
				REQUIRE(TestWorld::Heard(singer, "You can't sing all that in one breath!"));
				REQUIRE_FALSE(TestWorld::Heard(listener, "sings"));
				REQUIRE(singer->wait == 0);
			}
		}

		WHEN("the song fills the input line and has eight line breaks, which is allowed")
		{
			// The longest line the reader hands over. Its nine verses are within
			// the limit, and the breaks still add more than the line had spare.
			std::string song;

			for (int verse = 0; verse < 8; verse++)
				song += "a/";

			song.append(MAX_INPUT_LENGTH - 2 - song.size(), 'a');

			Sing(singer, song);

			THEN("it is sung, and act() cuts it to what one message holds")
			{
				REQUIRE(TestWorld::Heard(listener, "Bard sings '"));
				REQUIRE(TestWorld::Heard(singer, "You sing '"));
				REQUIRE(singer->wait == 18);
			}
		}
	}
}
