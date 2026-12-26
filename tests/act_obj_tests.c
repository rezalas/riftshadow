#include <string>

#include "catch.hpp"
#include "../code/entity/handles.h"
#include "../code/act_obj.h"
#include "../code/merc.h"
#include "../code/handler.h"
#include "../code/const.h"
#include "../code/lookup.h"
#include "../code/utility.h"
#include "../code/tables.h"
#include "../code/db.h"
#include "../code/iprog.h"
#include "world_fixture.h"
//#include "../code/bootup.h"


void TestHelperLoadGSNList()
{
	int sn;

	for ( sn = 0; sn < MAX_SKILL; sn++ )
	{
		if ( skill_table[sn].pgsn != nullptr)
			*skill_table[sn].pgsn = sn;
	}
}

void TestHelperAddPlayerToRoom(char_data *player, room_index_data *room)
{
    player->in_room = room;
    player->next_in_room = room->people;
    room->people = player;
}

void TestHelperSetPlayerStats(char_data *player, short value)
{
    player->perm_stat[STAT_STR] = value;
    player->perm_stat[STAT_INT] = value;
    player->perm_stat[STAT_WIS] = value;
    player->perm_stat[STAT_DEX] = value;
    player->perm_stat[STAT_CON] = value;

    player->race = 2; // 2 is human
    //player->SetClass(1);
    player->pIndexData->SetClass(CLASS_WARRIOR);
    player->level = 1;
}

char_data* TestHelperCreateNPC()
{
	auto npc = new char_data();
	npc->self = charHandles.Add(npc);	// as new_char would
	SET_BIT(npc->act, ACT_IS_NPC);
	npc->pIndexData = new mob_index_data();
	return npc;
}

char_data* TestHelperCreateNPCWithShop(int setGold = 1000)
{
	auto npc = TestHelperCreateNPC();
	npc->pIndexData->pShop = new shop_data();
	npc->gold = setGold;
	return npc;
}

void TestHelperLoadCClass()
{
	auto cclass = new CClass();
	cclass->name = "ANTI_PALADIN";
	cclass->index = CLASS_ANTI_PALADIN;
	// CClass has a user-provided constructor that initializes nothing, so the
	// terminator has to be written here. Without it GetClass walks off the end
	// of this one-element list for any index but this one.
	cclass->next = nullptr;
	CClass::first = cclass;
}

char_data* TestHelperCreatePlayer(char *name, obj_data *item = nullptr)
{
	auto player = new char_data();
	player->self = charHandles.Add(player);	// as new_char would
	player->name = name;
	auto dnew = new descriptor_data();
	dnew->self = descriptorHandles.Add(dnew);	// as new_descriptor would
	player->pcdata = std::make_unique<pc_data>();
	TestHelperLoadCClass();
	player->SetClass(CLASS_ANTI_PALADIN);
	player->level = 51;
	dnew->showstr_head = nullptr;
	dnew->showstr_point = nullptr;
	dnew->outsize = 2000;
	dnew->pEdit = nullptr;	  /* OLC */
	dnew->pString = nullptr; /* OLC */
	dnew->editor = 0;	  /* OLC */
	dnew->outbuf = new char[dnew->outsize];
	dnew->outtop = 0;	
	player->desc = dnew->self;

	if(item != nullptr)
		obj_to_char(item, player);
	

	return player;
}

void TestHelperAddPlayerToCabal(char_data* player, char *cabalName = "guild")
{
	auto cabalCode = cabal_lookup(cabalName);
	player->cabal = cabalCode;
	player->pcdata->cabal_level = cabal_table[cabalCode].start_level;
	cabal_members[cabalCode]++;
}

room_index_data* TestHelperCreateRoom()
{
	auto room = new room_index_data();
	room->light = 3; // classifies the room as 'not dark'
	room->area = new area_data();
	
	return room;
}

obj_data* TestHelperCreateItem(char *itemName = "broken_lamp", int cost = 0)
{
	auto item = new obj_data();
	item->self = objectHandles.Add(item);	// as new_obj would
	item->name = itemName;
	item->cost = cost;
	item->wear_loc = WEAR_NONE;
	item->description = "A magically generated item for testing";

	return item;
}

