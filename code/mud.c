
#include <stdlib.h>
#include <string.h>
#include <fstream>
#include "mud.h"
#include "merc.h"
#include "rift.h"
#include "pstring.h"
#include "direction.h"
#include "update.h"
#include "dioextra.h"
#include "db.h"
#include "save.h"
#include "db2.h"
#include "misc.h"
#include "recycle.h"
#include "lookup.h"
#include "tables.h"
#include "interp.h"
#include "olc.h"
#include "spec.h"
#include "const.h"
#include "devextra.h"
#include "comm.h"
#include "./stdlibs/cdirectory.h"
#include "./stdlibs/clogger.h"
#include "./include/spdlog/fmt/bundled/format.h"


CMud RS;

// Constructing the MUD does not start it, and deliberately touches nothing
// outside itself.  RS is a global in libRiftCore, which every test binary
// links, so anything done here runs at dynamic-load time in every one of them,
// before main() and before any test can opt out.  Reading a file or exiting
// from that position is how a test suite ends up reporting success for a
// binary that ran no assertions.  Initialize() is where the side effects live.
CMud::CMud()
{
	game_up = false;
	debug_mode = 0;
	game_port = 0;
	build_port = 0;
}

// Loads the configuration and opens the log.  Both need a working directory
// and a readable config file, so both are the caller's problem to sequence and
// the caller's problem to report.  Returns false rather than exiting: this is
// a library, and the process it would be killing belongs to whoever linked it.
bool CMud::Initialize()
{
	// RIFT_CONFIG is an environment variable used
	// to override the config file location allowing
	// for alternate envirnonments.
	const char *configPath = getenv("RIFT_CONFIG");
	if (configPath == nullptr)
		configPath = CONFIG_FILE;

	Settings = Config(configPath);
	Logger = CLogger();
	Logger.Initialize();

	if (!Settings.isLoaded())
	{
		// If the settings fail to load because of a pathing issue, then
		// Logging will fail as well. Using bare console output instead.
		fprintf(stderr, "FATAL: could not load configuration '%s'\n", configPath);
		return false;
	}

	return true;
}

CMud::~CMud()
{
	if(game_up)
		RS.Shutdown();

	// NOTE: Do not call Logger.Shutdown() (spdlog::shutdown()) here. 
	// It causes a use after free error due to internal teardown order. 
	// In other words, the spdlog singleton was that backs the logger is
	// destroyed before this destructor runs, so calling shutdown() here
	// writes into already-freed memory. 
}

bool CMud::Bootup()
{
	Logger.Info("*** Beginning RIFTSHADOW MUD server ***");

	top_string = nullptr;
	fBootDb = true;

	Logger.Info("Creating persistent SQL connection...");
	DbConnection riftCore = RS.Settings.GetDbConnection("rift_core");

	// Setup connection to the `rift_core` database.
	if (!RS.Db.Connect(riftCore))
	{
		Logger.Error("Failed to create the DbSession connection to the rift_core database.");
		return false;
	}

	// Setup connection to the `rift` database.
	DbConnection rift = RS.Settings.GetDbConnection("rift");
	if (!RS.DbRift.Connect(rift))
	{
		Logger.Error("Failed to create the DbSession connection to the rift database.");
		return false;
	}

	game_up = true;

	Logger.Info("Loading options and greeting screen...");
	RS.LoadGreetingScreen();

	RS.LoadOptions();

	InitializeTables();

	Logger.Info("Initialize random number generator...");
	init_mm();

	Logger.Info("Setting time, weather, and berus/calabren pos...");
	RS.LoadTime();
	
	Logger.Info("Assigning gsns and psns to skills and spells...");
	RS.LoadGsn();
	CProficiencies::AssignPsns();

	Logger.Info("Reading the race info...");
	load_race_info();

	Logger.Info("Sorting area list..");
	sort_areas();

	Logger.Info("Loading area files..");
	RS.LoadAreas();

	Logger.Info("Starting player file parsing..");
	RS.LoadObjLimits();

	fix_exits( );
	Logger.Info("Exits fixed");
	find_adjacents( );
	Logger.Info("Adjacent areas found");
	clean_notes( );
	Logger.Info("Notes cleaned");
	fBootDb= false;
	area_update( );
	Logger.Info("Area update");
	gold_update( );
	Logger.Info("Allocating gold");
	load_cabal_items();
	Logger.Info("Cabal Items loaded");
	weather_update();
	Logger.Info("Priming weather");
	reset_chessboard();
	gold_constant = Settings.GetNumber("Gold");
	update_db_gold();

	//CSocket::InitializeSockets();

	/* 
	*      load up the "tables" - linked lists containing most
	*      of the static game data.  Races, classes, lookups, etc etc.
	*/

#ifndef NOLOAD
	/*
	* Load areas, rooms, object templates, and mob templates
	*/

	//RS.LoadAreas();
#endif
	//RS.GameEngine.GameLoop();
	return true;
}

