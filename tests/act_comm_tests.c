#include <cstdlib>
#include <filesystem>
#include <cstdio>
#include <string>

#include "catch.hpp"
#include "../code/act_comm.h"
#include "../code/merc.h"
#include "../code/rift.h"
#include "../code/tables.h"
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

// An input line can be as long as MAX_STRING_LENGTH: MAX_INPUT_LENGTH is the
// same number, and the reader hands over all but two bytes of it. So a channel
// that copied what was said into a buffer of that size, with anything at all in
// front of it (a name, a room number, "You whisper '"), wrote past the end of
// the buffer by the length of what was in front. Every channel below did.
//
// The overruns were ten to forty bytes. Where the buffer was the last thing in
// its frame that was enough to end the server: a build with the stack protector
// on aborts with "stack smashing detected", which is what the old code does to
// most of these tests in an ordinary gcc build. Where something else stood
// behind the buffer (whisper, pmote) the write went unnoticed, and only the
// sanitizer build reports it. What the tests assert in every build is that the
// whole of what was said still arrives.

namespace
{
	/// The game finds its files from one root, read from RIFT_ROOT the first
	/// time anything asks for a path. pray appends to a log under that root, and
	/// the one in the source tree is a tracked file, so this binary is pointed
	/// at an empty directory of its own before anything asks. A test that is
	/// about to write through the root checks that the redirection took.
	class ScratchRoot
	{
	public:
		ScratchRoot()
		{
			// This runs before main, where an exception would end the binary
			// with no report from any test in it. So nothing here throws: a
			// failure leaves path empty, and the test that needs the directory
			// says so.
			std::error_code failed;
			auto temp = std::filesystem::temp_directory_path(failed);

			if (failed)
				return;

			auto pattern = (temp / "rift-act-comm-XXXXXX").string();

			if (mkdtemp(pattern.data()) == nullptr)
				return;

			std::filesystem::create_directory(std::filesystem::path(pattern) / "logs", failed);

			if (failed || setenv("RIFT_ROOT", pattern.c_str(), 1) != 0)
				return;

			path = pattern;
		}

		~ScratchRoot()
		{
			std::error_code ignored;

			if (!path.empty())
				std::filesystem::remove_all(path, ignored);
		}

		ScratchRoot(const ScratchRoot &) = delete;
		ScratchRoot &operator=(const ScratchRoot &) = delete;

		/// Everything pray has written to its log under the scratch root, or
		/// nothing if there is no log.
		std::string PrayerLog() const
		{
			std::string text;
			FILE *log = fopen((path + "/logs/prays.txt").c_str(), "r");

			if (log == nullptr)
				return text;

			char block[4096];

			for (size_t got = fread(block, 1, sizeof(block), log); got > 0; got = fread(block, 1, sizeof(block), log))
				text.append(block, got);

			fclose(log);

			return text;
		}

		std::string path;
	};

	const ScratchRoot scratchRoot;

	/// As much as a player can put after a command: the longest line the reader
	/// hands over, less the command and the space that follow it. Filled with
	/// 'a', which check_ooc has no opinion about.
	std::string RestOfFullLine(const char *command, const std::string &opening = "")
	{
		std::string text = opening;

		text.append(MAX_INPUT_LENGTH - 2 - strlen(command) - text.size(), 'a');

		return text;
	}

	/// Whether everything this character has been sent is one message that act()
	/// cut at its limit: MAX_STRING_LENGTH less the terminator, behind the line
	/// break a connection puts in front of the first thing it is sent.
	bool WasCutToOneMessage(CHAR_DATA *ch)
	{
		return strlen(TestWorld::Output(ch)) == MAX_STRING_LENGTH + 1;
	}

	/// An immortal who is listening: on the list of connections, which is how
	/// wiznet, pray and the cabal channel find their audience.
	CHAR_DATA *CreateImmortal(TestWorld &world, const char *name, ROOM_INDEX_DATA *room)
	{
		auto immortal = world.CreatePlayer(name, room);

		immortal->level = MAX_LEVEL;

		return immortal;
	}
}

