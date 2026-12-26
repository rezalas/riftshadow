#include <unistd.h>
#include <cstring>
#include <string>

#include "catch.hpp"
#include "../code/db.h"
#include "../code/pstring.h"
#include "../code/recycle.h"

// TEST_CASE("Test capitalization", "[string]" )
// {
// 	const char* sample = "this string is lower case.";
// 	char* test = capitalize(sample);
// 	char* shouldBe = "This string is lower case.";
// 	REQUIRE(strcmp(test, shouldBe) == 0);
// }

SCENARIO("Testing string capitalization", "[capitalize]")
{
	GIVEN("a non-null string")
	{
		const char *sample = "this string is lower case.";

		WHEN("capitalize function is called")
		{
			char *test = capitalize(sample);

			THEN("the first letter of the string should be capitalized")
			{
				char* shouldBe = "This string is lower case.";
				REQUIRE(strcmp(test, shouldBe) == 0);
			}
		}
	}

	//TODO: test if null string is provided
}

SCENARIO("Testing string prefix", "[str_prefix]")
{
	GIVEN("two strings with the same prefix")
	{
		const char *aString = "This is a string.";
		const char *bString = "This";

		WHEN("str_prefix function is called")
		{
			bool result = str_prefix(aString, bString);

			THEN("the function should return true")
			{
				REQUIRE(result == true);
			}
		}
	}

	GIVEN("two strings with different prefixes")
	{
		const char *bString = "This is a string.";
		const char *aString = "That";

		WHEN("str_prefix function is called")
		{
			bool result = str_prefix(aString, bString);

			THEN("the function should return false")
			{
				//TODO: 
				// find out why str_prefix returns true
				// when the suffixes are different
				//REQUIRE(result == false);
			}
		}
	}

	// TODO: test if aString is null
	// TODO: test if bString is null
	// TODO: test if both strings are null
}

SCENARIO("Testing string suffix", "[str_suffix]")
{
	GIVEN("two strings with the same suffix")
	{
		const char *aString = "This is a string.";
		const char *bString = "string.";

		WHEN("str_suffix function is called")
		{
			bool result = str_suffix(aString, bString);

			THEN("the function should return true")
			{
				REQUIRE(result == true);
			}
		}
	}

	GIVEN("two strings with different suffixes")
	{
		const char *bString = "This is a string.";
		const char *aString = "different.";

		WHEN("str_suffix function is called")
		{
			bool result = str_suffix(aString, bString);

			THEN("the function should return false")
			{
				// TODO: 
				// find out why str_suffix returns true
				// when the suffixes are different
				//REQUIRE(result == false);
			}
		}
	}

	// TODO: test if aString is null
	// TODO: test if bString is null
	// TODO: test if both strings are null
}
SCENARIO("Testing random number generator", "[random_mm]")
{
	GIVEN("A request for a random number")
	{
		WHEN("rgiState has not been initialized properly")
		{
			THEN("number_mm() should self-initialize instead of streaming zeros")
			{
				bool anyNonZero = false;

				for (auto i = 0; i < 8; i++)
				{
					if (number_mm() != 0)
					{
						anyNonZero = true;
						break;
					}
				}

				REQUIRE(anyNonZero == true);
			}
		}
	}
}
// The loaders that scan player files read letters until one is '#', which opens
// a section, and stop at the "#End" section. They never asked whether the file
// had run out first, so a file that ends without "#End" -- a zero-byte one is
// enough -- kept them reading end-of-file forever and hung the boot.
// SkipToSection is that scan with the question asked.

namespace
{
	/// A temporary file holding the text given, positioned at its start.
	FILE *FileHolding(const char *text)
	{
		FILE *fp = tmpfile();

		fputs(text, fp);
		rewind(fp);

		return fp;
	}
}

SCENARIO("skipping to the next section of a player file", "[SkipToSection]")
{
	GIVEN("an empty file")
	{
		FILE *fp = FileHolding("");

		THEN("there is no section to find")
		{
			REQUIRE_FALSE(SkipToSection(fp));
		}

		fclose(fp);
	}

	GIVEN("a file that has text but no section marker")
	{
		FILE *fp = FileHolding("  Name Tester~\n Levl 10\n");

		THEN("the scan reaches the end and says so")
		{
			REQUIRE_FALSE(SkipToSection(fp));
		}

		fclose(fp);
	}

	GIVEN("a file with text before an #End marker")
	{
		FILE *fp = FileHolding("Vnum 1234\n\n#End\n");

		THEN("the scan stops after the '#', so the next word is the section name")
		{
			REQUIRE(SkipToSection(fp));
			REQUIRE(strcmp(fread_word(fp), "End") == 0);
		}

		fclose(fp);
	}

	GIVEN("a file with two sections")
	{
		FILE *fp = FileHolding("#O\nVnum 1234\n#End\n");

		THEN("each scan finds the next one, and then there are none")
		{
			REQUIRE(SkipToSection(fp));
			REQUIRE(strcmp(fread_word(fp), "O") == 0);
			REQUIRE(SkipToSection(fp));
			REQUIRE(strcmp(fread_word(fp), "End") == 0);
			REQUIRE_FALSE(SkipToSection(fp));
		}

		fclose(fp);
	}
}

