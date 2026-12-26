#include <string>

#include "catch.hpp"
#include "../code/editor.h"
#include "../code/merc.h"
#include "../code/pstring.h"

// format_string is what "description format", "role format" and the string
// editor's .f run: it closes up the white space, capitalizes each sentence,
// puts two spaces after it, and then breaks the result into lines. It used to
// do both halves in buffers of MAX_STRING_LENGTH with nothing holding the text
// to that. A player's description can be several times as long, and the first
// half makes any text longer, so formatting one wrote past both buffers.
//
// The first scenario pins what the function does to texts that always fitted,
// oddities included. The old code gives the same answers in a plain build; the
// sanitizer build stops it sooner, at its first look past the end of the text
// it was given. The second scenario is the texts that did not fit.

namespace
{
	/// format_string takes ownership of the string it is given and hands back a
	/// new one, both from the game's string allocator.
	std::string Format(const std::string &text)
	{
		char *formatted = format_string(palloc_string(text.c_str()));
		std::string result = formatted;

		free_pstring(formatted);

		return result;
	}
}

SCENARIO("a text is formatted the way it always was", "[format_string]")
{
	GIVEN("texts that fit in one buffer")
	{
		THEN("sentences are capitalized and followed by two spaces")
		{
			REQUIRE(Format("the quick brown fox.  it jumps!\n\r") == "The quick brown fox.  It jumps!  \n\r");
			REQUIRE(Format("x") == "X\n\r");
			REQUIRE(Format("no terminator") == "No terminator\n\r");
		}

		THEN("line breaks and runs of spaces close up to one space")
		{
			REQUIRE(Format("one\n\rtwo\n\rthree\n\r") == "One two three \n\r");
			REQUIRE(Format("  leading spaces   and    runs of them.\n\r") ==
				" Leading spaces and runs of them.  \n\r");
			REQUIRE(Format("a first paragraph.\n\r   \n\ra second one.\n\r") ==
				"A first paragraph.  A second one.  \n\r");
		}

		THEN("a closing quote or bracket stays against the sentence it closes")
		{
			REQUIRE(Format("he said \"stop.\" and left? yes!\n\r") == "He said \"stop.\"  And left?  Yes!  \n\r");
			REQUIRE(Format("an aside (like this.) and more (or this).\n\r") ==
				"An aside (like this.)  And more (or this).  \n\r");
			REQUIRE(Format("is it? (yes.) it is! \"quoted?\" done") == "Is it?  (yes.)  It is!  \"quoted?\"  Done\n\r");
		}

		THEN("an ellipsis is left alone, and a full stop inside a word is not")
		{
			REQUIRE(Format("ellipsis... here. and a.b\n\r") == "Ellipsis... here.  And a.  B \n\r");
		}

		THEN("the first line breaks at 73 columns and the rest at 76")
		{
			std::string words;

			for (int i = 0; i < 40; i++)
				words += "word" + std::to_string(i) + " ";

			REQUIRE(Format(words) ==
				"Word0 word1 word2 word3 word4 word5 word6 word7 word8 word9 word10 word11\n\r"
				"word12 word13 word14 word15 word16 word17 word18 word19 word20 word21 word22\n\r"
				"word23 word24 word25 word26 word27 word28 word29 word30 word31 word32 word33\n\r"
				"word34 word35 word36 word37 word38 word39 \n\r");
		}

		THEN("a stretch with no space in it is cut at 75 with a hyphen, and loses a character at each cut")
		{
			REQUIRE(Format(std::string(200, 'x')) ==
				"X" + std::string(74, 'x') + "-\n\r" +
				std::string(75, 'x') + "-\n\r" +
				std::string(48, 'x') + "\n\r");
		}

		THEN("a short line is left whole in front of a stretch that has to be cut")
		{
			REQUIRE(Format("short start " + std::string(100, 'y') +
					" and then some more ordinary words to carry the text past another line of it.") ==
				"Short start\n\r" +
				std::string(75, 'y') + "-\n\r" +
				std::string(24, 'y') + " and then some more ordinary words to carry the text\n\r"
				"past another line of it.  \n\r");
		}
	}
}

SCENARIO("a text longer than one buffer is formatted, not written past the end of one", "[format_string]")
{
	GIVEN("six thousand characters of ordinary words")
	{
		std::string text;

		while (text.size() < 6000)
			text += "word ";

		WHEN("it is formatted")
		{
			auto formatted = Format(text);

			THEN("every word comes out, on lines no wider than 76 columns")
			{
				size_t words = 0, widest = 0, column = 0;

				for (size_t at = 0; at < formatted.size(); at++)
				{
					if (formatted.compare(at, 4, "word") == 0 || formatted.compare(at, 4, "Word") == 0)
						words++;

					if (formatted[at] == '\n')
						column = 0;
					else if (formatted[at] != '\r')
						widest = std::max(widest, ++column);
				}

				REQUIRE(words == text.size() / 5);
				REQUIRE(widest <= 76);
			}
		}
	}

	GIVEN("a text that fits in one buffer and is nothing but sentence ends")
	{
		// Four thousand characters going in. Each sentence end becomes three
		// characters, so what the first pass builds is three times one buffer.
		std::string text;

		while (text.size() < 4000)
			text += "a.";

		WHEN("it is formatted")
		{
			auto formatted = Format(text);

			THEN("every sentence comes out")
			{
				size_t stops = 0;

				for (char c : formatted)
				{
					if (c == '.')
						stops++;
				}

				REQUIRE(stops == text.size() / 2);
			}
		}
	}

}

// With nothing built yet, the old code looked for a line break two characters
// behind the start of its buffer.

SCENARIO("an empty text is formatted without reading behind it", "[format_string]")
{
	GIVEN("an empty text")
	{
		THEN("it comes out as an empty line")
		{
			REQUIRE(Format("") == "\n\r");
		}
	}
}