SCENARIO("testing finding shop keepers","[find_keeper]")
{
	TestHelperLoadGSNList();

    GIVEN("a player character in a room")
    {
        WHEN("find_keeper is called while alone")
        {
            char_data* player = new char_data();
            room_index_data* room = new room_index_data();
            TestHelperAddPlayerToRoom(player, room);
            auto result = find_keeper(player);
            THEN("find_keeper should return null")
            {
                REQUIRE(result == nullptr);
            }
        }
    }
    
    GIVEN("a player character and an NPC non-keeper in a room")
    {
        WHEN("find_keeper is called")
        {
            char_data* player1 = TestHelperCreatePlayer("player 1");
            char_data* npc =  TestHelperCreateNPC();
            room_index_data* room = TestHelperCreateRoom();

            TestHelperAddPlayerToRoom(npc, room);
            TestHelperAddPlayerToRoom(player1, room);

            auto result = find_keeper(player1);
            THEN("find_keeper should return null")
            {
                REQUIRE(result == nullptr);
            }
        }
    }

    GIVEN("a player character and an NPC keeper in a room")
    {
        WHEN("find_keeper is called")
        {
            char_data* player1 = TestHelperCreatePlayer("player 1");
            // setup NPC with flag and shop index
            char_data* npc = TestHelperCreateNPCWithShop();
			// setup room for player and npc
            room_index_data* room = TestHelperCreateRoom();
            
			// add both to the room
            TestHelperAddPlayerToRoom(npc, room);
            TestHelperAddPlayerToRoom(player1, room);

            auto result = find_keeper(player1);
            THEN("find_keeper should return the NPC")
            {
                REQUIRE(result == npc);
            }
        }
    }

    GIVEN("two players and only non-keeper players in the room")
    {
        WHEN("find_keeper is called")
        {
            char_data* player1 = TestHelperCreatePlayer("player 1");
            char_data* player2 = TestHelperCreatePlayer("player 2");

            room_index_data* room = TestHelperCreateRoom();

            TestHelperAddPlayerToRoom(player1, room);
            TestHelperAddPlayerToRoom(player2, room);

             auto result = find_keeper(player1);
            THEN("find_keeper should return null")
            {
                REQUIRE(result == nullptr);
            }
        }
    }
}
SCENARIO("testing selling to merchants", "[do_sell]")
{
	TestHelperLoadGSNList();

	GIVEN("a player calls sell")
	{
		WHEN("no arguments are provided")
		{
			char *arg = "";	
			char_data *player1 = TestHelperCreatePlayer("player 1"); // create a player 
			auto npc = TestHelperCreateNPCWithShop(); // create a shopkeeper	
			room_index_data* room = TestHelperCreateRoom(); // build the shop floor
            // add both to a shop
            TestHelperAddPlayerToRoom(npc, room);
            TestHelperAddPlayerToRoom(player1, room);

			do_sell(player1, arg);
			auto expected = "Sell what?";
			auto actual = Deref(player1->desc)->outbuf;
			THEN("do_sell should return after notifying the player and rejecting the command.")
			{
				REQUIRE(strstr(actual,expected) != nullptr);
			}
		}

		WHEN("an argument is provided but no merchants are present")
		{
			char *arg = "broken_spoon";
			auto player = TestHelperCreatePlayer("player 1");
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			do_sell(player, arg);
			auto expected = "Sell to whom? Yourself?";
			auto actual = Deref(player->desc)->outbuf;

			THEN("do_sell should return after notifying the player and rejecting the command.")
			{
				REQUIRE(strstr(actual, expected) != nullptr);
			}
		}

		WHEN("an argument is provided but the item is not posessed")
		{
			char *arg = "broken_spoon";
			auto player = TestHelperCreatePlayer("player 1");
			auto keeper = TestHelperCreateNPCWithShop();
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			TestHelperAddPlayerToRoom(keeper, room);
			
			do_sell(player, arg);
			auto expected = "You cannot sell what you do not have.";
			auto actual = Deref(player->desc)->outbuf;

			THEN("do_sell should return after notifying the player and rejecting the command.")
			{
				REQUIRE(strstr(actual, expected) != nullptr);
			}
		}

		WHEN("an argument is provided, but the item has no value")
		{
			auto item = TestHelperCreateItem("broken_spoon");
			auto player = TestHelperCreatePlayer("player 1", item);
			auto keeper = TestHelperCreateNPCWithShop();
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			TestHelperAddPlayerToRoom(keeper, room);
			
			do_sell(player, item->name);

			THEN("it should not be sold to the shopkeeper")
			{
				REQUIRE(player->carrying == item);
				REQUIRE(player->gold == 0);
				REQUIRE(keeper->carrying != item);
			}
		}

		WHEN("an item of value is provided, but the character is in horde")
		{
			auto item = TestHelperCreateItem("broken_spoon", 100);
			auto player = TestHelperCreatePlayer("player 1", item);
			TestHelperAddPlayerToCabal(player, "horde");
			auto keeper = TestHelperCreateNPCWithShop();
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			TestHelperAddPlayerToRoom(keeper, room);
			
			do_sell(player, item->name);
			auto actual = Deref(player->desc)->outbuf;
			auto expected = "You would never trade for coin when coin can be taken!";
			THEN("it should not be sold to the shopkeeper")
			{
				REQUIRE(strstr(actual, expected) != nullptr);
				REQUIRE(player->carrying == item);
				REQUIRE(player->gold == 0);
				REQUIRE(keeper->carrying != item);
			}
		}

		WHEN("an item of value is provided, but the char doesn't have the haggle skill")
		{
			auto item = TestHelperCreateItem("broken_spoon", 100);
			auto player = TestHelperCreatePlayer("player 1", item);
			auto keeper = TestHelperCreateNPCWithShop();
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			TestHelperAddPlayerToRoom(keeper, room);
			
			do_sell(player, item->name);
			auto expected = "The shopkeeper haggles with you about the price - you seem poorly equipped for this.";
			auto actual = Deref(player->desc)->outbuf;

			THEN("it should be sold to the shopkeeper at an unskilled multiplier")
			{
				REQUIRE(strstr(actual,expected) != nullptr);
				REQUIRE(player->carrying != item);
				REQUIRE(player->gold > 0);
				REQUIRE(keeper->carrying == item);
			}
		}

		WHEN("an item of value is provided and the char has the haggle skill")
		{
			auto item = TestHelperCreateItem("broken_spoon", 100);
			auto player = TestHelperCreatePlayer("player 1", item);
			player->pcdata->learned[222] = 100;

			auto keeper = TestHelperCreateNPCWithShop();
			auto room = TestHelperCreateRoom();
			TestHelperAddPlayerToRoom(player, room);
			TestHelperAddPlayerToRoom(keeper, room);
			
			do_sell(player, item->name);
			auto expected = "The shopkeeper reluctantly concedes to your final price.";
			auto actual = Deref(player->desc)->outbuf;

			THEN("it should be sold to the shopkeeper at a skilled multiplier")
			{
				REQUIRE(strstr(actual,expected) != nullptr);
				REQUIRE(player->carrying != item);
				REQUIRE(player->gold > 0);
				REQUIRE(keeper->carrying == item);
			}
		}
	}
}