bool CMud::RunGame()
{
	return game_up;
}

void CMud::Shutdown()
{
	game_up= false;
}

bool CMud::IsBanned(int desc, const char *tIP)
{
	return false;
}

char * CMud::GetError()
{
	return "add errno handling";
}

/* the following functions are so incredibly slick, they're illegal in connecticut */

void bug([[maybe_unused]] const char *bugstr, ...)
{
	//TODO: The linker errors out if this is deleted. Need to find what references this.
}

//Loads all the object limits and related info
void CMud::LoadObjLimits()
{
	FILE *fpChar;
	char strPlr[MAX_INPUT_LENGTH];
	char chkbuf[MAX_STRING_LENGTH];
	int i;
	long temp_bounty;
	float tempfloat;

	Logger.Info("Loading object counts off players now...");

	auto dir = CDirectory(RIFT_PLAYER_DIR);
	auto files = dir.GetFiles(".plr");

	std::ofstream player_list(PLAYER_LIST, std::ios::trunc);
	for(auto file : files) player_list << file << std::endl;
	player_list.close();

	//for(i=0;i<=MAX_TOP_BOUNTY;i++)
	//      top_bounty_value[i]=0;
	sprintf(chkbuf,"%s/%s", RIFT_PLAYER_DIR,"Zzz.plr");
	for (auto file : files)
	{
		strcpy(strPlr, file.data());
		if(bDebug)
			Logger.Debug(strPlr);

		if (!str_cmp(strPlr,chkbuf))
			break;

		// A save that was cut short is left out of the count. Where it stops
		// decides what the readers below do with it, and for most places the
		// answer is that fread_word runs into the end of the file and ends the
		// game, which here is the boot. The player is turned away at login for
		// the same reason, until somebody has looked at the file.
		if (player_file_state_at(strPlr) == PlayerFileState::Damaged)
		{
			RS.Logger.Warn("LoadObjLimits: {} is incomplete; left out of the limits.", strPlr);
			continue;
		}

		fpChar = fopen(strPlr, "r");
		if (fpChar == nullptr)
		{
			RS.Logger.Error("LoadObjLimits: fopen {}: {}", strPlr, std::strerror(errno));
			exit(1);
		}

		num_pfiles++;
		temp_bounty=0;

		for (; ;)
		{
			int vnum;
			char *word;
			OBJ_INDEX_DATA *pObjIndex;
			PlayerSectionScan player;

			// A file that ends before its #End -- a zero-byte one, say -- used to
			// keep this loop reading end-of-file forever and hang the boot.
			if (!SkipToSection(fpChar))
			{
				RS.Logger.Warn("LoadObjLimits: {} ends without #End.", strPlr);
				break;
			}

			// The file can stop on the '#' itself, or anywhere after it.
			if (AtEndOfFile(fpChar))
			{
				RS.Logger.Warn("LoadObjLimits: {} ends inside a section.", strPlr);
				break;
			}

			word = fread_word(fpChar);

			if (!str_cmp(word,"End"))
				break;

			if ( !str_cmp( word, "PLAYER"))
			{
				ScanPlayerSection(fpChar, player);

				if(player.lastLogin && player.level && player.level < 52 && player.lastLogin + 3456000 < current_time)
				{
					Logger.Info("Autodeleting {}.", player.name);
					delete_char(player.name, true);
					break;
				}
			}
			else if ( !str_cmp( word, "O") || !str_cmp( word, "OBJECT"))
			{
				if (AtEndOfFile(fpChar))
				{
					RS.Logger.Warn("LoadObjLimits: {} ends inside a section.", strPlr);
					break;
				}

				word = fread_word(fpChar);

				// A '#' in a description opens a "section" as far as this scan
				// can tell, so the vnum is read only when a number follows. See
				// TryReadNumber.
				if (!str_cmp(word, "Vnum") && TryReadNumber(fpChar, vnum))
				{
					if ( (get_obj_index(vnum)) != nullptr)
					{
						pObjIndex = get_obj_index(vnum);
						pObjIndex->limcount++;
					}
				}
			}
		}

		fclose(fpChar);
		fpChar = nullptr;
	}

	Logger.Info("Object Limits loaded");

	/* CABAL LIMITS */
	for(i=1;i<MAX_CABAL;i++)
	{
		tempfloat = num_pfiles / cabal_table[i].max_members;
		cabal_max[i] = (short)tempfloat<=15 ? 15 : (short)tempfloat;
	}

	Logger.Info("Cabal Limits loaded");
}


