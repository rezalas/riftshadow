#include <cstring>
#include <memory>
#include <string>
#include <fcntl.h>
#include <unistd.h>

#include "catch.hpp"
#include "../code/comm.h"
#include "../code/merc.h"
#include "../code/recycle.h"
#include "world_fixture.h"

// process_output draws the prompt, and drawing the prompt used to be able to
// destroy the character it is drawn for: every write goes through
// write_to_buffer, and a buffer that passed 32000 bytes closed the socket and
// freed whoever was on the other end. The re-reads in that function exist for
// that reason. An overflow only marks the connection now (see below), but a
// character can still be freed by other means while its connection is open.
// These cover what happens when one of them comes back empty.
//
// A fixture connection carries no socket, and the flush at the end of
// process_output fails without one, so these tests hand it a writable file
// descriptor. That is what makes the return value mean "the prompt was drawn"
// rather than "there was nowhere to send it".

namespace
{
	/// A writable descriptor that discards, so write_to_descriptor succeeds and
	/// the return value of process_output reports the prompt rather than the socket.
	class NullSink
	{
	public:
		NullSink() : fd(open("/dev/null", O_WRONLY)) {}
		~NullSink() { if (fd >= 0) close(fd); }

		NullSink(const NullSink &) = delete;
		NullSink &operator=(const NullSink &) = delete;

		int fd;
	};
}

SCENARIO("the prompt is not drawn for a character that is already gone", "[process_output]")
{
	GIVEN("a playing connection whose character has been freed")
	{
		TestWorld world;
		NullSink sink;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Ghost", room);
		auto connection = Deref(player->desc);

		REQUIRE(sink.fd >= 0);
		REQUIRE(connection != nullptr);
		REQUIRE(Deref(connection->character) == player);

		connection->descriptor = sink.fd;

		WHEN("the character is freed while the connection is still open")
		{
			free_char(player);

			REQUIRE(Deref(connection->character) == nullptr);

			THEN("process_output reports failure rather than reading through the dead handle")
			{
				// Without the guard this dereferences a retired handle and the
				// process dies here. The return value is the visible half, and
				// not crashing is the half under test.
				REQUIRE(process_output(connection, true) == false);
			}

			THEN("nothing is written to the connection on the way out")
			{
				connection->outtop = 0;

				process_output(connection, true);

				// Every prompt write happens after the resolve, so bailing at
				// the resolve leaves the output buffer untouched.
				REQUIRE(connection->outtop == 0);
			}
		}

		connection->descriptor = -1;
	}
}

SCENARIO("a connection with a live character still reaches the prompt", "[process_output]")
{
	GIVEN("a playing connection whose character is alive")
	{
		TestWorld world;
		NullSink sink;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Solid", room);
		auto connection = Deref(player->desc);

		REQUIRE(sink.fd >= 0);
		REQUIRE(connection != nullptr);

		connection->descriptor = sink.fd;

		WHEN("output is processed with the prompt asked for")
		{
			connection->outtop = 0;

			bool drawn = process_output(connection, true);

			THEN("the prompt is drawn and the write succeeds")
			{
				// The reason the test above means anything: the guard has to
				// stop the dead case without also stopping the live one. Same
				// call, same connection, opposite answer.
				REQUIRE(drawn == true);
			}
		}

		connection->descriptor = -1;
	}
}

// An output buffer that passes its ceiling used to close the connection on the
// spot, inside write_to_buffer, which made every output call a call that could
// destroy the connection being written to and free the character on the end of
// it. The overflow now only marks the connection. It takes no more output, and
// ClosePendingConnections closes it at the end of the pulse, at a point where
// nothing is holding a pointer to it.

namespace
{
	/// Fills the output buffer to its ceiling, so the next write of any length
	/// overflows it. The buffer really is that size.
	void FillOutputToCeiling(DESCRIPTOR_DATA *d)
	{
		delete[] d->outbuf;

		d->outsize = 32000;
		d->outbuf = new char[d->outsize];
		d->outtop = d->outsize - 1;
		memset(d->outbuf, 'x', d->outtop);
	}
}

