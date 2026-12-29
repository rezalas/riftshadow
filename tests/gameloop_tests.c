#include <string>

#include "catch.hpp"
#include <cstring>
#include <memory>
#include "../code/comm.h"
#include "../code/db.h"
#include "../code/entity/descriptor_data.h"
#include "../code/entity/pc_data.h"
#include "../code/gameloop.h"
#include "../code/interp.h"
#include "../code/merc.h"
#include "../code/recycle.h"
#include "world_fixture.h"

// ProcessConnectionInput runs one command for one connection, and the command
// it runs can close that connection. close_socket erases the descriptor from
// descriptor_list, which destroys it, so nothing after the dispatch may touch
// the pointer it was handed.
//
// The scenarios below only check that the connection is gone afterwards. The
// use-after-free itself is a write into freed memory, which a plain build does
// not notice, so these tests catch a regression in the sanitizer build, where
// AddressSanitizer reports it. That build runs in CI.
//
// An overflowing output buffer no longer closes anything mid-command -- it
// marks the connection for ClosePendingConnections -- so the closes here are
// the direct ones: nanny's, and an immortal disconnecting their own connection,
// which reaches close_socket the way quit does without quit's player file.

/// Registers a room under a vnum for the life of a scenario, so get_room_index
/// finds it. The fixture's rooms are not in room_index_hash, and stop_idling
/// asks for limbo by number.
class RegisteredRoom
{
public:
	RegisteredRoom(ROOM_INDEX_DATA *room, int vnum)
		: room(room), slot(room_index_hash[vnum % MAX_KEY_HASH])
	{
		room->vnum = vnum;
		room->next = slot;
		slot = room;
	}

	~RegisteredRoom() { slot = room->next; }

	RegisteredRoom(const RegisteredRoom &) = delete;
	RegisteredRoom &operator=(const RegisteredRoom &) = delete;

private:
	ROOM_INDEX_DATA *room;
	ROOM_INDEX_DATA *&slot;
};

/// Fills the output buffer to its ceiling, so the next write of any length
/// overflows it and write_to_buffer marks the connection closePending. The
/// buffer really is that size, so nothing reading up to outtop strays out of it.
static void FillOutputToCeiling(DESCRIPTOR_DATA *d)
{
	delete[] d->outbuf;

	d->outsize = 32000;
	d->outbuf = new char[d->outsize];
	d->outtop = d->outsize - 1;
	memset(d->outbuf, 'x', d->outtop);
}

/// Makes the player an immortal who can use disconnect, and returns the line
/// that disconnects their own connection. A fixture connection's descriptor
/// number is -1, which disconnect accepts as a number.
static const char *SelfDisconnect(CHAR_DATA *player)
{
	player->level = MAX_LEVEL;
	return "disconn -1";
}

/// Hands the connection a line of input, as read_from_descriptor would.
static void TypeLine(DESCRIPTOR_DATA *d, const char *line)
{
	snprintf(d->inbuf, sizeof(d->inbuf), "%s\n", line);
}