///
/// Sets all the gsn's for the skills and spells
///
void CMud::LoadGsn()
{
	int sn;

	for ( sn = 0; sn < MAX_SKILL; sn++ )
		if ( skill_table[sn].pgsn != nullptr )
			*skill_table[sn].pgsn = sn;

	// This loop can only see the names the table mentions, so it cannot notice
	// one that no row wires.  The registry is the other half of the list and
	// knows which names were meant to be here.
	check_gsn_registry();
}


// Sets the time and weather
void CMud::LoadTime()
{

	time_info.hour = ((current_time - RS_EPOCH) % (60 * 24)) / (60);
	time_info.day = ((current_time - RS_EPOCH) % (60 * 60 * 12)) / (60 * 24);
	time_info.month = ((current_time - RS_EPOCH) % (60 * 60 * 24 * 6)) / (60 * 60 * 12);
	time_info.year  = 1515 + (current_time - RS_EPOCH) / (60 * 60 * 24 * 6);
	time_info.season= ((time_info.month + 1) % 12) / 3;

	if ( time_info.hour <  5 )
		sun = SolarPosition::Dark;
	else if ( time_info.hour <  6 )
		sun = SolarPosition::Sunrise;
	else if ( time_info.hour < 19 )
		sun = SolarPosition::Daylight;
	else if ( time_info.hour < 20 )
		sun = SolarPosition::Sunset;
	else
		sun = SolarPosition::Dark;

	berus_pos = ((current_time-RS_EPOCH)%(LunarSpeed::Berus*360))/LunarSpeed::Berus;
	calabren_pos = ((current_time-RS_EPOCH)%(LunarSpeed::Calabren*360))/LunarSpeed::Calabren;
}