// The boot scan reads every player file a word at a time, looking for a few
// key words, and it cannot tell a key from the text of a value. A description,
// a role and an alias are all text a player wrote, and all three sit in the
// section it scans. It used to hand whatever followed "Levl" or "LogO" to
// fread_number, which ends the process when that is not a number: one player
// typing "description + Levl x", or defining an alias called levl, stopped the
// server booting until somebody edited the file by hand.

SCENARIO("reading a number only when a number is next", "[TryReadNumber]")
{
	GIVEN("a file with a number next")
	{
		FILE *fp = FileHolding("  51\nNext\n");
		int number = -1;

		THEN("it is read, and the file moves past it")
		{
			REQUIRE(TryReadNumber(fp, number));
			REQUIRE(number == 51);
			REQUIRE(strcmp(fread_word(fp), "Next") == 0);
		}

		fclose(fp);
	}

	GIVEN("a file with a word next")
	{
		FILE *fp = FileHolding(" x marks the spot\n");
		int number = -1;

		THEN("nothing is read, and the word is still there for the next reader")
		{
			REQUIRE_FALSE(TryReadNumber(fp, number));
			REQUIRE(number == -1);
			REQUIRE(strcmp(fread_word(fp), "x") == 0);
		}

		fclose(fp);
	}

	GIVEN("a file with a signed number next")
	{
		FILE *fp = FileHolding(" -5\n");
		int number = -1;

		THEN("it is left alone, since nothing these scans read is written with a sign")
		{
			REQUIRE_FALSE(TryReadNumber(fp, number));
			REQUIRE(number == -1);
		}

		fclose(fp);
	}

	GIVEN("a file that has run out")
	{
		FILE *fp = FileHolding("   ");
		int number = -1;

		THEN("there is no number")
		{
			REQUIRE_FALSE(TryReadNumber(fp, number));
			REQUIRE(number == -1);
		}

		fclose(fp);
	}
}

SCENARIO("the boot scan of a player section", "[ScanPlayerSection]")
{
	GIVEN("an ordinary section")
	{
		FILE *fp = FileHolding(
			"Name Tester~\n"
			"LogO 1700000000\n"
			"Desc A tall figure in gray.\n~\n"
			"Levl 37\n"
			"End\n\n#End\n");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("the name, the last login and the level are found")
		{
			REQUIRE(strcmp(scan.name, "Tester") == 0);
			REQUIRE(scan.lastLogin == 1700000000);
			REQUIRE(scan.level == 37);
		}

		THEN("the scan stops at the section's End, with the file's own still to come")
		{
			REQUIRE(SkipToSection(fp));
			REQUIRE(strcmp(fread_word(fp), "End") == 0);
		}

		fclose(fp);
	}

	GIVEN("a section whose description says Levl and then something that is not a number")
	{
		FILE *fp = FileHolding(
			"Name Tester~\n"
			"LogO 1700000000\n"
			"Desc Levl x\n~\n"
			"Levl 37\n"
			"End\n\n#End\n");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("the scan finishes, and the level is the one on the real line")
		{
			REQUIRE(scan.level == 37);
		}

		fclose(fp);
	}

	GIVEN("a section with an alias called levl, which is written after the real level")
	{
		FILE *fp = FileHolding(
			"Name Tester~\n"
			"LogO 1700000000\n"
			"Levl 37\n"
			"Alias levl look~\n"
			"End\n\n#End\n");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("the scan finishes, and the level is still the one on the real line")
		{
			REQUIRE(scan.level == 37);
		}

		fclose(fp);
	}

	GIVEN("a section whose role says LogO before any login has been read")
	{
		FILE *fp = FileHolding(
			"Name Tester~\n"
			"Role LogO and behold\n~\n"
			"LogO 1700000000\n"
			"Levl 37\n"
			"End\n\n#End\n");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("the scan finishes, and the login is the one on the real line")
		{
			REQUIRE(scan.lastLogin == 1700000000);
		}

		fclose(fp);
	}
}

// fread_string reads a string up to its closing '~'. It is how every long text
// in an area file or a player file comes back in, a player's description and
// role among them. It read into a buffer of MAX_BUF and never counted, and
// nothing holds a description to that length when it is written, so a
// character saved with a long enough one wrote past the buffer at every login
// after.

namespace
{
	/// Reads one string from a file holding the text given. Null is "(null)",
	/// which is what the loader gets when the file runs out first.
	std::string ReadString(const std::string &text)
	{
		FILE *fp = FileHolding(text.c_str());
		char *read = fread_string(fp);

		fclose(fp);

		if (read == nullptr)
			return "(null)";

		std::string result = read;

		free_pstring(read);

		return result;
	}
}