SCENARIO("a command that closes its own connection", "[gameloop][lifetime]")
{
	GIVEN("a playing immortal")
	{
		TestWorld world;
		ROOM_INDEX_DATA *room = world.CreateRoom();
		CHAR_DATA *player = world.CreatePlayer("Tester", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		auto connection = d->self;
		ListedConnection listed(d, true);

		WHEN("they type a command that disconnects their own connection")
		{
			TypeLine(d, SelfDisconnect(player));
			ProcessConnectionInput(d);

			THEN("the connection is closed, and the dispatch did not use it afterwards")
			{
				REQUIRE(Deref(connection) == nullptr);
			}
		}
	}

	GIVEN("a playing immortal with a queued command that disconnects them")
	{
		TestWorld world;
		ROOM_INDEX_DATA *room = world.CreateRoom();
		CHAR_DATA *player = world.CreatePlayer("Tester", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		auto connection = d->self;
		ListedConnection listed(d, true);

		strcpy(player->pcdata->queue[0], SelfDisconnect(player));
		player->pcdata->write_next = 1;
		player->pcdata->pending = true;
		player->wait = 0;

		WHEN("the queued command runs")
		{
			ProcessConnectionInput(d);

			THEN("the connection is closed, and the queue shuffle did not read it afterwards")
			{
				REQUIRE(Deref(connection) == nullptr);
			}
		}
	}

	GIVEN("a connection still at the name prompt")
	{
		TestWorld world;
		DESCRIPTOR_DATA *d = new_descriptor();
		auto connection = d->self;

		d->descriptor = -1;			// not a real socket; see CreateConnection
		d->connected = CON_GET_NAME;
		d->outsize = 2000;
		d->outbuf = new char[d->outsize];

		ListedConnection listed(d, false);

		WHEN("it sends an empty line, which nanny answers by closing it")
		{
			TypeLine(d, "");
			ProcessConnectionInput(d);

			THEN("the connection is closed, and the dispatch did not use it afterwards")
			{
				REQUIRE(Deref(connection) == nullptr);
			}
		}
	}

	GIVEN("an idle player in limbo, and a bystander where they will return to, both buffers full")
	{
		// stop_idling brings the player back with a room message, and the
		// bystander's full buffer overflows on it. That used to close the
		// bystander on the spot, and closing a playing connection tells the
		// room they lost their link -- which overflowed the returning player's
		// buffer too and closed their connection before any command had run.
		// An overflow now only marks a connection, so the chain stops at the
		// first link.
		TestWorld world;
		ROOM_INDEX_DATA *limbo = world.CreateRoom("Limbo");
		ROOM_INDEX_DATA *room = world.CreateRoom();
		RegisteredRoom registered(limbo, ROOM_VNUM_LIMBO);

		CHAR_DATA *bystander = world.CreatePlayer("Bystander", room);
		DESCRIPTOR_DATA *bd = Deref(bystander->desc);
		auto bystanderConnection = bd->self;
		ListedConnection bystanderListed(bd, true);

		CHAR_DATA *player = world.CreatePlayer("Tester", limbo);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		auto connection = d->self;
		ListedConnection listed(d, true);

		player->was_in_room = room;
		FillOutputToCeiling(bd);
		FillOutputToCeiling(d);

		WHEN("the player types anything, which wakes them first")
		{
			TypeLine(d, "xyzzy");
			ProcessConnectionInput(d);

			THEN("the bystander is waiting to close, and the player was back in the room to run the command")
			{
				REQUIRE(Deref(bystanderConnection) == bd);
				REQUIRE(bd->closePending);
				REQUIRE(Deref(connection) == d);
				REQUIRE(player->in_room == room);
			}
		}
	}

	GIVEN("a playing character whose connection is waiting to close")
	{
		TestWorld world;
		ROOM_INDEX_DATA *room = world.CreateRoom();
		CHAR_DATA *player = world.CreatePlayer("Tester", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		ListedConnection listed(d, true);

		d->closePending = true;

		WHEN("a line arrives on it")
		{
			TypeLine(d, SelfDisconnect(player));
			ProcessConnectionInput(d);

			THEN("the line is not run: it is still in the input buffer, and the connection is still there")
			{
				REQUIRE(strcmp(d->inbuf, "disconn -1\n") == 0);
				REQUIRE(d->incomm[0] == '\0');
				REQUIRE(Deref(player->desc) == d);
			}
		}
	}
}

// A player's queued commands are kept in pcdata, with a count of how many
// there are. Running one takes it off the front and counts down. The command
// that is run can empty the queue itself -- "qc" does, and it can ride in on
// the end of another command -- and then the count went below nought, and the
// next command to be queued was written in front of the array.

SCENARIO("a queued command that empties the queue", "[gameloop][queue]")
{
	GIVEN("a playing character whose one queued command has already cleared the queue")
	{
		TestWorld world;
		ROOM_INDEX_DATA *room = world.CreateRoom();
		CHAR_DATA *player = world.CreatePlayer("Tester", room);
		DESCRIPTOR_DATA *d = Deref(player->desc);
		ListedConnection listed(d, true);

		// What the queue looks like at the moment the game loop comes back
		// from running a command that called clear_cmd_queue: still marked as
		// pending for this pulse, and holding nothing.
		player->wait = 0;
		player->pcdata->pending = true;
		player->pcdata->write_next = 0;
		snprintf(player->pcdata->queue[0], sizeof(player->pcdata->queue[0]), "qc");

		WHEN("the game loop runs it")
		{
			ProcessConnectionInput(d);

			THEN("the count stays at nought")
			{
				REQUIRE(TestWorld::Heard(player, "Command queue cleared."));
				REQUIRE(player->pcdata->write_next == 0);
				REQUIRE_FALSE(player->pcdata->pending);
			}
		}
	}

	GIVEN("a mob, which has no queue")
	{
		TestWorld world;
		ROOM_INDEX_DATA *room = world.CreateRoom();
		CHAR_DATA *mob = world.CreateMob("drone", room);

		WHEN("it is handed the command that clears one")
		{
			std::string line = "qc";

			interpret(mob, line.data());

			THEN("nothing happens")
			{
				REQUIRE(mob->pcdata == nullptr);
			}
		}
	}
}