// SCENARIO("testing looting containers", "[do_get]")
// {
    
//     GIVEN("a player character looting a generic container")
//     {
//         room_index_data* room = new room_index_data();
//         room->area = new area_data();
//         room->light = 3;

//         obj_data *container = new OBJ_DATA();
//         container->name = "sut";
//         container->item_type = ITEM_CONTAINER;
//         container->pIndexData = new obj_index_data();

//         char_data* player1 = new char_data();
//         player1->name = "player 1";
//         player1->pcdata = new PC_DATA();
//         TestHelperSetPlayerStats(player1, 20);

//         obj_data* itemToGet = new obj_data();
//         itemToGet->name = "bobble";
//         SET_BIT(itemToGet->wear_flags, ITEM_TAKE);
        
//         TestHelperAddPlayerToRoom(player1, room);
//         obj_to_room(container, room);
//         obj_to_obj(itemToGet, container);

//         WHEN("do_get is passed ' bobble from sut'")
//         {
//             do_get(player1, "bobble from sut");
//             THEN("the item should move to the players inventory")
//             {
//                 REQUIRE(get_obj_carry(player1, "bobble",player1) == itemToGet);
//             }
//         }
//     }
// }

//
// give, and the object program that gets a say in it.
//
// An object can carry a give_prog, and the prog's return value is the whole
// protocol between it and do_give: true means the prog handled the handover
// itself and do_give must not repeat it, false means it declined and the normal
// transfer should happen. The call site used to end in a stray semicolon, so
// the return that belonged to the true branch ran every time and no object with
// a give_prog was ever transferred by give.
//
// give_prog_cabal_item is the real prog rather than a stand-in, because the
// case that matters is the one it declines: a receiver who is not a cabal
// guard. That is the branch that returns false, which is the branch the defect
// swallowed.
//