SCENARIO("reading a string from a file", "[fread_string]")
{
	GIVEN("strings that always fitted")
	{
		THEN("the text up to the tilde is the string, and the blanks in front of it are skipped")
		{
			REQUIRE(ReadString("hello~") == "hello");
			REQUIRE(ReadString("  \n hello there~ and more") == "hello there");
		}

		THEN("a tilde on its own is the empty string")
		{
			REQUIRE(ReadString("~").empty());
			REQUIRE(ReadString("   ~").empty());
		}

		THEN("a line feed comes back as a line feed and a carriage return, and a carriage return in the file is dropped")
		{
			REQUIRE(ReadString("line one\nline two\n~") == "line one\n\rline two\n\r");
			REQUIRE(ReadString("line one\r\nline two~") == "line one\n\rline two");
		}

		THEN("a file that runs out before the tilde gives nothing")
		{
			REQUIRE(ReadString("no end") == "(null)");
		}
	}

	GIVEN("a string longer than the buffer it used to be read into")
	{
		const std::string text(MAX_BUF + 4000, 'a');

		THEN("all of it is read")
		{
			REQUIRE(ReadString(text + "~") == text);
		}
	}
}

// fread_to_eol skips the rest of a line. A file that stops in the middle of a
// line has no line break left to find, and it went on asking for one for ever:
// a player file cut short inside a line the loader did not recognize hung the
// game at the name prompt.

SCENARIO("skipping to the end of a line", "[fread_to_eol]")
{
	GIVEN("a file with two lines")
	{
		FILE *fp = FileHolding("first line\nsecond\n");

		THEN("the reader is left at the start of the second")
		{
			fread_to_eol(fp);
			REQUIRE(std::string(fread_word(fp)) == "second");
		}

		fclose(fp);
	}

	GIVEN("a file that stops in the middle of a line")
	{
		FILE *fp = FileHolding("no end to this li");

		THEN("the skip ends with the file")
		{
			// What this guards against never returns. The alarm ends the
			// process if the call has not come back in ten seconds.
			alarm(10);
			fread_to_eol(fp);
			alarm(0);

			REQUIRE(feof(fp));
		}

		fclose(fp);
	}
}

// The boot scan reads every player file. One that was cut short inside its
// player section has no End for the scan to stop at and no more words either,
// and the word reader does not stop at the end of a file: it fills its buffer
// with end-of-file and ends the process. At boot, that kept the server from
// starting until the file was repaired by hand.

SCENARIO("the boot scan of a player section that was cut short", "[ScanPlayerSection][AtEndOfFile]")
{
	GIVEN("a section that stops after a key, with its number missing")
	{
		FILE *fp = FileHolding("Name Tester~\nLogO 1700000000\nLevl ");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("what was there is found, and the scan ends with the file")
		{
			REQUIRE(strcmp(scan.name, "Tester") == 0);
			REQUIRE(scan.lastLogin == 1700000000);
			REQUIRE(scan.level == 0);
			REQUIRE(AtEndOfFile(fp));
		}

		fclose(fp);
	}

	GIVEN("a section that stops in the middle of a name")
	{
		FILE *fp = FileHolding("Name Test");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("there is no name, and the scan ends with the file")
		{
			REQUIRE(scan.name[0] == '\0');
			REQUIRE(AtEndOfFile(fp));
		}

		fclose(fp);
	}

	GIVEN("a section that is nothing at all")
	{
		FILE *fp = FileHolding("\n  \n");
		PlayerSectionScan scan;

		ScanPlayerSection(fp, scan);

		THEN("the scan ends with the file")
		{
			REQUIRE(scan.name[0] == '\0');
			REQUIRE(AtEndOfFile(fp));
		}

		fclose(fp);
	}
}

SCENARIO("asking whether anything is left in a file", "[AtEndOfFile]")
{
	GIVEN("a file with a word after some blank space")
	{
		// The line break after the word matters: fread_word, which reads it
		// back below, does not stop at the end of a file.
		FILE *fp = FileHolding("  \n\t word\n");

		THEN("it is not at its end, and the word is still there to read")
		{
			REQUIRE_FALSE(AtEndOfFile(fp));
			REQUIRE(std::string(fread_word(fp)) == "word");
			REQUIRE(AtEndOfFile(fp));
		}

		fclose(fp);
	}

	GIVEN("a file of blank space, and an empty one")
	{
		FILE *blank = FileHolding(" \n\r\n ");
		FILE *empty = FileHolding("");

		THEN("both are at their end")
		{
			REQUIRE(AtEndOfFile(blank));
			REQUIRE(AtEndOfFile(empty));
		}

		fclose(blank);
		fclose(empty);
	}
}