SCENARIO("out of character words are reported to the immortals whatever the length of the line", "[check_ooc]")
{
	GIVEN("a mortal, and an immortal watching for out of character speech")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto speaker = world.CreatePlayer("Bard", room);
		auto watcher = CreateImmortal(world, "Warden", room);
		ListedConnection listed(Deref(watcher->desc));

		SET_BIT(watcher->wiznet, WIZ_ON);
		SET_BIT(watcher->wiznet, WIZ_OOC);

		WHEN("the mortal says something short with a watched word in it")
		{
			std::string said = "my hp is low";

			check_ooc(speaker, said.data(), "SAY");

			THEN("the watcher is shown who said it, on which channel, and all of it")
			{
				REQUIRE(TestWorld::Heard(watcher, "Bard is SAYING: my hp is low\n\r"));
			}
		}

		WHEN("the mortal says a full line with a watched word in it")
		{
			auto said = RestOfFullLine("say", "hp ");

			check_ooc(speaker, said.data(), "SAY");

			THEN("the watcher is shown the start of it, cut to one message")
			{
				REQUIRE(TestWorld::Heard(watcher, "Bard is SAYING: hp aaaa"));
				REQUIRE(WasCutToOneMessage(watcher));
			}
		}

		WHEN("the mortal says a full line with no watched word in it")
		{
			auto said = RestOfFullLine("say");

			check_ooc(speaker, said.data(), "SAY");

			THEN("nothing is reported")
			{
				REQUIRE(std::string(TestWorld::Output(watcher)).empty());
			}
		}
	}
}

SCENARIO("the cabal channel carries a full line", "[do_cb]")
{
	GIVEN("two members of one cabal, one of them listening from another room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto elsewhere = world.CreateRoom();
		auto speaker = world.CreatePlayer("Bard", room);
		auto member = world.CreatePlayer("Crowd", elsewhere);
		ListedConnection listed(Deref(member->desc));

		speaker->cabal = CABAL_BOUNTY;
		member->cabal = CABAL_BOUNTY;

		WHEN("a member says something short")
		{
			std::string said = "well met";

			do_cb(speaker, said.data());

			THEN("both see it under the cabal's name, and the speaker's")
			{
				auto line = std::string(cabal_table[CABAL_BOUNTY].who_name) + "Bard: well met\n\r";

				REQUIRE(TestWorld::Heard(speaker, line.c_str()));
				REQUIRE(TestWorld::Heard(member, line.c_str()));
			}
		}

		WHEN("a member says a full line")
		{
			auto said = RestOfFullLine("cb");
			auto copy = said;

			do_cb(speaker, copy.data());

			THEN("both are sent all of it")
			{
				auto line = "Bard: " + said + "\n\r";

				REQUIRE(TestWorld::Heard(speaker, line.c_str()));
				REQUIRE(TestWorld::Heard(member, line.c_str()));
			}
		}
	}
}

SCENARIO("a whisper can be a full line", "[do_whisper]")
{
	GIVEN("a whisperer and a listener in a room")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto whisperer = world.CreatePlayer("Bard", room);
		auto listener = world.CreatePlayer("Crowd", room);

		WHEN("the whisper is short")
		{
			std::string said = "over here";

			do_whisper(whisperer, said.data());

			THEN("both see it, quoted")
			{
				REQUIRE(TestWorld::Heard(whisperer, "You whisper 'over here'\n\r"));
				REQUIRE(TestWorld::Heard(listener, "Bard whispers 'over here'\n\r"));
			}
		}

		WHEN("the whisper fills the line")
		{
			auto said = RestOfFullLine("whisper");

			do_whisper(whisperer, said.data());

			THEN("both see the start of it, cut to one message")
			{
				REQUIRE(TestWorld::Heard(whisperer, "You whisper 'aaaa"));
				REQUIRE(TestWorld::Heard(listener, "Bard whispers 'aaaa"));
				REQUIRE(WasCutToOneMessage(whisperer));
				REQUIRE(WasCutToOneMessage(listener));
			}
		}
	}
}