SCENARIO("an output buffer that overflows marks its connection instead of closing it", "[write_to_buffer]")
{
	GIVEN("a listed playing connection whose buffer is at its ceiling")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Chatty", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		auto connection = d->self;
		ListedConnection listed(d);

		FillOutputToCeiling(d);

		WHEN("one more line is written to it")
		{
			write_to_buffer(d, "One line too many.\n\r", 0);

			THEN("the connection is still there, marked to close, with its buffer emptied")
			{
				REQUIRE(Deref(connection) == d);
				REQUIRE(d->closePending);
				REQUIRE(d->outtop == 0);
				REQUIRE(Deref(player->desc) == d);
			}

			AND_WHEN("more is written to it afterwards")
			{
				write_to_buffer(d, "Nobody will read this.\n\r", 0);

				THEN("the output is dropped rather than buffered")
				{
					REQUIRE(d->outtop == 0);
				}
			}

			AND_WHEN("the end of the pulse closes pending connections")
			{
				ClosePendingConnections();

				THEN("the connection is closed")
				{
					REQUIRE(Deref(connection) == nullptr);
					REQUIRE(Deref(player->desc) == nullptr);
				}
			}
		}
	}

	GIVEN("a listed connection that has not overflowed")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Quiet", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		auto connection = d->self;
		ListedConnection listed(d);

		WHEN("the end of the pulse closes pending connections")
		{
			ClosePendingConnections();

			THEN("it is left open")
			{
				REQUIRE(Deref(connection) == d);
			}
		}
	}
}

SCENARIO("closing a pending connection can overflow another, and both close in the same sweep", "[write_to_buffer]")
{
	GIVEN("two playing characters in one room, both buffers full, the second already overflowed")
	{
		// Closing a playing connection tells the room the character lost their
		// link. That can overflow a neighbor's buffer and mark it too. The
		// neighbor is listed ahead of the one being closed, so a single walk
		// has already passed it by the time it is marked.
		TestWorld world;
		auto room = world.CreateRoom();
		auto neighbor = world.CreatePlayer("Neighbor", room);
		auto overflowed = world.CreatePlayer("Overflowed", room);
		DESCRIPTOR_DATA *nd = Deref(neighbor->desc);
		DESCRIPTOR_DATA *od = Deref(overflowed->desc);
		auto neighborConnection = nd->self;
		auto overflowedConnection = od->self;
		ListedConnection neighborListed(nd);
		ListedConnection overflowedListed(od);

		FillOutputToCeiling(nd);
		od->closePending = true;

		WHEN("the end of the pulse closes pending connections")
		{
			ClosePendingConnections();

			THEN("both are closed, not just the one that was marked when it started")
			{
				REQUIRE(Deref(overflowedConnection) == nullptr);
				REQUIRE(Deref(neighborConnection) == nullptr);
			}
		}
	}
}

SCENARIO("check_playing answers a connection whose buffer overflows on the reply", "[check_playing]")
{
	GIVEN("a character already playing, and a second connection logging in as them with a full buffer")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Twice", room);
		DESCRIPTOR_DATA *playing = Deref(player->desc);
		ListedConnection playingListed(playing);

		DESCRIPTOR_DATA *d = new_descriptor();
		auto connection = d->self;

		d->descriptor = -1;
		d->connected = CON_GET_OLD_PASSWORD;
		d->outsize = 2000;
		d->outbuf = new char[d->outsize];
		FillOutputToCeiling(d);

		ListedConnection listed(d, false);

		WHEN("check_playing finds the match and writes its question")
		{
			bool found = check_playing(d, (char *)"Twice");

			THEN("it reports the match, and the connection is waiting to close rather than gone")
			{
				REQUIRE(found);
				REQUIRE(Deref(connection) == d);
				REQUIRE(d->closePending);
			}
		}
	}
}

// The stat allocation prompt is reached before a character has been saved, so
// nothing about the connection is trusted yet, and it splits its line with
// one_argument, which copies a word of any length into whatever it is handed.
// The words used to land in 200-byte buffers while read_from_buffer accepts a
// line of MAX_INPUT_LENGTH - 2 characters, so one long token wrote thousands
// of bytes over nanny's frame from a connection that had never logged in.
//
// Both tests hand nanny the longest line the reader can produce, through
// d->incomm, which is how the game loop calls it. Returning at all is the half
// under test. The assertions are the visible half: the prompt answers the way
// it answers any other nonsense and the character is left as it was.

