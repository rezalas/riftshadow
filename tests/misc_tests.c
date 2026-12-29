#include <cstring>

#include "catch.hpp"
#include "../code/handler.h"
#include "../code/merc.h"
#include "../code/misc.h"
#include "world_fixture.h"

// "chess place <color> <piece> <square>" turns the square into a column and a
// row, and a letter or digit that is off the board becomes -1. Moving a piece
// checks for that. Placing one did not, so the board was indexed with -1: a
// bad row lands on the last square of the column before, and a bad column
// lands in front of the board altogether, in whatever the program keeps there.

SCENARIO("placing a chess piece on a square that is not on the board", "[do_chess]")
{
	GIVEN("a player at a chessboard set up for a game")
	{
		TestWorld world;
		auto room = world.CreateRoom("The Game Room");
		auto player = world.CreatePlayer("Gambit", room);
		auto board = world.CreateItem("chessboard", "a chessboard");

		board->pIndexData->vnum = OBJ_VNUM_CHESSBOARD;
		obj_to_room(board, room);
		reset_chessboard();

		// The board is one global, so it is put back however the scenario ends.
		struct ResetBoard
		{
			~ResetBoard() { reset_chessboard(); }
		} resetBoard;

		short before[8][8];
		std::memcpy(before, chessboard, sizeof(before));

		WHEN("the row is off the board")
		{
			do_chess(player, (char *)"place white pawn b9");

			THEN("nothing is placed, and they are shown how the command works")
			{
				REQUIRE(std::memcmp(before, chessboard, sizeof(before)) == 0);
				REQUIRE(TestWorld::Heard(player, "chess place <color> <piece-type> <coords>"));
				REQUIRE_FALSE(TestWorld::Heard(player, "You place a"));
			}
		}

		WHEN("the column is off the board")
		{
			do_chess(player, (char *)"place white pawn z1");

			THEN("nothing is placed, and they are shown how the command works")
			{
				REQUIRE(std::memcmp(before, chessboard, sizeof(before)) == 0);
				REQUIRE(TestWorld::Heard(player, "chess place <color> <piece-type> <coords>"));
				REQUIRE_FALSE(TestWorld::Heard(player, "You place a"));
			}
		}

		WHEN("the square is on the board and empty")
		{
			do_chess(player, (char *)"place white pawn c4");

			THEN("the piece is placed there")
			{
				REQUIRE(TestWorld::Heard(player, "You place a white pawn on the board at c4."));
				REQUIRE(chessboard[2][3] != before[2][3]);
			}
		}
	}
}