SCENARIO("a prayer can be a full line", "[do_pray]")
{
	GIVEN("a mortal, an immortal who is listening, and a prayer log in a scratch directory")
	{
		// do_pray writes to the log before it tells anyone. If the root was not
		// redirected, stop here and leave the tracked log alone.
		REQUIRE_FALSE(scratchRoot.path.empty());
		REQUIRE(std::string(RIFT_ROOT_DIR) == scratchRoot.path);

		TestWorld world;
		auto room = world.CreateRoom();
		auto supplicant = world.CreatePlayer("Bard", room);
		auto god = CreateImmortal(world, "Warden", room);
		ListedConnection listed(Deref(god->desc));

		WHEN("the prayer is short")
		{
			std::string prayer = "send rain";

			do_pray(supplicant, prayer.data());

			THEN("the immortal is shown who prayed, where from, and all of it, and it is logged")
			{
				REQUIRE(TestWorld::Heard(supplicant, "You pray to the heavens!"));
				REQUIRE(TestWorld::Heard(god, "Bard [0] is PRAYing for: send rain\n\r"));
				REQUIRE(scratchRoot.PrayerLog().find(": Bard [0] is PRAYing for: send rain\n") != std::string::npos);
			}
		}

		WHEN("the prayer fills the line")
		{
			auto prayer = RestOfFullLine("pray");

			do_pray(supplicant, prayer.data());

			THEN("the immortal is sent all of it, and all of it is logged")
			{
				auto line = "Bard [0] is PRAYing for: " + prayer + "\n\r";

				REQUIRE(TestWorld::Heard(god, line.c_str()));
				REQUIRE(scratchRoot.PrayerLog().find(": Bard [0] is PRAYing for: " + prayer + "\n") != std::string::npos);
			}
		}
	}
}

SCENARIO("a tell to a player who has lost their link is kept, whatever its length", "[do_tell]")
{
	GIVEN("a teller, and a player whose connection is gone")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto teller = world.CreatePlayer("Bard", room);
		auto absent = world.CreatePlayer("Crowd", room);

		// do_tell looks for whom it is telling on the list of everyone in the
		// game, and do_reply takes the last person who told the teller anything.
		world.LinkToCharList(absent);
		absent->desc = {};
		// new_pcdata gives every player the buffer their missed tells wait in;
		// the fixture builds its pcdata bare. ~pc_data frees it.
		absent->pcdata->buffer = new BUFFER;
		teller->reply = absent->self;

		WHEN("the tell is short")
		{
			std::string line = "crowd are you there";

			do_tell(teller, line.data());

			THEN("the teller is told, and the message waits in the absent player's replay")
			{
				REQUIRE(TestWorld::Heard(teller, "seems to have lost consciousness"));
				REQUIRE(std::string(absent->pcdata->buffer->str()) == "Bard tells you 'are you there'\n\r");
			}
		}

		WHEN("the tell fills the line")
		{
			auto said = RestOfFullLine("tell crowd");
			auto line = "crowd " + said;

			do_tell(teller, line.data());

			THEN("all of it waits in the absent player's replay")
			{
				REQUIRE(std::string(absent->pcdata->buffer->str()) == "Bard tells you '" + said + "'\n\r");
			}
		}

		WHEN("a reply fills the line")
		{
			auto said = RestOfFullLine("reply");
			auto line = said;

			do_reply(teller, line.data());

			THEN("all of it waits in the absent player's replay")
			{
				REQUIRE(std::string(absent->pcdata->buffer->str()) == "Bard tells you '" + said + "'\n\r");
			}
		}
	}
}

// The tells that waited are shown through the pager, which counts line breaks.
// Each tell is one line however long it is, so a handful of long ones is more
// than the pager's page buffer held.