namespace
{
	/// A fixture player parked at the stat allocation prompt, the way
	/// CON_CHOOSE_WEAPON leaves a new character: every stat at 12 and points to
	/// spend. The race is set because the prompt reads the race's stat ceilings.
	DESCRIPTOR_DATA *ParkAtStatAllocation(CHAR_DATA *player)
	{
		DESCRIPTOR_DATA *connection = Deref(player->desc);

		if (connection == nullptr)
			return nullptr;

		player->race = race_lookup("human");

		for (int stat = STAT_STR; stat < MAX_STATS; stat++)
			player->perm_stat[stat] = 12;

		player->train = 5;
		connection->connected = CON_ALLOCATE_STATS;
		connection->outtop = 0;

		return connection;
	}

	/// Puts a line where the reader would have put it and runs the login state
	/// machine over it. The line has to fit, terminator included, which is the
	/// reader's own limit.
	void SendLineToNanny(DESCRIPTOR_DATA *connection, const std::string &line)
	{
		REQUIRE(line.size() <= MAX_INPUT_LENGTH - 2);

		std::memcpy(connection->incomm, line.c_str(), line.size() + 1);
		nanny(connection, connection->incomm);
	}
}

SCENARIO("the stat allocation prompt takes a word as long as the input line", "[nanny]")
{
	GIVEN("a new character at the stat allocation prompt")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Newcomer", room);
		auto connection = ParkAtStatAllocation(player);

		REQUIRE(connection != nullptr);
		REQUIRE(player->race > 0);

		WHEN("the stat name is a single token that fills the line")
		{
			SendLineToNanny(connection, std::string(MAX_INPUT_LENGTH - 2, 'x'));

			THEN("it is refused like any other unknown stat, and nothing is spent")
			{
				REQUIRE(TestWorld::Heard(player, "That's not a valid choice."));
				REQUIRE(connection->connected == CON_ALLOCATE_STATS);
				REQUIRE(player->train == 5);

				for (int stat = STAT_STR; stat < MAX_STATS; stat++)
					REQUIRE(player->perm_stat[stat] == 12);
			}
		}

		WHEN("the stat name is real and the amount is a token that fills the rest of the line")
		{
			std::string line = "str ";
			line.append(MAX_INPUT_LENGTH - 2 - line.size(), 'x');

			SendLineToNanny(connection, line);

			THEN("the amount reads as zero, so the stats are shown again unchanged")
			{
				// atoi of a word with no digits is 0, and adding 0 passes every
				// check below it, so this path ends in show_allocate.
				REQUIRE(TestWorld::Heard(player, "You have 5 points to allocate."));
				REQUIRE(connection->connected == CON_ALLOCATE_STATS);
				REQUIRE(player->train == 5);
				REQUIRE(player->perm_stat[STAT_STR] == 12);
			}
		}
	}
}

// The %e prompt code lists the exits a character can see. It used to finish by
// appending "none" for a room with no visible exit, and it appended it to the
// prompt buffer with strcat while that buffer was still being filled through a
// pointer and had no terminator, so the word went wherever the first zero byte
// on the stack happened to be, inside the buffer or past it. Inside, the rest
// of the prompt was written over it, so it was never shown.
//
// These pin what a player sees, which removing that write does not change.
// They cannot see the write itself: where it lands depends on what the stack
// held, and the address sanitizer hands the function a clean frame. Planting
// the old line back leaves them passing in every build.

SCENARIO("the exits a prompt shows", "[bust_a_prompt]")
{
	GIVEN("a player whose prompt lists the exits")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto beyond = world.CreateRoom("Beyond");
		auto player = world.CreatePlayer("Wayfinder", room);

		free_pstring(player->prompt);
		player->prompt = palloc_string("<%e> ");

		WHEN("the room has an exit")
		{
			world.LinkRooms(room, beyond, 0);
			TestWorld::ClearOutput(player);

			bust_a_prompt(player);

			THEN("its letter is in the prompt")
			{
				REQUIRE(TestWorld::Heard(player, "<N> "));
			}
		}

		WHEN("the room has no exit")
		{
			TestWorld::ClearOutput(player);

			bust_a_prompt(player);

			THEN("the list is empty, as it always has been")
			{
				REQUIRE(TestWorld::Heard(player, "<> "));
			}
		}
	}
}