SCENARIO("giving an object that carries a give program", "[do_give]")
{
	GIVEN("a player holding an object whose give program declines")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto giver = world.CreatePlayer("Giver", room);
		auto taker = world.CreatePlayer("Taker", room);
		auto obj = world.CreateItem("bauble", "a plain bauble");

		obj->pIndexData->iprogs = new iprog_data();
		obj->pIndexData->iprogs->give_prog = give_prog_cabal_item;
		SET_BIT(obj->progtypes, IPROG_GIVE);

		obj_to_char(obj, giver);

		REQUIRE(Deref(obj->carried_by) == giver);

		WHEN("the object is given away")
		{
			TestWorld::ClearOutput(taker);
			do_give(giver, (char *)"bauble Taker");

			THEN("the prog declines and give completes the handover itself")
			{
				REQUIRE(Deref(obj->carried_by) == taker);
				REQUIRE(taker->carrying == obj);
				REQUIRE(giver->carrying == nullptr);
			}

			THEN("the receiver is told about it")
			{
				REQUIRE(TestWorld::Heard(taker, "gives you a plain bauble"));
			}
		}

		delete obj->pIndexData->iprogs;
		obj->pIndexData->iprogs = nullptr;
	}
}


//
// Characterized, not endorsed.
//
// Envenoming a weapon builds an object affect and gives it TO_WEAPON as its
// discriminator. TO_WEAPON belongs to the character affect family, not the
// object one, so affect_modify_obj matches neither of its two cases and the
// bitvector is never applied. Even if it were, it would be applied to
// obj->affected_by, while is_weapon_stat, which is what the poison on hit
// actually reads, looks at obj->value[4].
//
// So the skill reports success, spends the lag and trains, and the weapon is
// not poisoned. This test says what happens today. When it is fixed, this is
// the test that will fail.
//
SCENARIO("envenoming a weapon", "[do_envenom]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("an assassin carrying a weapon, with the skill learned")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		// An assassin, because envenom is level 25 for them and 53 for a
		// thief, and a fixture player is level 50.
		auto ch = world.CreatePlayer("Poisoner", room, CLASS_ASSASSIN);
		auto weapon = world.CreateItem("dagger", "a plain dagger");

		weapon->item_type = ITEM_WEAPON;
		obj_to_char(weapon, ch);
		ch->pcdata->learned[gsn_envenom] = 100;

		WHEN("the envenoming succeeds")
		{
			bool succeeded = false;

			for (int attempt = 0; attempt < 50 && !succeeded; attempt++)
			{
				TestWorld::ClearOutput(ch);
				do_envenom(ch, (char *)"dagger");
				succeeded = TestWorld::Heard(ch, "You coat");
			}

			THEN("the character is told it worked")
			{
				REQUIRE(succeeded);
			}

			THEN("the weapon is not poisoned")
			{
				REQUIRE(succeeded);
				REQUIRE_FALSE(is_weapon_stat(weapon, WEAPON_POISON));
			}
		}
	}
}