SCENARIO("the tells a player missed are replayed, whatever their length", "[do_replay]")
{
	GIVEN("a player who lost their link, and was told five long things meanwhile")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto teller = world.CreatePlayer("Bard", room);
		auto absent = world.CreatePlayer("Crowd", room);
		auto connection = absent->desc;

		world.LinkToCharList(absent);
		absent->desc = {};
		absent->pcdata->buffer = new BUFFER;
		absent->lines = 20;

		const std::string said(4000, 'a');

		for (int tell = 0; tell < 5; tell++)
		{
			auto line = "crowd " + said;

			do_tell(teller, line.data());
		}

		WHEN("they come back and replay them")
		{
			absent->desc = connection;

			std::string nothing;

			do_replay(absent, nothing.data());

			THEN("all five are shown, and the replay is emptied")
			{
				std::string shown = TestWorld::Output(absent);
				auto one = "Bard tells you '" + said + "'\n\r";
				size_t count = 0;

				for (size_t at = shown.find(one); at != std::string::npos; at = shown.find(one, at + one.size()))
					count++;

				REQUIRE(count == 5);
				// Emptied means either: do_replay itself asks both questions.
				const char *left = absent->pcdata->buffer->str();

				REQUIRE((left == nullptr || left[0] == '\0'));
			}
		}
	}
}

SCENARIO("an order can be nearly a full line", "[do_order]")
{
	GIVEN("a player with a charmed follower")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto master = world.CreatePlayer("Bard", room);
		auto follower = world.CreatePlayer("Crowd", room);

		SET_BIT(follower->affected_by, AFF_CHARM);
		follower->master = master->self;

		WHEN("the order is short")
		{
			std::string line = "crowd drop sword";

			do_order(master, line.data());

			THEN("the follower is told what was ordered, and tries to do it")
			{
				REQUIRE(TestWorld::Heard(follower, "Bard orders you to 'drop sword'.\n\r"));
				REQUIRE(TestWorld::Heard(follower, "You do not have that item."));
				REQUIRE(TestWorld::Heard(master, "Ok.\n\r"));
			}
		}

		WHEN("the order fills the line")
		{
			auto line = "all " + RestOfFullLine("order all", "drop ");

			do_order(master, line.data());

			THEN("the follower is told the start of it, and tries to do it")
			{
				REQUIRE(TestWorld::Heard(follower, "Bard orders you to 'drop aaaa"));
				REQUIRE(TestWorld::Heard(follower, "You do not have that item."));
				REQUIRE(TestWorld::Heard(master, "Ok.\n\r"));
			}
		}
	}
}

// pmote shows each viewer the emote with their own name turned into "you". A
// name can be two letters long, so the viewer's copy can be half as long again
// as the line it is made from, and it was built in a buffer the size of the
// line.

SCENARIO("pmote turns a viewer's name into \"you\"", "[do_pmote]")
{
	GIVEN("an actor and a viewer with a two letter name")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto actor = world.CreatePlayer("Bard", room);
		auto viewer = world.CreatePlayer("Al", room);
		auto bystander = world.CreatePlayer("Crowd", room);

		WHEN("the emote names the viewer once")
		{
			std::string emote = "waves at Al cheerfully";

			do_pmote(actor, emote.data());

			THEN("the viewer reads \"you\", and everyone else reads the name")
			{
				REQUIRE(TestWorld::Heard(viewer, "Bard waves at you cheerfully\n\r"));
				REQUIRE(TestWorld::Heard(bystander, "Bard waves at Al cheerfully\n\r"));
				REQUIRE(TestWorld::Heard(actor, "Bard waves at Al cheerfully\n\r"));
			}
		}

		WHEN("the emote is a full line of the viewer's name and nothing else")
		{
			std::string emote = "nods ";

			while (emote.size() + 2 <= MAX_INPUT_LENGTH - 2 - strlen("pmote "))
				emote += "Al";

			do_pmote(actor, emote.data());

			THEN("the viewer's copy is cut to one message, and the bystander's is as it was written")
			{
				REQUIRE(TestWorld::Heard(viewer, "Bard nods youyouyou"));
				REQUIRE(WasCutToOneMessage(viewer));
				REQUIRE(TestWorld::Heard(bystander, "Bard nods AlAlAl"));
			}
		}
	}
}