// act() and colorconv() both scan a text for a marker followed by a letter:
// '$' and a code in act, '{' and a color in colorconv. Each stepped over the
// letter without asking whether there was one. A text that ends in the marker
// has only its terminator after it, so the scan stepped over that and carried
// on reading whatever came next in memory until it happened on a zero.
//
// The texts here are held in allocations of exactly their own size, so that
// one byte past the terminator is memory the address sanitizer knows nothing
// may read. In a plain build what is read is whatever the heap holds there.

namespace
{
	/// A copy of the text in a block of exactly its size.
	std::unique_ptr<char[]> ExactCopy(const char *text)
	{
		auto copy = std::make_unique<char[]>(std::strlen(text) + 1);

		std::strcpy(copy.get(), text);
		return copy;
	}
}

SCENARIO("a message that ends in a dollar sign stops at its end", "[act]")
{
	GIVEN("a player")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto player = world.CreatePlayer("Reader", room);

		WHEN("a message ending in '$' is shown to them")
		{
			auto format = ExactCopy("The sign reads $");

			TestWorld::ClearOutput(player);
			act(format.get(), player, nullptr, nullptr, TO_CHAR);

			THEN("the dangling code is marked as a bad one, and nothing follows it")
			{
				REQUIRE(std::string(TestWorld::Output(player)) == "\n\rThe sign reads  <@@@> \n\r");
			}
		}
	}
}

SCENARIO("a text that ends in a color marker stops at its end", "[colorconv]")
{
	GIVEN("a player without color, and one with")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto plain = world.CreatePlayer("Plain", room);
		auto colorful = world.CreatePlayer("Colorful", room);

		SET_BIT(colorful->act, PLR_COLOR);

		auto text = ExactCopy("red{");
		char converted[MAX_STRING_LENGTH];

		WHEN("it is converted for the player without color")
		{
			converted[0] = '\0';
			colorconv(converted, text.get(), plain);

			THEN("the marker is dropped and the text ends there")
			{
				REQUIRE(std::string(converted) == "red");
			}
		}

		WHEN("it is converted for the player with color")
		{
			converted[0] = '\0';
			colorconv(converted, text.get(), colorful);

			THEN("the marker is dropped and the text ends there")
			{
				REQUIRE(std::string(converted) == "red");
			}
		}
	}
}

// The pager shows a long text a page at a time, and a page is so many line
// breaks, not so many bytes. show_string put each page together in a buffer of
// four times MAX_STRING_LENGTH and never asked how full it was, so a text with
// long lines in it wrote past the end: the tells kept for a player who lost
// their link are a whole input line each, and "replay" pages them.

SCENARIO("the pager shows a text a page at a time", "[show_string]")
{
	GIVEN("a player whose pages are two lines long")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto reader = world.CreatePlayer("Reader", room);
		auto connection = Deref(reader->desc);

		reader->lines = 2;

		WHEN("they are paged four short lines")
		{
			page_to_char("one\n\rtwo\n\rthree\n\rfour\n\r", reader);

			THEN("each page ends where it always did, half way through a line break")
			{
				REQUIRE(std::string(TestWorld::Output(reader)) == "\n\rone\n\rtwo\n");
				REQUIRE(connection->showstr_point != nullptr);

				TestWorld::ClearOutput(reader);
				show_string(connection, (char *)"");

				REQUIRE(std::string(TestWorld::Output(reader)) == "\n\r\rthree\n\r");
				REQUIRE(connection->showstr_point != nullptr);

				TestWorld::ClearOutput(reader);
				show_string(connection, (char *)"");

				REQUIRE(std::string(TestWorld::Output(reader)) == "\n\rfour\n\r");
				REQUIRE(connection->showstr_point == nullptr);
				REQUIRE(connection->showstr_head == nullptr);
			}
		}

		WHEN("they answer the pager with a word")
		{
			page_to_char("one\n\rtwo\n\rthree\n\rfour\n\r", reader);
			TestWorld::ClearOutput(reader);
			show_string(connection, (char *)"quit");

			THEN("the rest of the text is dropped")
			{
				REQUIRE(std::string(TestWorld::Output(reader)).empty());
				REQUIRE(connection->showstr_point == nullptr);
				REQUIRE(connection->showstr_head == nullptr);
			}
		}

		WHEN("they are paged one line that is longer than the pager's old buffer")
		{
			const std::string line(4 * MAX_STRING_LENGTH + 1000, 'a');
			const std::string text = line + "\n\r";

			page_to_char(text.c_str(), reader);

			THEN("the whole line is on the page")
			{
				REQUIRE(TestWorld::Heard(reader, text.c_str()));
				REQUIRE(connection->showstr_point == nullptr);
			}
		}
	}
}