///
///
/// Loads all areas from the area index file declared as  @see AREA_LIST
///
/// @param someparam description
///
void CMud::LoadAreas()
{
	FILE *fpList;

	Logger.Info("Loading area files now...");

	if ( ( fpList = fopen( AREA_LIST, "r" ) ) == nullptr )
	{
		RS.Logger.Error("LoadAreas: fopen {}: {}", AREA_LIST, std::strerror(errno));
		exit( 1 );
	}

	for ( ; ; )
	{
		strcpy( strArea, fread_word( fpList ) );

		if ( strArea[0] == '$' )
			break;

		if (bDebug)
			Logger.Debug(strArea);

		if ( strArea[0] == '-' )
		{
			fpArea = stdin;
		}
		else
		{
			auto strAreaFullPath = fmt::format("{}/{}", RIFT_AREA_DIR, strArea);
			if ( ( fpArea = fopen(strAreaFullPath.c_str(), "r" ) ) == nullptr )
			{
				RS.Logger.Error("LoadAreas: fopen {}: {}", strAreaFullPath, std::strerror(errno));
				exit( 1 );
			}
		}

		for ( ; ; )
		{
			char *word;

			if ( fread_letter( fpArea ) != '#' )
			{
				RS.Logger.Error("Boot_db: # not found.");
				exit( 1 );
			}

			word = fread_word( fpArea );
			if ( word[0] == '$'               ) break;
			else if ( !str_cmp( word, "AREA"     ) ) load_area    (fpArea);
			else if ( !str_cmp( word, "AREADATA" ) ) new_load_area(fpArea); /* OLC */
			else if ( !str_cmp( word, "MOBS"         ) ) load_mobs (fpArea);
			else if ( !str_cmp( word, "OBJS"     ) ) load_objs(fpArea);
			else if ( !str_cmp( word, "OLDRESETS"   ) ) load_resets  (fpArea);
			else if ( !str_cmp( word, "RESETS") ) load_newresets(fpArea);
			else if ( !str_cmp( word, "ROOMS" ) ) load_rooms(fpArea);
			else if ( !str_cmp( word, "SOCIALS"  ) ) load_socials (fpArea);
			else if ( !str_cmp( word, "IMPROGS" ) ) load_improgs(fpArea);
			else if ( !str_cmp( word, "SPECS" ) ) load_specs(fpArea);
			else
			{
				RS.Logger.Warn("Boot_db: bad section name.");
			}
		}

		if ( fpArea != stdin )
			fclose( fpArea );
		fpArea = nullptr;
	}
	fclose( fpList );

	fBootDb = false;

	Logger.Info("Loaded {} areas.", top_area);
}

void CMud::LoadOptions()
{
	game_port = static_cast<int>(Settings.GetNumber("Port"));
	base_directory = Settings.GetValue("BaseDir");
	player_dir = Settings.GetValue("PlayerDir");
}

void CMud::LoadGreetingScreen()
{
	//can't use cfile because of weird \r action
	FILE *fp = fopen(LOGIN_BANNER_FILE, "r");
	if (fp == nullptr)
	{
		RS.Logger.Warn("Unable to open banner file: fopen {}: {}", LOGIN_BANNER_FILE, std::strerror(errno));
		return;
	}

	// Read into a string. The banner is whatever is in the file: this was a
	// buffer of 4096 with nothing counting what went into it, and the trim
	// below took two characters off the end of a banner that could be empty,
	// which wrote in front of the buffer.
	char tempbuf[210];
	std::string banner;

	while(fgets(tempbuf,200,fp))
 	{
		banner += tempbuf;
		banner += "\r";
	}

	// The last line's line break, as before, when there is one to take off.
	if (banner.size() >= 2)
		banner.resize(banner.size() - 2);

   	fclose(fp);
	help_greeting = palloc_string(banner.c_str());
}

void CMud::InitializeTables()
{
	ERROR_TRAP() //do this, or T will pity you

	//begin_benchmark

	Logger.Info("Loading class and race data...");
	CClass::LoadClassTable();
	//CRace::LoadRaceTable("* FROM race_table ORDER BY pcrace DESC, name ASC");

	//Logger.Info("Loading commands...");
	//CCommand::LoadCmdTable("* FROM interp_table ORDER BY id ASC");

	//end_benchmark("Table initialization")
	CATCH_ERRORS("InitializeTables") //catch any leftovers
}