//
// is_carrying_type takes a type and used to ignore it.
//
// The body tested ITEM_BOAT no matter what it was asked about, and the one
// caller asks about a boat, so it answered correctly by coincidence. The
// parameter it was handed had been unused for long enough that the compiler
// was warning about it.
//

SCENARIO("asking what type of thing a character is carrying", "[is_carrying_type]")
{
	TestWorld world;

	auto room = world.CreateRoom();
	auto walker = world.CreatePlayer("Walker", room);
	auto raft = world.CreateItem("raft", "a small raft");

	raft->item_type = ITEM_BOAT;
	obj_to_char(raft, walker);

	GIVEN("a character carrying a boat")
	{
		THEN("they are carrying a boat")
		{
			REQUIRE(is_carrying_type(walker, ITEM_BOAT));
		}

		THEN("they are not carrying any of the other types")
		{
			REQUIRE_FALSE(is_carrying_type(walker, ITEM_FOOD));
			REQUIRE_FALSE(is_carrying_type(walker, ITEM_WEAPON));
		}
	}

	GIVEN("a character carrying something else as well")
	{
		auto loaf = world.CreateItem("loaf", "a loaf of bread");

		loaf->item_type = ITEM_FOOD;
		obj_to_char(loaf, walker);

		THEN("both types are found")
		{
			REQUIRE(is_carrying_type(walker, ITEM_BOAT));
			REQUIRE(is_carrying_type(walker, ITEM_FOOD));
		}
	}
}

//
// The item type table does not carry every item type.
//
// ITEM_CABAL_ITEM has no row, so there is no word an area file or the object
// editor can spell it with, and an object that somehow had that type would be
// written to an area file as "none" and read back as no type at all. Recorded
// rather than fixed: giving it a name lets a builder set a type that nothing
// in the game tests for.
//

SCENARIO("the word an area file spells an item type with", "[item_name_lookup]")
{
	GIVEN("the item types the table carries")
	{
		THEN("each writes the word its loader reads back")
		{
			REQUIRE(item_lookup(item_name_lookup(ITEM_WEAPON)) == ITEM_WEAPON);
			REQUIRE(item_lookup(item_name_lookup(ITEM_FOOD)) == ITEM_FOOD);
			REQUIRE(item_lookup(item_name_lookup(ITEM_CONTAINER)) == ITEM_CONTAINER);
			REQUIRE(item_lookup(item_name_lookup(ITEM_CORPSE_PC)) == ITEM_CORPSE_PC);
		}
	}

	GIVEN("the one item type the table does not carry")
	{
		THEN("it has no word, and the round trip loses it")
		{
			REQUIRE(!str_cmp(item_name_lookup(ITEM_CABAL_ITEM), "none"));
			REQUIRE_FALSE(item_lookup(item_name_lookup(ITEM_CABAL_ITEM)).has_value());
		}
	}
}

// A pet shop keeps its stock in the room numbered one above it, and "buy"
// looks the name up there with the buyer's own eyes. Two things follow. The
// word "self" finds the buyer wherever the lookup runs, and anybody standing
// in the kennel is found by name. The only test that what was found is for
// sale was the ACT_PET bit, and a player's act flags are a different set whose
// bit 8 is PLR_COLOR, which every new character has. So a player passed for a
// pet, and the sale went on to stamp a mob from a prototype players do not
// have: create_mobile logs that and ends the process.

SCENARIO("a pet shop sells mobs and nothing else", "[do_buy]")
{
	GIVEN("a player with color on and gold to spend, in a pet shop with a kennel behind it")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto shop = world.CreateRoom("The Pet Shop");
		auto kennel = world.CreateRoom("The Kennel");

		shop->vnum = 31000;
		SET_BIT(shop->room_flags, ROOM_PET_SHOP);
		RoomInVnumTable listed(kennel, 31001);

		auto buyer = world.CreatePlayer("Buyer", shop);

		SET_BIT(buyer->act, PLR_COLOR);
		buyer->gold = 1000000;

		REQUIRE(get_room_index(31001) == kennel);

		WHEN("they try to buy themselves")
		{
			do_buy(buyer, (char *)"self");

			THEN("the shop has no such thing for sale, and nothing is spent")
			{
				REQUIRE(TestWorld::Heard(buyer, "Sorry, you can't buy that here."));
				REQUIRE(buyer->gold == 1000000);
				REQUIRE(Deref(buyer->pet) == nullptr);
			}
		}

		WHEN("they try to buy another player who is standing in the kennel")
		{
			auto visitor = world.CreatePlayer("Visitor", kennel);

			SET_BIT(visitor->act, PLR_COLOR);

			do_buy(buyer, (char *)"visitor");

			THEN("the shop has no such thing for sale, and nothing is spent")
			{
				REQUIRE(TestWorld::Heard(buyer, "Sorry, you can't buy that here."));
				REQUIRE(buyer->gold == 1000000);
				REQUIRE(Deref(buyer->pet) == nullptr);
			}
		}
	}
}