// read_from_buffer takes one line out of what a connection has sent and makes
// it the next command. The line it hands over is held to MAX_INPUT_LINE
// characters, which is shorter than the buffer it is put in: see comm.h for
// why. Until that limit there was only the size of the buffer, and that is the
// same size as the buffer most commands format their output in.

namespace
{
	/// A connection with a pipe for a socket, so that what read_from_buffer
	/// writes straight to the socket can be read back.
	class PipedConnection
	{
	public:
		PipedConnection()
		{
			int ends[2] = {-1, -1};

			if (pipe(ends) == 0)
			{
				readEnd = ends[0];
				writeEnd = ends[1];
				fcntl(readEnd, F_SETFL, O_NONBLOCK);
			}

			connection = std::make_unique<descriptor_data>();
			connection->descriptor = writeEnd;
		}

		~PipedConnection()
		{
			if (readEnd >= 0)
				close(readEnd);

			if (writeEnd >= 0)
				close(writeEnd);
		}

		PipedConnection(const PipedConnection &) = delete;
		PipedConnection &operator=(const PipedConnection &) = delete;

		/// Puts text in the input buffer, as read_from_descriptor would.
		void Receive(const std::string &text)
		{
			REQUIRE(text.size() < sizeof(connection->inbuf));
			strcpy(connection->inbuf, text.c_str());
		}

		/// Everything written to the socket since the last call.
		std::string SentToSocket()
		{
			std::string sent;
			char block[256];

			for (ssize_t got = read(readEnd, block, sizeof(block)); got > 0; got = read(readEnd, block, sizeof(block)))
				sent.append(block, got);

			return sent;
		}

		std::unique_ptr<descriptor_data> connection;
		int readEnd = -1;
		int writeEnd = -1;
	};
}

SCENARIO("a line of input is held to the longest line the game accepts", "[read_from_buffer]")
{
	GIVEN("a connection")
	{
		PipedConnection piped;
		DESCRIPTOR_DATA *d = piped.connection.get();

		REQUIRE(piped.writeEnd >= 0);

		WHEN("it sends a short line, and another after it")
		{
			piped.Receive("look north\n\rsay hello\n\r");
			read_from_buffer(d);

			THEN("the first line is the command, and the second waits")
			{
				REQUIRE(std::string(d->incomm) == "look north");
				REQUIRE(std::string(d->inbuf) == "say hello\n\r");
				REQUIRE(piped.SentToSocket().empty());
			}
		}

		WHEN("it sends a line of exactly the longest length")
		{
			const std::string line(MAX_INPUT_LINE, 'a');

			piped.Receive(line + "\n\r");
			read_from_buffer(d);

			THEN("all of it is the command, and nothing is said")
			{
				REQUIRE(std::string(d->incomm) == line);
				REQUIRE(piped.SentToSocket().empty());
			}
		}

		WHEN("it sends a line one character longer than that")
		{
			const std::string line(MAX_INPUT_LINE + 1, 'a');

			piped.Receive(line + "\n\r");
			read_from_buffer(d);

			THEN("the command is the front of it, and the sender is told")
			{
				REQUIRE(std::string(d->incomm) == line.substr(0, MAX_INPUT_LINE));
				REQUIRE(piped.SentToSocket() == "Line too long.\n\r");
			}
		}

		WHEN("it sends a line as long as the buffer a line is held in")
		{
			// What the reader accepted before it had a limit of its own.
			const std::string line(MAX_INPUT_LENGTH - 2, 'a');

			piped.Receive(line + "\n\r");
			read_from_buffer(d);

			THEN("the command is cut to the longest line, which leaves room in front of it in any buffer")
			{
				REQUIRE(strlen(d->incomm) == MAX_INPUT_LINE);
				REQUIRE(strlen(d->incomm) + 512 == MAX_STRING_LENGTH);
				REQUIRE(piped.SentToSocket() == "Line too long.\n\r");
			}
		}
	}
}