// Wine poured into the crystal flute makes it glow, and the glow is an object
// affect with a pulse: once the flute is empty the glow goes out and whoever is
// carrying it is told. The telling did not ask whether anybody was. A flute
// that is drunk dry while it lies on the floor -- pour, drop, drink -- has no
// carrier, and the next object pulse sent the message through a null character.

SCENARIO("the wine flute's glow fades when it is emptied", "[wine_pulse]")
{
	GIVEN("an empty flute that is still glowing")
	{
		TestWorld world;
		TestWorld::WireSkillNumbers();
		auto room = world.CreateRoom();
		auto drinker = world.CreatePlayer("Drinker", room);
		auto flute = world.CreateItem("flute", "a crystal wine flute");

		flute->value[1] = 0;
		SET_BIT(flute->extra_flags, ITEM_GLOW);

		WHEN("it is lying on the floor when the pulse comes")
		{
			obj_to_room(flute, room);

			wine_pulse(flute, nullptr);

			THEN("the glow goes out, with nobody to tell")
			{
				REQUIRE_FALSE(IS_SET(flute->extra_flags, ITEM_GLOW));
				REQUIRE_FALSE(TestWorld::Heard(drinker, "the light from within it fades"));
			}
		}

		WHEN("somebody is carrying it when the pulse comes")
		{
			obj_to_char(flute, drinker);

			wine_pulse(flute, nullptr);

			THEN("the glow goes out, and they are told")
			{
				REQUIRE_FALSE(IS_SET(flute->extra_flags, ITEM_GLOW));
				REQUIRE(TestWorld::Heard(drinker, "the light from within it fades"));
			}
		}
	}
}

// one_argument copies the first word of a line into whatever it is handed, and
// counts nothing. A word can be the whole input line, so what it is handed has
// to be the size of one. do_embalm handed it a hundred bytes.

SCENARIO("embalm reads the name of what to embalm, whatever its length", "[do_embalm]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a necromancer who knows how to embalm, with nothing to embalm")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto necromancer = world.CreatePlayer("Mortician", room, CLASS_NECROMANCER);

		necromancer->pcdata->learned[gsn_embalm] = 100;

		WHEN("they name something that is not there")
		{
			std::string line = "corpse";

			do_embalm(necromancer, line.data());

			THEN("they are told so")
			{
				REQUIRE(TestWorld::Heard(necromancer, "You don't have that item to embalm."));
			}
		}

		WHEN("they name something with one word as long as the input line")
		{
			std::string line(MAX_INPUT_LENGTH - 2 - strlen("embalm "), 'a');

			do_embalm(necromancer, line.data());

			THEN("they are told it is not there")
			{
				REQUIRE(TestWorld::Heard(necromancer, "You don't have that item to embalm."));
			}
		}
	}
}

// demand read the character's skill out of pcdata on its way to asking whether
// the character was a mob.

SCENARIO("a mob is made to demand something", "[do_demand]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a mob and somebody to demand from")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto mob = world.CreateMob("brute", room);
		auto victim = world.CreatePlayer("Victim", room);

		WHEN("it is given the command")
		{
			std::string line = "purse victim";

			do_demand(mob, line.data());

			THEN("nothing happens")
			{
				REQUIRE(std::string(TestWorld::Output(victim)).empty());
			}
		}
	}
}
