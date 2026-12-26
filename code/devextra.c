/****************************************************************************
 * Dev's happy place.                                                       *
 ****************************************************************************/
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <iterator>
#include "merc.h"
#include "persisted_enum.h"
#include "entity/handles.h"
#include "devextra.h"
#include "rift.h"
#include "stdlibs/cfilesystem.h"
#include "magic.h"
#include "recycle.h"
#include "db.h"
#include "lookup.h"
#include "tables.h"
#include "time.h"
#include "interp.h"
#include "help.h"
#include "save.h"
#include "cabal.h"
#include "act_comm.h"
#include "act_info.h"
#include "act_move.h"
#include "act_obj.h"
#include "act_wiz.h"
#include "config.h"
#include "olc_act.h"
#include "bit.h"
#include "chardef.h"
#include "const.h"
#include "utility.h"
#include "characterClasses/sorcerer.h"
#include "comm.h"
#include "pstring.h"
#include "fight.h"
#include "skills.h"
#include "update.h"
#include "./repositories/theftrepository.h"
#include "./repositories/inductionrepository.h"
#include "./repositories/noterepository.h"
#include "./repositories/offeringrepository.h"
#include "./repositories/loginrepository.h"
#include "./repositories/pklogrepository.h"
#include "./repositories/sitecommentrepository.h"
#include "./repositories/sitetrackerrepository.h"
#include "./repositories/graveyardrepository.h"
#include "./repositories/playerrepository.h"
#include "./include/spdlog/fmt/bundled/format.h"
#include "./include/spdlog/fmt/bundled/printf.h"

bool IS_IMP(CHAR_DATA *ch)
{
	if (get_trust(ch) == MAX_LEVEL)
		return true;

	return false;
}

float calculate_inflation()
{
	// total_gold is the Gold setting times the number of characters above level
	// 30 (update_db_gold), so it is zero on a server that has none yet, or with
	// the setting at zero. The division below is between two longs, which makes
	// that a trap and not an infinity: any price lookup -- buy, list, heal,
	// bounty -- ended the process. With nothing to measure against, prices are
	// not scaled. do_gold has always made the same test before the same sum,
	// and like it this takes a negative total, which only a negative setting
	// can produce and which used to scale prices below their base or below
	// zero, as nothing to measure against either.
	if (total_gold <= 0)
		return 1.00f;

	// TODO: this is an integer division, so the result is 1.0 until players
	// hold all of the world's gold and 4.0 from then on, never anything between.
	return 1.00f + 3.00f * (player_gold / total_gold);
}

void do_pswitch(CHAR_DATA *ch, char *argument)
{
	DESCRIPTOR_DATA *d;
	char name[MAX_STRING_LENGTH];
	CHAR_DATA *victim;

	argument = one_argument(argument, name);
	if (get_trust(ch) < MAX_LEVEL)
	{
		send_to_char("Huh?\n\r", ch);
		return;
	}

	if (name[0] == '\0' || argument[0] == '\0')
	{
		send_to_char("Syntax: pswitch <char> to load a player and switch into them\n\rpswitch end to return", ch);
		return;
	}

	name[0] = UPPER(name[0]);
	return;

	if (get_char_world(ch, name) != nullptr)
	{
		send_to_char("That character is already online!\n\r", ch);
		return;
	}

	d = new_descriptor();

	if (!load_char_obj(d, name))
	{
		send_to_char("No such character exists.\n\r", ch);
		return;
	}

	auto ploadSource = fmt::format("{}/{}{}", RIFT_PLAYER_DIR, name, ".plr");
	auto ploadDest = fmt::format("{}/pload.txt", RIFT_PLAYER_DIR);

	if (!CFileSystem::Copy(ploadSource, ploadDest))
		RS.Logger.Warn("Failed to copy [{}] to [{}]", ploadSource, ploadDest);

	victim = Deref(d->character);

	victim->desc = nullptr;
	char_list.push_front(std::unique_ptr<CHAR_DATA>(victim));
	victim->globalNode = char_list.begin();
	d->outsize = 2000;
	d->outbuf = new char[d->outsize];
	d->connected = CON_PLAYING;
	reset_char(victim);

	victim->pcdata->host = palloc_string("PLOAD");
}

void do_gold(CHAR_DATA *ch, char *argument)
{
	char buf[MSL];
	float gc;

	if (is_number(argument) && get_trust(ch) == MAX_LEVEL)
	{
		gold_constant = atoi(argument);
		total_gold = num_pfiles * gold_constant;
		act("Global gold constant rate is now set to $t.", ch, argument, nullptr, TO_CHAR);
		return;
	}

	act("Riftshadow Gold System", ch, nullptr, nullptr, TO_CHAR);
	act("----------------------", ch, nullptr, nullptr, TO_CHAR);

	sprintf(buf, "Total gold in world  : %ld (%d players)\n\r", total_gold, num_pfiles);
	send_to_char(buf, ch);

	sprintf(buf, "Gold held by players : %ld (%ldgp mobile held)\n\r", player_gold, total_gold - player_gold);
	send_to_char(buf, ch);

	if (total_gold > 0)
		gc = (1.00f + 3.00f * (player_gold / total_gold)) * 100.00f;
	else
		gc = 0.00f;

	sprintf(buf, "Global inflation rate: %.1f%% (gold constant %ld)\n\r", gc, gold_constant);
	send_to_char(buf, ch);
}

void do_clean(CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	send_to_char("Cleaning logins...\n\r", ch);
	send_to_char("Cleaning notes...\n\r", ch);
	send_to_char("Cleaning offerings...\n\r", ch);
	send_to_char("Cleaning pklogs...\n\r", ch);
	send_to_char("Autodeleting players...\n\r", ch);
	send_to_char("Comparing actual records in players vs pfiles..\n\r", ch);
	clean_mud();
	send_to_char("Done.\n", ch);
}

void clean_mud()
{
	char tbuf[MSL];
	DESCRIPTOR_DATA *d;

	// Bail if either persistent connection is down (clean_mud touches both the
	// `rift_core` players table via RS.Db and the `rift` prune tables via
	// RS.DbRift). Preserves the legacy connect-or-return guard without the
	// redundant per-call reconnect it used to do.
	if (!RS.Db.IsValid() || !RS.DbRift.IsValid())
	{
		RS.Logger.Error("clean_mud: database connection is not available.");
		return;
	}

	// 5184000 = one month

	auto logins = LoginRepository(RS.DbRift);
	auto removedLogins = logins.RemoveOlderThan(current_time - 5184000);
	if (removedLogins > 0)
		RS.Logger.Info("clean_mud: removed {} old logins.", removedLogins);

	auto notes = NoteRepository(RS.DbRift);
	auto removed = notes.RemoveOlderThan(current_time - 2592000);
	if (removed > 0)
		RS.Logger.Info("clean_mud: removed {} old notes.", removed);

	auto offerings = OfferingRepository(RS.DbRift);
	removed = offerings.RemoveOlderThan(current_time - 2592000);
	if (removed > 0)
		RS.Logger.Info("clean_mud: removed {} old offerings.", removed);

	auto pklogs = PkLogRepository(RS.DbRift);
	auto removedPklogs = pklogs.RemoveOlderThan(current_time - 5184000);
	if (removedPklogs > 0)
		RS.Logger.Info("clean_mud: removed {} old pklogs.", removedPklogs);

	auto players = PlayerRepository(RS.Db);

	// autodelete...
	auto inactiveNames = players.FindNamesInactiveSince(current_time - 2592000);

	if (!inactiveNames.empty())
	{
		d = new_descriptor();

		// Names are materialised up-front, so delete_char() below can safely
		// mutate the players table mid-loop (the legacy code iterated a live
		// RS.SQL cursor while delete_char clobbered it -- a latent bug).
		for (const auto &pname : inactiveNames)
		{
			strcpy(&tbuf[0], pname.c_str());

			if (!load_char_obj(d, tbuf))
			{
				free_char(Deref(d->character));
				continue;
			}

			CHAR_DATA *victim = Deref(d->character);

			// load_char_obj reported success, so it attached a character. Nothing
			// forces that here, and the branch above leaves by continue rather
			// than falling through, so this path is reached with nothing proven.
			if (victim == nullptr)
				continue;

			victim->desc = nullptr;

			if (victim->level >= 30)
				perm_death_log(victim, 4);

			delete_char(victim->true_name, true);
		}

		free_descriptor(d);
	}

	// compare db to pfiles
	auto allNames = players.FindAllNames();

	if (!allNames.empty())
	{
		d = new_descriptor();

		for (const auto &pname : allNames)
		{
			strcpy(&tbuf[0], pname.c_str());

			// This loop removes the database row of a player who has no file.
			// A file that is there and damaged is not no file: load_char_obj
			// will not read it and says so by answering false, and taking
			// that for "gone" would delete the row of somebody whose file
			// wants repairing. The row would not come back with the repair,
			// since saving only ever updates it.
			if (player_file_state(tbuf) == PlayerFileState::Damaged)
			{
				RS.Logger.Warn("clean: player file for {} is incomplete; its record is kept.", pname);
				continue;
			}

			if (!load_char_obj(d, tbuf))
			{
				players.RemoveByName(pname);
				RS.Logger.Info("Deleting player...");
			}

			free_char(Deref(d->character));
		}

		free_descriptor(d);
	}
}

void do_listoffer(CHAR_DATA *ch, char *argument)
{
	char buf[MSL], result[200], arg1[MSL], arg2[MSL];
	bool found = false;
	int status, i = 1, argnum;
	long ttime;

	auto offerings = OfferingRepository(RS.DbRift);

	if (!str_cmp(argument, "auto"))
	{
		if (offerings.FindUnviewedByDeity(ch->true_name).empty())
			return;

		send_to_char("You have unviewed offerings in your shrine.\n\r", ch);
		return;
	}

	auto offers = offerings.FindByDeity(ch->true_name);

	if (strstr(argument, "accept") || strstr(argument, "reject"))
	{
		argument = one_argument(argument, arg1);
		argument = one_argument(argument, arg2);
		argnum = atoi(arg2);

		for (auto &offer : offers)
		{
			if (i++ < argnum || argnum < 1)
				continue;

			if (!str_cmp(arg1, "reject"))
				status = 1;
			else
				status = 2;

			offerings.SetStatus(offer.id, status);

			auto buffer = fmt::format("{}'s offering has been {}ed.\n\r", offer.player, arg1); //TODO: change the rest of the sprintf calls to format
			send_to_char(buffer.c_str(), ch);

			found = true;
			break;
		}

		if (!found)
			send_to_char("That offering wasn't found.\n\r", ch);

		return;
	}

	if (is_number(argument))
	{
		argnum = atoi(argument);
		for (auto &offer : offers)
		{
			if (i++ < argnum || argnum < 1)
				continue;

			status = offer.status;
			ttime = (long)offer.time;

			strftime(result, 200, "%a %b %d, %l:%M%P", localtime(&ttime));
			sprintf(buf, "Offering %d:\n\rFrom: %s\n\rTime: %s\n\rStatus: %s\n\rOffering is %s (Vnum %d)\n\r",
				argnum,
				offer.player.c_str(),
				result,
				status == 0 ? "New" : status == 1 ? "Rejected" : status == 2 ? "Approved" : "",
				offer.offeringshort.c_str(),
				offer.offeringvnum);
			send_to_char(buf, ch);

			found = true;
			break;
		}

		if (!found)
			send_to_char("You have no offerings by that number.\n\r", ch);

		return;
	}

	send_to_char("Offering listing:\n\r", ch);

	for (auto &offer : offers)
	{
		status = offer.status;
		sprintf(buf, "[%3i%c]  %s offered %s\n\r", i++, status == 0 ? 'N' : status == 1 ? 'R' : status == 2 ? 'A' : ' ', offer.player.c_str(), offer.offeringshort.c_str());
		send_to_char(buf, ch);
		found = true;
	}

	if (!found)
		send_to_char("There are currently no offerings to you.\n\r", ch);

	send_to_char("Use listoffer <number> to view an offering, and listoffer accept/reject <number> to accept it or not.\n\r", ch);
}

void do_offer(CHAR_DATA *ch, char *argument)
{
	OBJ_DATA *obj, *altar;
	int status;

	auto offerings = OfferingRepository(RS.DbRift);

	// status: 0 unread 1 rejected 2 accepted
	altar = nullptr;

	for (auto &owned : object_list)
	{
		if (owned->in_room && owned->item_type == ITEM_ALTAR && owned->in_room == ch->in_room)
		{
			altar = owned.get();
			break;
		}
	}

	if (!altar || !altar->in_room->owner || !str_cmp(altar->in_room->owner, ""))
	{
		send_to_char("There's no altar here.\n\r", ch);
		return;
	}

	if (!str_cmp(argument, ""))
	{
		auto latest = offerings.FindLatestByDeityAndPlayer(altar->in_room->owner, ch->true_name);

		if (latest.empty())
		{
			send_to_char("You find no signs of any offerings you may have made.\n\r", ch);
			return;
		}

		status = latest[0].status;
		if (status == 2)
		{
			send_to_char("Your offering seems to have been accepted.\n\r", ch);
			return;
		}

		if (status == 1)
		{
			send_to_char("The other offerings that were here have been accepted, but yours has been left untouched.\n\r", ch);
			return;
		}

		if (status == 0)
		{
			send_to_char("The pile of offerings doesn't appear to have been disturbed since your last visit.\n\r", ch);
			return;
		}
	}

	obj = get_obj_carry(ch, argument, ch);

	if (!obj)
	{
		send_to_char("You don't have that item.\n\r", ch);
		return;
	}

	if (!can_drop_obj(ch, obj))
	{
		send_to_char("You can't let go of it.\n\r", ch);
		return;
	}

	Offering offering;
	offering.deity = altar->in_room->owner;
	offering.offeringvnum = obj->pIndexData->vnum;
	offering.offeringshort = obj->short_descr;
	offering.player = ch->true_name;
	offering.status = 0;
	offering.time = current_time;
	offerings.Add(offering);

	act("You place $p on $P, offering it to your deity.", ch, obj, altar, TO_CHAR);
	act("$n places $s offering of $p on $P.", ch, obj, altar, TO_ROOM);

	extract_obj(obj);
}

void do_sitetrack(CHAR_DATA *ch, char *argument)
{
	BUFFER buffer;
	char buf[MSL], arg1[MSL], arg2[MSL], query[MSL];
	int results = 0;

	if (is_npc(ch))
		return;

	auto sites = SiteTrackerRepository(RS.DbRift);

	if (!strcmp(argument, ""))
	{
		auto comments = SiteCommentRepository(RS.DbRift);

		buffer.add("ID #     Site                       Denials    Comments\n\r");

		for (const auto &site : sites.FindAll())
		{
			sprintf(buf, "%4d     %-26s %-10d %d\n\r",
				site.site_id, site.site_name.c_str(), site.denials,
				comments.CountBySite(site.site_id));
			buffer.add(buf);
		}

		buffer.add("Use sitetrack <id> to view more details.\n\r");
		buffer.add("Use sitetrack comment <id> to enter a comment on the given site.\n\r");
		buffer.add("Use sitetrack add <site IP, i.e. aol.com>.  Use numeric IP ONLY if it's unresolvable.\n\r");

		if (get_trust(ch) >= 58)
			buffer.add("Use sitetrack delcomment <comment id> to delete a comment, and sitetrack delsite <site id> to delete a site.\n\r");

		page_to_char(buffer.str(), ch);
		return;
	}

	argument = one_argument(argument, arg1);
	argument = one_argument(argument, arg2);

	if (!str_cmp(arg1, "add"))
	{
		if (!strcmp(arg2, ""))
		{
			send_to_char("You must specify the site you wish to add.\n\r", ch);
			return;
		}

		SiteTracker site;
		site.site_name = arg2;
		sites.Add(site);

		auto listing = fmt::format("A new site ({}) was added to the IP listings.  You should add a comment now explaining why it was added.\n\r", arg2);

		send_to_char(listing.c_str(), ch);
		return;
	}

	if (!str_cmp(arg1, "comment"))
	{
		if (!strcmp(arg2, "") || !is_number(arg2))
			return;

		ch->pcdata->entered_text = palloc_string("");
		ch->pcdata->helpid = atoi(arg2);
		enter_text(ch, comment_end_fun);

		return;
	}

	if (!str_cmp(arg1, "delcomment") && get_trust(ch) >= 58)
	{
		auto comments = SiteCommentRepository(RS.DbRift);
		auto deleted = comments.Remove(atoi(arg2));
		if (deleted > 0)
			RS.Logger.Info("Deleted {} site comments with id [{}]", deleted, arg2);

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (!str_cmp(arg1, "delsite") && get_trust(ch) >= 58)
	{
		sites.Remove(atoi(arg2));

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (is_number(arg1))
	{
		auto found = sites.FindById(atoi(arg1));

		if (found.empty())
		{
			send_to_char("Invalid ID number.\n\r", ch);
			return;
		}

		const auto &site = found.front();

		sprintf(buf, "Viewing %s (id %d).\n\r", site.site_name.c_str(), site.site_id);
		send_to_char(buf, ch);

		sprintf(buf, "%d players from this site have been denied.", site.denials);
		send_to_char(buf, ch);

		send_to_char("Comments:\n\r", ch);

		auto comments = SiteCommentRepository(RS.DbRift);
		auto siteComments = comments.FindBySite(site.site_id);
		buf[0] = '\r';

		for (const auto &comment : siteComments)
		{
			sprintf(buf, "Added by %s on %s (CID #%d):\n\r%s",
				comment.comment_name.c_str(), comment.comment_date.c_str(),
				comment.comment_id, comment.comment.c_str());
			buffer.add(buf);
		}

		if (buf[0] == '\r')
			buffer.add("(No comments)\n\r");

		if (get_trust(ch) >= 56)
		{
			buffer.add("Players from site:\n\r");

			auto logins = LoginRepository(RS.DbRift);
			auto siteNames = logins.FindDistinctNamesBySite(site.site_name);
			buf[0] = '\0';

			for (const auto &siteName : siteNames)
			{
				sprintf(query, "%-12s", siteName.c_str());
				strcat(buf, query);

				if (++results % 5 == 0)
					strcat(buf, "\n\r");
				else
					strcat(buf, " ");
			}

			if (results && results % 5)
				strcat(buf, "\n\r");
			if (!results)
				sprintf(buf, "(No players)\n\r");

			buffer.add(buf);
		}

		page_to_char(buffer.str(), ch);
	}
}

void comment_end_fun(CHAR_DATA *ch, char *argument)
{
	char buf[MSL];

	// The body is now a bound parameter, so the legacy double-quote guard (which
	// only existed because the comment was interpolated into a double-quoted SQL
	// literal) is gone along with the escape_string call.
	SiteComment comment;
	comment.site_id = ch->pcdata->helpid;
	comment.comment_name = ch->true_name;
	comment.comment_date = log_time();
	comment.comment = argument;

	auto comments = SiteCommentRepository(RS.DbRift);
	auto added = comments.Add(comment);

	if (!added)
	{
		send_to_char("There was an error adding your comment.  Please try again later.\n\r", ch);
	}
	else
	{
		sprintf(buf, "Your comment was added.  Use sitetrack %d to view your comments.\n\r", ch->pcdata->helpid);
		send_to_char(buf, ch);
	}

	ch->pcdata->entered_text[0] = '\0';
}

void show_database_info(CHAR_DATA *ch, char *argument)
{
	char buf[MSL];

	auto players = PlayerRepository(RS.Db);
	auto found = players.FindByName(argument);

	if (found.empty())
	{
		send_to_char("  No database entry for player found.\n\r", ch);
		return;
	}

	const Player &player = found[0];
	int totalLogins = player.noc_logins + player.c_logins;

	if (totalLogins > 0) // caballed
	{
		float lpercent = (float)player.c_logins / totalLogins * 100;

		sprintf(buf, "  Power: %0.2f%% (%d/%d)", lpercent, player.c_logins, totalLogins);
		send_to_char(buf, ch);

		float gameWide = players.AverageCabalPowerPercent();
		float cabalWide = players.AverageCabalPowerPercent(player.cabal);

		sprintf(buf, " [Game-wide: %0.2f%%, Cabal-wide: %0.2f%%]\n\r", gameWide, cabalWide);
		send_to_char(buf, ch);
	}
}

void do_demo(CHAR_DATA *ch, [[maybe_unused]] char *name)
{
	FILE *fp;
	char tempbuf[MSL], buf[MSL];
	int i = 0, r = 0, j;
	OBJ_INDEX_DATA *pIndex;

	for (j = 0; j < 32000; j++)
	{
		pIndex = get_obj_index(j);

		if (pIndex && pIndex->limtotal > 0)
		{
			i += pIndex->limtotal - pIndex->limcount;
			r += pIndex->limcount;
		}
	}

	sprintf(buf, "There are currently %i limited items in the game (%i on players).\n\r", i, r);
	send_to_char(buf, ch);
	return;

	fp = fopen(DEMO_LOG_FILE, "r");
	if (!fp)
	{
		send_to_char("Error opening demographics.\n\r", ch);
		return;
	}

	buf[0] = '\0';

	while (fgets(tempbuf, 300, fp))
	{
		send_to_char(tempbuf, ch);
	}

	fclose(fp);
}

void delete_char(char *name, bool save_pfile)
{
	name = capitalize(name);

	// whack their pfile.. or maybe just move it to dead_char
	auto pfilePath = fmt::format("{}/{}.plr", RIFT_PLAYER_DIR, name);

	if (save_pfile)
	{
		auto deadPath = fmt::format("{}/dead_char/{}.plr", RIFT_PLAYER_DIR, name);
		if (!CFileSystem::Move(pfilePath, deadPath))
			RS.Logger.Warn("Failed to move [{}] to [{}]", pfilePath, deadPath);
	}
	else
	{
		if (!CFileSystem::Remove(pfilePath))
			RS.Logger.Warn("Failed to remove [{}]", pfilePath);
	}

	auto players = PlayerRepository(RS.Db);
	auto removed = players.RemoveByName(name);
	if (removed > 0)
		RS.Logger.Info("Removed player [{}]", name);

	auto pklogs = PkLogRepository(RS.DbRift);
	removed = pklogs.RemoveByKiller(name);
	if (removed > 0)
		RS.Logger.Info("Removed {} pklog records for [{}]", removed, name);

	auto thefts = TheftRepository(RS.Db);
	removed = thefts.RemoveByChar(name);
	if (removed > 0)
		RS.Logger.Info("Removed {} theft records for [{}]", removed, name);

	auto offerings = OfferingRepository(RS.DbRift);
	removed = offerings.RemoveByPlayer(name);
	if (removed > 0)
		RS.Logger.Info("Removed {} offerings for [{}]", removed, name);

	auto logins = LoginRepository(RS.DbRift);
	removed = logins.RemoveByName(name);
	if (removed > 0)
		RS.Logger.Info("Removed {} login records for [{}]", removed, name);

	auto inductions = InductionRepository(RS.DbRift);
	inductions.RemoveByChar(name);
	if (removed > 0)
		RS.Logger.Info("Removed {} induction records for [{}]", removed, name);
}

void enter_text(CHAR_DATA *ch, DO_FUN *end_fun)
{
	if (is_npc(ch))
		return;

	ch->pcdata->entering_text = true;
	ch->pcdata->end_fun = end_fun;

	send_to_char("Entering text editing mode.\n\r", ch);
	send_to_char("Type 'finish' to quit and save changes, 'exit' to quit without saving changes, 'backline' to delete the last\n\r", ch);
	send_to_char("line entered, 'show' to show existing lines, and anything else to add it to the existing text.\n\r",  ch);

	if (ch->pcdata->entered_text != nullptr && ch->pcdata->entered_text[0] != '\0')
	{
		send_to_char("Current text:\n\r", ch);
		send_to_char(ch->pcdata->entered_text, ch);
		return;
	}
}

std::string log_time(void)
{
	char result[200];
	strftime(result, 200, "%m/%d/%Y %l:%M%P", localtime(&current_time));
	return result;
}

void plug_graveyard(CHAR_DATA *ch, int type)
{
	int minlevel = 30, day, i;

	// TODO: Left the message building code here for now in case we decide to reviive posting to the forum or elsewhere.

	if (ch->level < minlevel)
		return;

	day = time_info.day + 1;

	std::string suf;
	if (day > 4 && day < 20)
		suf = "th";
	else if (day % 10 == 1)
		suf = "st";
	else if (day % 10 == 2)
		suf = "nd";
	else if (day % 10 == 3)
		suf = "rd";
	else
		suf = "th";

	std::string message_date = fmt::sprintf("On the Day %s, %d%s of the Month %s, in the Year %d,",
		day_name[day % 6],
		day,
		suf,
		month_name[time_info.month],
		time_info.year);

	std::string type_death, message_death;
	if (type == 1)
	{
		type_death = "DEL";
		message_death = fmt::sprintf("took %s own life.", (ch->sex == SEX_FEMALE) ? "her" : "his");
	}
	else if (type == 2)
	{
		type_death = "CON";
		message_death = "perished in battle.";
	}
	else if (type == 3)
	{
		type_death = "AGE";
		message_death = "perished of old age.";
	}
	else
	{
		type_death = "AUTO";
		message_death = fmt::sprintf("perished in %s sleep.", (ch->sex == SEX_FEMALE) ? "her" : "his");
	}

	auto strf_time = [](const char *format) {
		char buf[64];
		strftime(buf, sizeof(buf), format, localtime(&current_time));
		return std::string(buf);
	};

	std::string month = strf_time("%m");
	std::string dom = strf_time("%d");
	std::string time_str = strf_time("%H:%M:%S");
	std::string ntime = strf_time("%H%M%S");
	std::string year = strf_time("%Y");

	// TODO: Possibly add this back in if we decide to keep the forum posting functionality.
	//  For now, it's commented out because the forum database is non-existent. If revived,
	//  this must go through the ORM (a repository on RS.DbRift), not the deleted raw
	//  one_fquery/open_fconn helpers.
	// qrow = <select max(zthreadid) from gabe20010201051916 via the forum repository>

	// if (qrow[0] != nullptr)
	// {
	// 	stid = fmt::sprintf("%15.0f", (float)(atoi(qrow[0]) + 1));
	// 	std::replace(stid.begin(), stid.end(), ' ', '0');
	// }
	// else
	// {
		std::string stid = "000000000000000";
	//}

	std::string cur_date = fmt::sprintf("%s/%s/%s %s", month, dom, year, time_str);
	std::string unique = fmt::sprintf("%s%s%s%s", year, month, dom, ntime);
	std::string name = fmt::sprintf("(%s) %s%s", type_death, (const char *)ch->true_name, ch->pcdata->title);
	if (ch->pcdata->extitle != nullptr)
		name += ch->pcdata->extitle;

	/* Message */
	std::string align;
	if (ch->alignment == 1000)
		align = "Good";
	else if (ch->alignment == 0)
		align = "Neutral";
	else
		align = "Evil";

	std::string ethos;
	if (ch->pcdata->ethos == 1000)
		ethos = "Lawful";
	else if (ch->pcdata->ethos == 0)
		ethos = "Neutral";
	else
		ethos = "Chaotic";

	std::string message = fmt::sprintf("%s %s %s\n\r%s%s",
		message_date, (const char *)ch->true_name, message_death, (const char *)ch->true_name, ch->pcdata->title);

	if (ch->pcdata->extitle != nullptr)
		message += ch->pcdata->extitle;

	message += fmt::sprintf("\rLevel: %d\rAge: %d %s years old, born in the Caelumaedani year %d.\rHours: %d\rRace: %s\rSex: %s\rClass: %s\r",
		ch->level,
		get_age(ch),
		pc_race_table[ch->race].race_time,
		ch->pcdata->birth_date,
		get_hours(ch),
		race_table[ch->race].name,
		sex_table[static_cast<int>(ch->sex)].name,
		ch->Class()->name.c_str());

	if (ch->Class()->GetIndex() == CLASS_WARRIOR)
	{
		message += "Style Specializations: ";

		for (i = 1; i < MAX_STYLE; i++)
		{
			if (IS_SET(ch->pcdata->styles, style_table[i].bit))
			{
				message += fmt::sprintf("%s ", style_table[i].name);
			}
		}

		message += "\r";
	}
	else if (ch->Class()->GetIndex() == CLASS_SORCERER)
	{
		message += fmt::sprintf("%s's major elemental focus was %s and %s para-elemental focus was %s.\r",
			(const char *)ch->true_name,
			sphere_table[ch->pcdata->ele_major].name,
			(ch->sex == SEX_FEMALE) ? "her" : "his",
			sphere_table[ch->pcdata->ele_para].name);
	}

	message += fmt::sprintf("Alignment: %s\rEthos: %s", align, ethos);

	if (ch->cabal)
	{
		message += fmt::sprintf("\rCabal: %s, %s", cabal_table[ch->cabal].who_name, cabal_table[ch->cabal].long_name);
		if (ch->cabal == CABAL_HORDE && ch->pcdata->tribe)
			message += fmt::sprintf(", of the %s Tribe", palloc_string(capitalize(tribe_table[ch->pcdata->tribe].name)));
	}

	if ((ch->pcdata->frags[PK_KILLS] + ch->pcdata->fragged) > 0)
		message += fmt::sprintf("\rPK Ratio: %.2f%%", (double)(ch->pcdata->frags[PK_KILLS] * 100 / (ch->pcdata->frags[PK_KILLS] + ch->pcdata->fragged)));
	else
		message += "\rPK Ratio: 0%";

	Graveyard grave;
	grave.Pname = ch->true_name;
	grave.Pfrags = ch->pcdata->frags[PK_KILLS];
	grave.Pfgood = ch->pcdata->frags[PK_GOOD];
	grave.Pfneutral = ch->pcdata->frags[PK_NEUTRAL];
	grave.Pfevil = ch->pcdata->frags[PK_EVIL];
	grave.Pfdeaths = ch->pcdata->fragged;
	grave.Pmdeaths = ch->pcdata->killed[MOB_KILLED];
	grave.Phours = get_hours(ch);

	auto graveyard = GraveyardRepository(RS.DbRift);
	auto added = graveyard.Add(grave);
	if (!added)
	{
		RS.Logger.Warn("Failed to add graveyard record for [{}]", ch->true_name);
	}

	// TODO: Possibly add this back in if we decide to keep the forum posting functionality.
	//  For now, it's commented out because the forum database is non-existent. If revived,
	//  this insert must go through the repositories, not the deleted raw
	//  one_fquery/open_fconn helpers.
	// auto buf = fmt::sprintf(
	// 		"insert into gabe20010201051916(zposter,zposter_email,zsubject,zmessage,zdatetime,zaddress,zunique,"
	// 		"zthreadid,zdelete,zmod) values('Death_Wizard','immortals@riftshadow.com','%s','%s',"
	// 		"'%s','localhost',%s,'%s',0,'Death_Wizard')",
	// 		name, message, cur_date, unique, stid);
}

void do_pktrack(CHAR_DATA *ch, char *argument)
{
	char arg1[MSL], buf[MSL];
	int i = 0;

	if (!str_cmp(argument, ""))
	{
		send_to_char("Syntax: pktrack <wins/losses/all/date/location> <value>\n\r", ch);
		return;
	}

	argument = one_argument(argument, arg1);

	PkLogField field;
	if (!str_cmp(arg1, "wins"))
		field = PkLogField::Killer;
	else if (!str_cmp(arg1, "losses"))
		field = PkLogField::Victim;
	else if (!str_cmp(arg1, "all"))
		field = PkLogField::KillerOrVictim;
	else if (!str_cmp(arg1, "date"))
		field = PkLogField::Date;
	else if (!str_cmp(arg1, "location"))
		field = PkLogField::Room;
	else
	{
		send_to_char("Invalid option.\n\r", ch);
		return;
	}

	auto pklogs = PkLogRepository(RS.DbRift);
	auto results = pklogs.Search(field, argument);

	if (results.empty())
	{
		send_to_char("No matching results found.\n\r", ch);
		return;
	}

	BUFFER buffer;
	for (auto &pklog : results)
	{
		sprintf(buf, "%3d) %s(%s) killed %s(%s) at %s on %s\n\r",
			++i,
			pklog.killer.c_str(),
			cabal_table[pklog.killercabal].name,
			pklog.victim.c_str(),
			cabal_table[pklog.victimcabal].name,
			pklog.room.c_str(),
			pklog.date.c_str());

		buffer.add(buf);
	}

	page_to_char(buffer.str(), ch);
}

bool trusts(CHAR_DATA *ch, CHAR_DATA *victim)
{
	if (is_npc(ch))
		return false;

	if (is_npc(victim))
	{
		if (is_affected_by(victim, AFF_CHARM) && Deref(victim->master) == ch)
			return true;
		else
			return false;
	}

	if (ch == victim)
		return true;

	if (IS_SET(victim->pcdata->trust, TRUST_CABAL) && is_same_cabal(ch, victim))
		return true;

	if (IS_SET(victim->pcdata->trust, TRUST_GROUP) && is_same_group(ch, victim))
		return true;

	if (Deref(victim->pcdata->trusting) == ch)
		return true;

	return false;
}

void mob_recho(CHAR_DATA *ch, char *argument)
{
	if (argument[0] == '\0')
	{
		return;
	}

	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		CHAR_DATA *wch = Deref(d->character);

		if (wch == nullptr)
			continue;

		if (d->connected == CON_PLAYING
			&& wch->in_room == ch->in_room
			&& is_awake(wch)
			&& wch != ch)
		{
			if (get_trust(wch) >= 55)
				send_to_char("local mob> ", wch);

			send_to_char(argument, wch);
			send_to_char("\n\r", wch);
		}
	}
}

void area_echo(CHAR_DATA *ch, char *echo)
{
	char buffer[MAX_STRING_LENGTH * 2];

	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		CHAR_DATA *wch = Deref(d->character);

		if (wch == nullptr)
			continue;

		if (d->connected == CON_PLAYING
			&& wch->in_room != nullptr
			&& ch->in_room != nullptr
			&& wch->in_room->area == ch->in_room->area)
		{
			colorconv(buffer, echo, wch);
			send_to_char(buffer, wch);
			send_to_char("\n\r", wch);
		}
	}
}

void rarea_echo(ROOM_INDEX_DATA *room, char *echo)
{
	char buffer[MAX_STRING_LENGTH * 2];

	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		CHAR_DATA *wch = Deref(d->character);

		if (wch == nullptr)
			continue;

		if (d->connected == CON_PLAYING
			&& wch->in_room != nullptr
			&& room != nullptr
			&& wch->in_room->area == room->area)
		{
			colorconv(buffer, echo, wch);
			send_to_char(buffer, wch);
			send_to_char("\n\r", wch);
		}
	}
}

void outdoors_echo(AREA_DATA *area, char *echo)
{
	char buffer[MSL * 2];

	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		CHAR_DATA *wch = Deref(d->character);

		if (wch == nullptr)
			continue;

		if (d->connected == CON_PLAYING
			&& wch->in_room != nullptr
			&& area != nullptr
			&& wch->in_room->area == area
			&& wch->in_room->sector_type != SECT_INSIDE
			&& wch->in_room->sector_type != SECT_UNDERWATER
			&& is_awake(wch)
			&& !IS_SET(wch->in_room->room_flags, ROOM_INDOORS))
		{
			colorconv(buffer, echo, wch);
			send_to_char(buffer, wch);
			send_to_char("\n\r", wch);
		}
	}
}

bool check_volley(CHAR_DATA *ch, CHAR_DATA *victim)
{
	int skill, chance;
	// CH is caster of offensive spell, victim is victim
	return false;

	if (!ch || !victim)
		return false;

	skill = get_skill(victim, gsn_volley);

	if (!skill || Deref(victim->fighting) || !is_awake(victim) || victim == ch)
		return false;

	if (get_trust(victim) == MAX_LEVEL)
		return true;

	chance = (int)((float)skill * .6);
	chance -= get_curr_stat(ch, STAT_INT);
	chance += get_curr_stat(victim, STAT_INT);

	if (number_percent() < chance)
		return true;

	return false;
}

char *get_char_color(CHAR_DATA *ch, char *event)
{
	int i = get_event_number(event);

	if (IS_SET(ch->comm, COMM_LOTS_O_COLOR))
		return color_table[number_range(0, MAX_COLORS - 1)].color_ascii;

	DESCRIPTOR_DATA *connection = Deref(ch->desc);

	if (connection != nullptr && Deref(connection->original) != nullptr)
		ch = Deref(connection->original);

	if (is_npc(ch))
		return "";

	if (!IS_SET(ch->comm, COMM_ANSI))
		return "";

	if (i >= 0)
		return color_name_to_ascii(ch->pcdata->color_scheme[i]);

	for (i = 0; i < MAX_COLORS; i++)
	{
		if (!str_cmp(event, color_table[i].color_name))
			return color_table[i].color_ascii;
	}

	return "";
}

int get_event_number(char *name)
{
	for (int i = 0; i < MAX_EVENTS; i++)
	{
		if (!str_cmp(name, color_event[i].event_name))
			return i;
	}

	return -1;
}

char *get_color_name(char *name)
{
	for (int i = 0; i < MAX_COLORS; i++)
	{
		if (!str_prefix(name, color_table[i].color_name))
		{
			return color_table[i].color_name;
		}
	}

	return nullptr;
}

char *color_name_to_ascii(char *name)
{
	if (!strcmp(name, ""))
		return nullptr;

	for (int i = 0; i < MAX_COLORS; i++)
	{
		if (!str_cmp(name, color_table[i].color_name))
		{
			return color_table[i].color_ascii;
		}
	}

	return nullptr;
}

char *END_COLOR(CHAR_DATA *ch)
{
	if (IS_SET(ch->comm, COMM_LOTS_O_COLOR))
		return color_table[number_range(0, MAX_COLORS - 1)].color_ascii;

	DESCRIPTOR_DATA *connection = Deref(ch->desc);

	if (connection != nullptr && Deref(connection->original) != nullptr)
	{
		if (IS_SET(Deref(connection->original)->comm, COMM_ANSI))
			return "\x01B[0m";
		else
			return "";
	}
	else
	{
		if (IS_SET(ch->comm, COMM_ANSI))
			return "\x01B[0m";
		else
			return "";
	}
	return "";
}

void ADD_WAIT_STATE(CHAR_DATA *ch, int npulse)
{
	if (!ch)
		return;

	WAIT_STATE(ch, ch->wait + npulse);
	return;
}

void WAIT_STATE(CHAR_DATA *ch, int npulse)
{
	ROOM_AFFECT_DATA *raf;
	int wait = npulse;

	if (!ch)
		return;
	if (!is_npc(ch) && ch->pcdata->energy_state == -4)
	{
		wait *= 2;
	}

	if (ch->in_room && is_affected_room(ch->in_room, gsn_gravity_well))
	{
		raf = affect_find_room(ch->in_room->affected, gsn_gravity_well);

		if (ch == Deref(raf->owner))
			wait += PULSE_VIOLENCE;
	}

	if (get_trust(ch) == MAX_LEVEL)
		wait = 0;

	ch->wait = std::max((int)ch->wait, wait);
}

void LAG_CHAR(CHAR_DATA *ch, int npulse)
{
	int wait = npulse;

	if (!ch)
		return;

	if (get_trust(ch) == MAX_LEVEL)
		wait = 0;

	if (is_affected(ch, gsn_tower_of_fortitude))
		wait -= PULSE_VIOLENCE;

	if (wait < 0)
		wait = 0;

	ch->wait = std::max((int)ch->wait, wait);
}

void bounty_log(char *string)
{
	FILE *fp;
	char *strtime;

	strtime = ctime(&current_time);
	strtime[strlen(strtime) - 1] = '\0';

	fp = fopen(BOUNTY_LOG_FILE, "a");
	if (fp != nullptr)
	{
		fprintf(fp, "%s :: %s\n", strtime, string);
		fclose(fp);
	}
}

void do_credits(CHAR_DATA *ch, char *argument)
{
	// buf and buf2 are the size of an input line because one_argument fills
	// them: it copies a word of any length, and a word can be the whole line.
	// They were 500 bytes each. buf3 only ever holds a line this function
	// formats itself.
	char buf[MAX_INPUT_LENGTH], buf2[MAX_INPUT_LENGTH], buf3[500];
	CHAR_DATA *victim;
	int i = 0;

	if (is_npc(ch))
		return;

	if (!ch->pcdata->bounty_credits && ch->cabal != CABAL_BOUNTY && !is_immortal(ch))
	{
		send_to_char("You are not in that cabal.\n\r", ch);
		return;
	}

	if (is_immortal(ch) && str_cmp(argument, ""))
	{
		argument = one_argument(argument, buf);
		argument = one_argument(argument, buf2);
		victim = get_char_world(ch, buf);

		if (!victim)
		{
			send_to_char("They aren't here.\n\r", ch);
			return;
		}

		if (is_npc(victim))
		{
			send_to_char("Mobs have no bounty credits.\n\r", ch);
			return;
		}

		if (buf2[0] == '\0')
		{
			sprintf(buf3, "%s has %i bounty credits.\n\r", victim->name, victim->pcdata->bounty_credits);
			send_to_char(buf3, ch);
			return;
		}

		if (is_number(buf2))
		{
			victim->pcdata->bounty_credits = atoi(buf2);
			sprintf(buf3, "%s now has %i bounty credits.\n\r", victim->name, victim->pcdata->bounty_credits);
			send_to_char(buf3, ch);
			return;
		}
	}

	for (i = 0; i < MAX_BOUNTY; i++)
	{
		sprintf(buf, "%-15s - %i\n\r", capitalize(bounty_table[i].rank_name), bounty_table[i].credits_required);
		send_to_char(buf, ch);
	}

	sprintf(buf2, "You have %i bounty credits.\n\r", ch->pcdata->bounty_credits);
	send_to_char(buf2, ch);
}

void bounty_credit(CHAR_DATA *ch, int credit)
{
	char buf[300], buf2[300], blog[500];
	int i;

	if (is_npc(ch))
		return;

	// Read after the test above, not in the declarations before it.
	int old_credit = ch->pcdata->bounty_credits;

	sprintf(buf, "You receive %i bounty credits for your kill!\n\r", credit);
	send_to_char(buf, ch);
	ch->pcdata->bounty_credits += credit;

	for (i = 1; i < MAX_BOUNTY; i++)
	{
		if (ch->pcdata->bounty_credits >= bounty_table[i].credits_required
			&& old_credit < bounty_table[i].credits_required)
		{
			sprintf(buf, "You gain a title within the Bounty Guild, advancing to %s!\n\r", bounty_table[i].rank_extitle);
			send_to_char(buf, ch);

			sprintf(buf2, ", %s", bounty_table[i].rank_extitle);
			set_extitle(ch, buf2);

			sprintf(buf2, "%s has advanced to the position of %s.", ch->name, bounty_table[i].rank_extitle);
			bounty_cb(buf2);

			sprintf(blog, "%s advances to %s.", ch->name, bounty_table[i].rank_extitle);
			bounty_log(blog);

			ch->pcdata->cabal_level++;
			update_cskills(ch);
		}
	}
}

void bounty_cb(char *string)
{
	CHAR_DATA *guardian = get_cabal_guardian(CABAL_BOUNTY);

	if (guardian)
		do_cb(guardian, string);
}

void do_topbounties(CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	int i, pnum = 0, plus = 0;
	char buf[MAX_STRING_LENGTH];
	return;

	send_to_char("      The Top Ten Most Wanted:\n\r", ch);

	auto bounty_size = std::min(MAX_TOP_BOUNTY_SHOWN + 1, static_cast<int>(std::size(top_bounty_value)));
	for (i = 0; i < bounty_size; i++)
	{
		if (top_bounty_value[i])
		{
			if (i > 0 && top_bounty_value[i] == top_bounty_value[i - 1])
			{
				pnum--;
				plus++;
			}
			else
			{
				pnum += plus;
				plus = 0;
			}

			sprintf(buf, "%2i) %-15s %11d gold\n\r", pnum + 1, top_bounty_name[i], (int)top_bounty_value[i]);
			send_to_char(buf, ch);
		}

		pnum++;
	}
}

void do_bounty(CHAR_DATA *ch, char *argument)
{
	CHAR_DATA *victim;
	char arg1[MAX_STRING_LENGTH], arg2[MAX_STRING_LENGTH], tempstr[50], buf[200], buf2[200];
	int amount;
	float famount;

	argument = one_argument(argument, arg1);
	argument = one_argument(argument, arg2);

	if (check_horde(ch))
	{
		send_to_char("Only the weak let others hunt for them!\n\r", ch);
		return;
	}

	if (arg1[0] == '\0' || arg2[0] == '\0' || (!is_number(arg2) && !is_immortal(ch)))
	{
		send_to_char("Syntax:   bounty <character> <amount>\n\r", ch);
		send_to_char("Places a bounty of the specified amount on the life of the specified character.\n\r", ch);

		if (is_immortal(ch))
		{
			send_to_char("          bounty <character> <clear>\n\r", ch);
			send_to_char("Clears the bounty on the specified character.\n\r", ch);
		}

		return;
	}

	victim = get_char_world(ch, arg1);

	if (!victim)
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if (is_npc(victim)
		|| ch->cabal == CABAL_BOUNTY
		|| ((is_immortal(victim) || is_heroimm(victim)) && !is_immortal(ch)))
	{
		send_to_char("You can't do that.\n\r", ch);
		return;
	}

	if (!is_number(arg2) && is_immortal(ch) && !str_cmp(arg2, "clear"))
	{
		sprintf(tempstr, "%ld", victim->pcdata->bounty);
		act("The bounty on $N's head has been cleared. (formerly $t gold)", ch, tempstr, victim, TO_CHAR);
		victim->pcdata->bounty = 0;
		return;
	}

	if (victim->bounty_timer > 0)
	{
		send_to_char("Your bounty offer has been rejected by Dargor.\n\r", ch);
		return;
	}

	if (!is_number(arg2))
	{
		send_to_char("Invalid amount.\n\r", ch);
		return;
	}

	amount = atoi(arg2);

	if (amount < 1000)
	{
		send_to_char("You must place a bounty of at least 1000 gold coins.\n\r", ch);
		return;
	}

	if (amount > ch->gold)
	{
		send_to_char("You don't have enough money.\n\r", ch);
		return;
	}

	if (victim == ch && !is_immortal(ch))
	{
		send_to_char("Desperate for attention?\n\r", ch);
		return;
	}

	famount = amount / std::max(calculate_inflation() - 1, (float)1);
	victim->pcdata->bounty += (int)famount;
	ch->gold -= amount;

	act("You give the Guild a bounty of $t gold to place on $N's head.", ch, arg2, victim, TO_CHAR);

	sprintf(buf, "Someone has placed a bounty of %.0f gold on the life of %s.", famount, victim->name);
	bounty_cb(buf);

	sprintf(buf2, "%s places a bounty of %.0f gold on the life of %s.", ch->true_name, famount, victim->name);
	bounty_log(buf2);

	wiznet(buf2, nullptr, nullptr, WIZ_LOG, 0, 0);
}

void pay_bounty(CHAR_DATA *ch, CHAR_DATA *victim)
{
	/* CH is killer, VICTIM is deadguy */
	char sbounty[200];
	char buf[200];
	int credit, bonus;
	float mod, total_mod;

	if (!victim->pcdata->bounty || ch->cabal != CABAL_BOUNTY)
		return;

	sprintf(sbounty, "You claim the bounty on %s's life, receiving %ld gold!\n\r", victim->name, victim->pcdata->bounty);
	send_to_char(sbounty, ch);
	ch->gold += victim->pcdata->bounty;

	credit = (int)((float)victim->pcdata->bounty / (float)1000);

	mod = 2.0 * (float)((float)victim->level / (float)100);

	if (!mod)
		RS.Logger.Warn("Error: Mod is 0.");

	if (victim->cabal > 0)
		credit = (int)((float)credit * 1.3);

	if (victim->pcdata->induct)
		credit = (int)((float)credit * 1.6);

	bonus = (int)pow(2, victim->pcdata->bounty_killed);

	victim->pcdata->bounty_killed = 0;

	total_mod = (float)credit * mod + bonus;

	credit = (int)total_mod;

	if (credit > 1000)
		credit = 1000;

	if (credit < 0)
		credit = 0;

	sprintf(buf, "Base - %.2f, Mod - %.2f, Bonus - %.2f", (float)credit, mod, (float)bonus);
	wiznet(buf, nullptr, nullptr, WIZ_LOG, 0, 0);

	sprintf(sbounty, "%s collects the %ld gold bounty on %s.", ch->name, victim->pcdata->bounty, victim->name);
	wiznet(sbounty, nullptr, nullptr, WIZ_CABAL, 0, 0);

	sprintf(buf, "%s has collected the %ld gold bounty on the life of %s.", ch->name, victim->pcdata->bounty, victim->true_name);
	bounty_cb(buf);

	bounty_credit(ch, credit);
	bounty_log(sbounty);

	victim->pcdata->bounty = 0;
}

void do_rchanges([[maybe_unused]] CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	/*
	char arg1[MAX_STRING_LENGTH], buf[MAX_STRING_LENGTH], list[2000][110], nlist[110];
	char writestring[MAX_STRING_LENGTH];
	FILE *fpChar;
	long size = 0;
	BUFFER output;
	int numMatches=0, numEntries = 25;

	one_argument(argument,arg1);
	if(is_number(arg1))
		numEntries=atoi(arg1);

	if(!str_cmp(arg1,"options"))
	{
		send_to_char("Use rchanges <number> to see the most recent <number> of entries.\n\r",ch);
		send_to_char("To add an entry, use rchanges add <information>. It will appear like:\n\r",ch);
		send_to_char("    rchanges add added the new command rchange.\n\r",ch);
		send_to_char("[Sun Aug 27 4:02pm] Dev added the new command rchange.\n\r",ch);
		return;
	}

	if(!str_cmp(arg1,"add"))
	{
		//add a new entry, first getting rid of the word 'add'
		argument=one_argument(argument,arg1);
		fpChar=fopen(HISTORY_FILE,"a");

		if(!fpChar)
			return;

		fprintf(fp,"[%s] %s %s",ttime,ch->name,argument);
		fclose(fpChar);
	}

	//load recent history and show it
	send_to_char("See rchanges options for options.\n\r");
	fpChar=fopen(HISTORY_FILE,"r");
	if(!fpChar)
			return;

	results[0]='\0';
	while(fgets(results,250,fpChar))
	{
		buf[0]='\0';
		temp[0]='\0';
		numMatches++;
		sprintf(list[numMatches],"%s",results);

		if(numMatches>1999)
				break;

		//If there's over 2000 entries, ick.
	}

	for(loop=numMatches;loop>=1;loop--)
	{
		sprintf(nlist,"%3d) %s\r",numMatches+1-loop,list[loop]);
		size+=sizeof(nlist);

		if(size>=MAX_BUF || (numMatches-loop)==numEntries)
				break;

		output.add(nlist);
	}

	page_to_char(output.str(),ch);
	fclose(fpChar);
*/
}

void do_affto(CHAR_DATA *ch, char *argument)
{
	AFFECT_DATA af;
	CHAR_DATA *victim;
	char cname[MAX_INPUT_LENGTH], skill_name[MAX_INPUT_LENGTH], location[MAX_INPUT_LENGTH],
		targ[MAX_INPUT_LENGTH], saftype[MAX_INPUT_LENGTH], sbitvector[MAX_INPUT_LENGTH];
	int duration = -2, sn = 2, modifier = 0, aftype = -2;

	// -2 is this command's "not given yet" marker for the arguments it reads,
	// and an apply location has no such value, so the marker stays a number
	// and is converted once it has been checked.
	int nlocation = -2;
	long bitvector = 0;
	char returnstr[MAX_INPUT_LENGTH];

	sprintf(returnstr, "Syntax:  affto <character> <skill name> <location> <modifier> <duration> <aftype> <bitvector>\n\rLocations:\n\r");
	strcat(returnstr, "\n\rAffect types:\n\r");
	strcat(returnstr, flags_to_string(ch, aftype_table, 15));
	strcat(returnstr, "\n\rBitvectors:\n\r");
	strcat(returnstr, flags_to_string(ch, affect_flags, 9));
	strcat(returnstr, "\n\r");

	if (!str_cmp(argument, ""))
	{
		send_to_char(returnstr, ch);
		return;
	}

	argument = one_argument(argument, cname);
	argument = one_argument(argument, skill_name);
	argument = one_argument(argument, location);
	argument = one_argument(argument, targ);

	if (targ[0] != '\0')
		modifier = atoi(targ);

	targ[0] = '\0';
	argument = one_argument(argument, targ);

	if (targ[0] != '\0')
		duration = atoi(targ);

	targ[0] = '\0';
	argument = one_argument(argument, saftype);
	argument = one_argument(argument, sbitvector);

	if (targ[0] != '\0')
		bitvector = atoi(targ);

	if (cname[0] == '\0' || skill_name[0] == '\0' || saftype[0] == '\0' || sbitvector[0] == '\0' || duration < -1)
	{
		send_to_char(returnstr, ch);
		return;
	}

	victim = get_char_world(ch, cname);

	if (!victim)
	{
		send_to_char("They aren't here.\n\r", ch);
	}

	sn = skill_lookup(skill_name);

	if (sn == -1)
	{
		send_to_char("There is no skill by that name.\n\r", ch);
		return;
	}

	nlocation = display_lookup(location, apply_locations);

	if (nlocation == 0 && str_cmp(location, "none"))
	{
		send_to_char("There is no affect location by that name.\n\r", ch);
		return;
	}

	aftype = flag_lookup(saftype, aftype_table);

	if (aftype == NO_FLAG && str_cmp(saftype, "AFT_SPELL"))
	{
		send_to_char("There is no aftype by that name.\n\r", ch);
		return;
	}

	bitvector = flag_lookup(sbitvector, affect_flags);

	if (bitvector == NO_FLAG)
	{
		send_to_char("Invalid bitvector.\n\r", ch);
		return;
	}

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.type = sn;
	af.aftype = aftype;
	af.level = ch->level;
	af.location = read_persisted<ApplyLocation>(nlocation, "affect location");
	af.modifier = modifier;
	af.duration = duration;
	SET_BIT(af.bitvector, bitvector);
	affect_to_char(victim, &af);

	sprintf(returnstr, "%s has been given the %s affect.\n\r", is_npc(victim) ? victim->short_descr : victim->name, skill_table[sn].name);
	send_to_char(returnstr, ch);
}

char *flags_to_string(CHAR_DATA *ch, const struct flag_type *showflags, int flagsperline)
{
	int flag, col = 0;
	char temp_value[MAX_INPUT_LENGTH];
	temp_value[0] = '\0';

	for (flag = 0; showflags[flag].name != nullptr; flag++)
	{
		strcat(temp_value, showflags[flag].name);

		if (++col % flagsperline == 0)
			strcat(temp_value, "\n\r");
		else
			strcat(temp_value, " ");
	}

	if (temp_value[0] == '\0')
		sprintf(temp_value, "Error looking up flag names.\n\r");

	return palloc_string(temp_value);
}

void do_ltrack(CHAR_DATA *ch, char *argument)
{
	BUFFER buffer;
	char arg1[MSL], arg2[MSL], buf[MSL];
	int type = -1, show = -1, i = 0;

	argument = one_argument(argument, arg1);
	argument = one_argument(argument, arg2);

	if (arg1[0] == '\0')
	{
		send_to_char("Syntax: ltrack <name, date, site> <all/new/in/out?> <#display?>\n\r", ch);
		return;
	}

	if (arg2[0] != '\0')
	{
		if (!str_cmp(arg2, "new"))
		{
			type = 0;
		}
		else if (!str_cmp(arg2, "in"))
		{
			type = 1;
		}
		else if (!str_cmp(arg2, "out"))
		{
			type = 2;
		}

		if (argument[0] != '\0' && is_number(argument))
		{
			show = atoi(argument);
		}
	}

	auto logins = LoginRepository(RS.DbRift);
	auto results = logins.Search(arg1, type);

	if (results.empty())
	{
		send_to_char("No matching results were found.\n\r", ch);
		return;
	}

	for (const auto &login : results)
	{
		i++;

		if ((show != -1 && i > show) || i > 300)
			break;

		int rowType = login.type;

		sprintf(buf, "%s: %s@%s logged %s. [%s%s%d (%d) obj]\n\r",
			login.time.c_str(),
			login.name.c_str(),
			login.site.c_str(),
			rowType == 0 ? "new" : rowType == 1 ? "in" : rowType == 2 ? "out" : "?",
			rowType == 2 ? std::to_string(login.played).c_str() : "",
			rowType == 2 ? " played, " : "",
			login.obj,
			login.lobj);
		buffer.add(buf);
	}

	page_to_char(buffer.str(), ch);
	return;
}

void do_assess_old(CHAR_DATA *ch, char *argument)
{
	int skill, fuzzy, showdur;
	char arg[MAX_INPUT_LENGTH];
	CHAR_DATA *victim;
	char buf[MAX_STRING_LENGTH];

	one_argument(argument, arg);

	if (argument[0] == '\0')
	{
		send_to_char("Syntax: assess <target>\n\r", ch);
		return;
	}

	skill = get_skill(ch, skill_lookup("assess"));

	if (skill < 5)
	{
		send_to_char("You don't know how to assess people's conditions.\n\r", ch);
		return;
	}

	victim = get_char_room(ch, arg);

	if (victim == nullptr)
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if (victim == ch)
	{
		send_to_char("Why not just use affects?\n\r", ch);
		return;
	}

	act("You study $N intently, searching for signs of affliction.", ch, nullptr, victim, TO_CHAR);

	if (number_percent() > skill)
	{
		send_to_char("You lose your concentration before finding any telltale signs of affliction.\n\r", ch);
		check_improve(ch, skill_lookup("assess"), false, 1);

		WAIT_STATE(ch, PULSE_VIOLENCE);

		ch->mana -= 20;
		return;
	}

	if (victim->affected.empty())
	{
		send_to_char("You are unable to find any signs of affliction.\n\r", ch);
		check_improve(ch, skill_lookup("assess"), true, 1);

		WAIT_STATE(ch, PULSE_VIOLENCE);

		ch->mana -= 40;
		return;
	}

	for (auto &paf : victim->affected)
	{
		buf[0] = '\0';

		if (skill < 91)
		{
			sprintf(buf, "%s seems to be affected by %s.\n\r", is_npc(victim) ? victim->short_descr : victim->name, skill_table[paf.type].name);
		}
		else
		{
			fuzzy = number_range(0, 2);
			// Let's fuz up the duration a bit if it's not permanent.
			if (paf.duration > -1)
			{
				if (number_range(0, 1) == 0)
					showdur = paf.duration + fuzzy;
				else
					showdur = paf.duration - fuzzy;

				sprintf(buf, "%s seems to be affected by %s for about %d hours.\n\r",
					is_npc(victim) ? victim->short_descr : victim->name,
					skill_table[paf.type].name,
					showdur);
			}

			if (paf.duration == -1)
			{
				sprintf(buf, "%s seems to be affected by %s permanently.\n\r",
					is_npc(victim) ? victim->short_descr : victim->name,
					skill_table[paf.type].name);
			}
		}

		send_to_char(buf, ch);
	}

	check_improve(ch, skill_lookup("assess"), true, 1);

	WAIT_STATE(ch, PULSE_VIOLENCE);

	ch->mana -= 40;
}

void do_supps(CHAR_DATA *ch, char *argument)
{
	BUFFER buffer;
	char arg[MAX_INPUT_LENGTH];
	char spell_list[LEVEL_HERO + 1][MAX_STRING_LENGTH];
	char spell_columns[LEVEL_HERO + 1];
	int sn, level, min_lev = 1, max_lev = LEVEL_HERO, mana;
	bool fAll= false, found= false;
	char buf[MAX_STRING_LENGTH];

	if (is_npc(ch))
		return;

	if (ch->Class()->ctype != CLASS_COMMUNER && !is_immortal(ch))
	{
		send_to_char("Your class knows no prayers.\n\r", ch);
		return;
	}

	if (argument[0] != '\0')
	{
		fAll = true;

		if (str_prefix(argument, "all"))
		{
			argument = one_argument(argument, arg);

			if (!is_number(arg))
			{
				send_to_char("Arguments must be numerical or all.\n\r", ch);
				return;
			}

			max_lev = atoi(arg);

			if (max_lev < 1 || max_lev > LEVEL_HERO)
			{
				sprintf(buf, "Levels must be between 1 and %d.\n\r", LEVEL_HERO);
				send_to_char(buf, ch);
				return;
			}

			if (argument[0] != '\0')
			{
				argument = one_argument(argument, arg);
				if (!is_number(arg))
				{
					send_to_char("Arguments must be numerical or all.\n\r", ch);
					return;
				}

				min_lev = max_lev;
				max_lev = atoi(arg);

				if (max_lev < 1 || max_lev > LEVEL_HERO)
				{
					sprintf(buf, "Levels must be between 1 and %d.\n\r", LEVEL_HERO);
					send_to_char(buf, ch);
					return;
				}

				if (min_lev > max_lev)
				{
					send_to_char("That would be silly.\n\r", ch);
					return;
				}
			}
		}
	}

	/* initialize data */
	for (level = 0; level < LEVEL_HERO + 1; level++)
	{
		spell_columns[level] = 0;
		spell_list[level][0] = '\0';
	}

	for (sn = 0; sn < MAX_SKILL; sn++)
	{
		if (skill_table[sn].name == nullptr)
			break;

		level = skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())];

		if (level < LEVEL_HERO + 1
			&& level >= min_lev
			&& level <= max_lev
			&& skill_table[sn].spell_fun != spell_null
			&& ch->pcdata->learned[sn] > 0
			&& (skill_table[sn].ctype == CMD_COMMUNE || skill_table[sn].ctype == CMD_BOTH))
		{
			found = true;
			level = skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())];

			if (ch->level < level)
			{
				sprintf(buf, "%-18s n/a      ", skill_table[sn].name);
			}
			else
			{
				mana = std::max((int)skill_table[sn].min_mana, 100 / (2 + ch->level - level));
				sprintf(buf, "%-18s  %3d mana  ", skill_table[sn].name, mana);
			}

			if (spell_list[level][0] == '\0')
			{
				sprintf(spell_list[level], "\n\rLevel %2d: %s", level, buf);
			}
			else /* append */
			{
				if (++spell_columns[level] % 2 == 0)
					strcat(spell_list[level], "\n\r          ");

				strcat(spell_list[level], buf);
			}
		}
	}

	/* return results */

	if (!found)
	{
		send_to_char("No spells found.\n\r", ch);
		return;
	}

	for (level = 0; level < LEVEL_HERO + 1; level++)
	{
		if (spell_list[level][0] != '\0')
			buffer.add(spell_list[level]);
	}

	buffer.add("\n\r");
	page_to_char(buffer.str(), ch);
}

void do_commune(CHAR_DATA *ch, char *argument)
{
	char buf[MAX_STRING_LENGTH];
	char arg1[MAX_INPUT_LENGTH];
	char arg2[MAX_INPUT_LENGTH];
	CHAR_DATA *victim;
	OBJ_DATA *obj;
	EXIT_DATA *pexit;
	SpellTarget vo;
	int mana;
	int sn, where;
	AFFECT_DATA af, *paf;
	int target;
	bool offensive_at_char = false;

	if (is_npc(ch) && Deref(ch->desc) == nullptr)
		return;

	target_name = one_argument(argument, arg1);
	one_argument(target_name, arg2);

	if (ch->Class()->ctype != CLASS_COMMUNER && !is_immortal(ch))
	{
		send_to_char("You aren't in touch well enough with the gods to commune prayers.\n\r", ch);
		return;
	}

	if (IS_SET(ch->act, PLR_BETRAYER))
	{
		send_to_char("Your god has forsaken you!\n\r", ch);
		return;
	}

	if (!is_npc(ch) && ch->pcdata->energy_state > 3)
	{
		send_to_char("You cannot collect your thoughts enough to contact your deity.\n\r", ch);
		return;
	}

	if (!is_npc(ch) && ch->pcdata->oalign == 3 && ch->alignment == -1000)
	{
		send_to_char("Your god has forsaken you!\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_worldbind))
	{
		send_to_char("Your prayers go unheeded.\n\r", ch);
		return;
	}

	if (arg1[0] == '\0')
	{
		send_to_char("Commune which what where?\n\r", ch);
		return;
	}

	sn = find_spell(ch, arg1);

	if (sn < 1
		|| skill_table[sn].spell_fun == spell_null
		|| (!is_npc(ch) && get_skill(ch, sn) < 5)
		|| (!is_npc(ch) && ch->pcdata->learned[sn] == 0))
	{
		send_to_char("You don't know any prayers of that name.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_severed))
	{
		paf = nullptr;
		for (auto &paf_elem : ch->affected)
		{
			if (paf_elem.type == gsn_severed)
			{
				paf = &paf_elem;
				break;
			}
		}

		if (paf)
		{
			if (skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())] > paf->modifier)
			{
				send_to_char("The ties to your god are severed and you can not commune that prayer.\n\r", ch);
				return;
			}
		}
	}

	if (skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())] >= 25
		&& !IS_SET(ch->act, PLR_EMPOWERED)
		&& !is_immortal(ch))
	{
		send_to_char("The gods do not find you worthy of a prayer of that magnitude.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_scramble_neurons))
		sn = scramble_sn(ch, sn);

	if (ch->position < skill_table[sn].minimum_position)
	{
		send_to_char("You can't concentrate enough.\n\r", ch);
		return;
	}

	if ((skill_table[sn].ctype == CMD_SPELL
			|| skill_table[sn].ctype == CMD_POWER
			|| skill_table[sn].ctype == CMD_RUNE)
		&& !is_immortal(ch))
	{
		send_to_char("You can't commune that.\n\r", ch);
		return;
	}

	if (ch->level + 2 == skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())])
	{
		mana = 50;
	}
	else
	{
		if (is_affected(ch, gsn_concuss))
		{
			mana = std::max(skill_table[sn].min_mana * 4, 100 / (2 + ch->level - skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())]));
		}
		else
		{
			mana = std::max((int)skill_table[sn].min_mana, 100 / (2 + ch->level - skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())]));
		}
	}

	/*
	 * Locate targets.
	 */
	victim = nullptr;
	obj = nullptr;
	vo = SpellTarget();
	target = TARGET_NONE;
	af.aftype = AFT_COMMUNE;

	switch (skill_table[sn].target)
	{
		case TAR_IGNORE:
			break;
		case TAR_CHAR_OFFENSIVE:
			if (arg2[0] == '\0')
			{
				victim = Deref(ch->fighting);

				if (victim == nullptr)
				{
					send_to_char("Commune the prayer on whom?\n\r", ch);
					return;
				}
			}
			else
			{
				victim = get_char_room(ch, target_name);

				if (victim == nullptr)
				{
					send_to_char("They aren't here.\n\r", ch);
					return;
				}
			}

			if (is_affected_by(ch, AFF_CHARM) && Deref(ch->master) == victim)
			{
				send_to_char("You can't do that on your own master.\n\r", ch);
				return;
			}

			vo = victim;
			target = TARGET_CHAR;
			break;
		case TAR_CHAR_DEFENSIVE:
			if (arg2[0] == '\0')
			{
				victim = ch;
			}
			else
			{
				victim = get_char_room(ch, target_name);

				if (victim == nullptr)
				{
					send_to_char("They aren't here.\n\r", ch);
					return;
				}

				if (ch->Class()->GetIndex() == CLASS_ZEALOT
					&& skill_table[sn].target == TAR_CHAR_DEFENSIVE
					&& victim != ch)
				{
					send_to_char("You cannot commune that prayer on another.\n\r", ch);
					return;
				}
			}

			vo = victim;
			target = TARGET_CHAR;
			break;
		case TAR_CHAR_SELF:
			if (arg2[0] != '\0' && !is_name(target_name, ch->name))
			{
				send_to_char("You cannot commune this prayer on another.\n\r", ch);
				return;
			}

			vo = ch;
			target = TARGET_CHAR;
			break;
		case TAR_OBJ_INV:
			if (arg2[0] == '\0')
			{
				send_to_char("What should the prayer be communed upon?\n\r", ch);
				return;
			}

			obj = get_obj_carry(ch, target_name, ch);

			if (obj == nullptr)
			{
				send_to_char("You are not carrying that.\n\r", ch);
				return;
			}

			vo = obj;
			target = TARGET_OBJ;
			break;
		case TAR_OBJ_CHAR_OFF:
			if (arg2[0] == '\0')
			{
				victim = Deref(ch->fighting);

				if (victim == nullptr)
				{
					send_to_char("Commune the prayer on whom or what?\n\r", ch);
					return;
				}

				target = TARGET_CHAR;
			}
			else
			{
				victim = get_char_room(ch, target_name);

			 	if (victim != nullptr)
					target = TARGET_CHAR;
			}

			if (target == TARGET_CHAR) /* check the sanity of the attack */
			{
				if (is_affected_by(ch, AFF_CHARM) && Deref(ch->master) == victim)
				{
					send_to_char("You can't do that on your own follower.\n\r", ch);
					return;
				}

				vo = victim;
			}
			else if ((obj = get_obj_here(ch, target_name)) != nullptr)
			{
				vo = obj;
				target = TARGET_OBJ;
			}
			else
			{
				send_to_char("You don't see that here.\n\r", ch);
				return;
			}

			break;
		case TAR_OBJ_CHAR_DEF:
			if (arg2[0] == '\0')
			{
				vo = ch;
				target = TARGET_CHAR;
			}
			else if ((victim = get_char_room(ch, target_name)) != nullptr)
			{
				vo = victim;
				target = TARGET_CHAR;
			}
			else if ((obj = get_obj_carry(ch, target_name, ch)) != nullptr)
			{
				vo = obj;
				target = TARGET_OBJ;
			}
			else
			{
				send_to_char("You don't see that here.\n\r", ch);
				return;
			}

			break;
		case TAR_DIR:
			// Looked up only for a direction that is one. A word that is no
			// direction comes back as -1, and that was used as the index.
			where = direction_lookup(target_name);
			pexit = where >= 0 ? ch->in_room->exit[where] : nullptr;

			if (where < 0 || !pexit)
			{
				send_to_char("That's not a valid direction.\n\r", ch);
				return;
			}

			vo = SpellTarget::Direction(where);
			target = TARGET_RUNE;
			break;
		default:
			RS.Logger.Warn("Do_cast: bad target for sn {}.", sn);
			return;
	}

	/*
	 * A TAR_OBJ_CHAR_OFF prayer that resolved to a character is an offensive prayer aimed at that
	 * character. Only the retaliation check at the end of this function ever treated it as one, so
	 * the protections below were skipped while the retaliation still fired.
	 */
	offensive_at_char = skill_table[sn].target == TAR_CHAR_OFFENSIVE
		|| (skill_table[sn].target == TAR_OBJ_CHAR_OFF && target == TARGET_CHAR);

	if (!is_npc(ch) && ch->mana < mana)
	{
		send_to_char("You don't have enough mana.\n\r", ch);
		return;
	}

	WAIT_STATE(ch, skill_table[sn].beats);
	if (!is_npc(ch) && (number_percent() > get_skill(ch, sn)))
	{
		send_to_char("You failed to commune the power of your deity.\n\r", ch);
		check_improve(ch, sn, false, 1);
		ch->mana -= mana / 2;
	}
	else
	{
		ch->mana -= mana;
		/*
		if (IS_SET(ch->in_room->room_flags,ROOM_NO_MAGIC) && !(ch->level > LEVEL_HERO))
		{
			act("$n's spell fizzles.",ch,nullptr,nullptr,TO_ROOM);
			send_to_char("Your prayer fizzles and dies.\n\r",ch);
			return;
		}
		*/
		if (offensive_at_char && is_safe(ch, victim))
			return;

		if (offensive_at_char)
		{
			if (!is_npc(ch) && !is_npc(victim) && (Deref(ch->fighting) == nullptr || Deref(victim->fighting) == nullptr))
			{
				switch (number_range(0, 2))
				{
					case 0:
					case 1:
						sprintf(buf, "Die, %s you filthy dog!", pers(ch, victim));
						break;
					case 2:
						sprintf(buf, "Help! %s is communing a supplication on me!", pers(ch, victim));
						break;
				}

				if (victim != ch && !is_npc(ch))
					do_myell(victim, buf, ch);
			}
		}

		if (offensive_at_char && victim != ch)
		{
			act("You narrow your eyes and glare in $N's direction.", ch, nullptr, victim, TO_CHAR);
			act("$n narrows $s eyes and glares in $N's direction.", ch, nullptr, victim, TO_NOTVICT);
			act("$n narrows $s eyes and glares in your direction.", ch, nullptr, victim, TO_VICT);

			if (check_volley(ch, victim))
			{
				act("$N reflects your spell right back at you!", ch, nullptr, victim, TO_CHAR);
				act("You reflect $n's spell right back at $m!", ch, nullptr, victim, TO_VICT);
				act("$N reflects $n's spell right back at $m!", ch, nullptr, victim, TO_NOTVICT);

				(*skill_table[sn].spell_fun)(sn, ch->level * 2, victim, ch, CastMode::Spell);
				return;
			}
		}

		if (skill_table[sn].target == TAR_CHAR_SELF
			|| skill_table[sn].target == TAR_IGNORE
			|| skill_table[sn].target == TAR_OBJ_CHAR_DEF
			|| skill_table[sn].target == TAR_OBJ_CHAR_OFF
			|| (skill_table[sn].target == TAR_CHAR_DEFENSIVE && victim == ch))
		{
			act("You close your eyes and concentrate for a moment.", ch, nullptr, nullptr, TO_CHAR);
			act("$n closes $s eyes with a look of concentration for a moment.", ch, nullptr, nullptr, TO_ROOM);
		}

		if (skill_table[sn].target == TAR_CHAR_DEFENSIVE && victim != ch)
		{
			act("You close your eyes for a moment and nod at $N.", ch, nullptr, victim, TO_CHAR);
			act("$n closes $s eyes for a moment and nods at $N.", ch, nullptr, victim, TO_NOTVICT);
			act("$n closes $s eyes for a moment and nods at you.", ch, nullptr, victim, TO_VICT);
		}

		if (skill_table[sn].target == TAR_OBJ_INV)
		{
			act("You furrow your brow as you look through your possessions.", ch, nullptr, nullptr, TO_CHAR);
			act("$n furrows $s brow as $e looks through $s possessions.", ch, nullptr, nullptr, TO_ROOM);
		}

		(*skill_table[sn].spell_fun)(sn, ch->level, ch, vo, CastMode::Spell);

		if (sn == gsn_rage)
		{
			check_improve(ch, sn, true, 2);
		}
		else
		{
			check_improve(ch, sn, true, 1);
		}
	}

	if (offensive_at_char
		&& victim != ch && Deref(victim->master) != ch)
	{
		CHAR_DATA *vch;
		CHAR_DATA *vch_next;
		un_blade_barrier(ch, nullptr);

		for (vch = ch->in_room->people; vch; vch = vch_next)
		{
			vch_next = vch->next_in_room;
			if (victim == vch && Deref(victim->fighting) == nullptr)
			{
				multi_hit(victim, ch, TYPE_UNDEFINED);
				break;
			}
		}
	}
}

void do_call(CHAR_DATA *ch, char *argument)
{
	char buf[MAX_STRING_LENGTH];
	char arg1[MAX_INPUT_LENGTH];
	char arg2[MAX_INPUT_LENGTH];
	CHAR_DATA *victim;
	OBJ_DATA *obj;
	EXIT_DATA *pexit;
	SpellTarget vo;
	int mana, where;
	int sn;
	int target;
	bool offensive_at_char = false;

	if (is_npc(ch) && Deref(ch->desc) == nullptr)
		return;

	target_name = one_argument(argument, arg1);

	one_argument(target_name, arg2);

	if (arg1[0] == '\0')
	{
		send_to_char("Call which what where?\n\r", ch);
		return;
	}

	sn = find_spell(ch, arg1);

	if (sn < 1
		|| skill_table[sn].spell_fun == spell_null
		|| (!is_npc(ch) && get_skill(ch, sn) < 5)
		|| (!is_npc(ch) && ch->pcdata->learned[sn] == 0))
	{
		send_to_char("You don't know any powers of that name.\n\r", ch);
		return;
	}

	if (ch->position < skill_table[sn].minimum_position && get_trust(ch) < MAX_LEVEL - 1)
	{
		send_to_char("You can't concentrate enough.\n\r", ch);
		return;
	}

	if (skill_table[sn].ctype != CMD_POWER && !is_immortal(ch))
	{
		send_to_char("You can't call that.\n\r", ch);
		return;
	}

	if (cabal_down(ch, ch->cabal))
		return;

	if (ch->level + 2 == skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())])
		mana = 50;
	else
		mana = std::max((int)skill_table[sn].min_mana, 100 / (2 + ch->level - skill_table[sn].skill_level[class_index(ch->Class()->GetIndex())]));

	/*
	 * Locate targets.
	 */
	victim = nullptr;
	obj = nullptr;
	vo = SpellTarget();
	target = TARGET_NONE;

	switch (skill_table[sn].target)
	{
		case TAR_IGNORE:
			break;
		case TAR_CHAR_GENERAL:
		case TAR_CHAR_OFFENSIVE:
			if (arg2[0] == '\0')
			{
				victim = Deref(ch->fighting);

				if (victim == nullptr)
				{
					send_to_char("Call the power on whom?\n\r", ch);
					return;
				}
			}
			else
			{
				victim = get_char_room(ch, target_name);

				if (victim == nullptr)
				{
					send_to_char("They aren't here.\n\r", ch);
					return;
				}
			}

			if (is_affected_by(ch, AFF_CHARM) && Deref(ch->master) == victim)
			{
				send_to_char("You can't do that on your own master.\n\r", ch);
				return;
			}

			vo = victim;
			target = TARGET_CHAR;
			break;
		case TAR_CHAR_DEFENSIVE:
			if (arg2[0] == '\0')
				victim = ch;
			else
			{
				victim = get_char_room(ch, target_name);

				if (victim == nullptr)
				{
					send_to_char("They aren't here.\n\r", ch);
					return;
				}
			}

			vo = victim;
			target = TARGET_CHAR;
			break;
		case TAR_CHAR_SELF:
			if (arg2[0] != '\0' && !is_name(target_name, ch->name))
			{
				send_to_char("You cannot call this power on another.\n\r", ch);
				return;
			}

			vo = ch;
			target = TARGET_CHAR;
			break;
		case TAR_OBJ_INV:
			if (arg2[0] == '\0')
			{
				send_to_char("What should the power be called upon?\n\r", ch);
				return;
			}

			obj = get_obj_carry(ch, target_name, ch);

			if (obj == nullptr)
			{
				send_to_char("You are not carrying that.\n\r", ch);
				return;
			}

			vo = obj;
			target = TARGET_OBJ;
			break;
		case TAR_OBJ_CHAR_OFF:
			if (arg2[0] == '\0')
			{
				victim = Deref(ch->fighting);

				if (victim == nullptr)
				{
					send_to_char("Call the power on who or what?\n\r", ch);
					return;
				}

				target = TARGET_CHAR;
			}
			else
			{
				victim = get_char_room(ch, target_name);

				if (victim != nullptr)
					target = TARGET_CHAR;
			}

			if (target == TARGET_CHAR) /* check the sanity of the attack */
			{
				if (is_affected_by(ch, AFF_CHARM) && Deref(ch->master) == victim)
				{
					send_to_char("You can't do that on your own follower.\n\r", ch);
					return;
				}

				vo = victim;
			}
			else if ((obj = get_obj_here(ch, target_name)) != nullptr)
			{
				vo = obj;
				target = TARGET_OBJ;
			}
			else
			{
				send_to_char("You don't see that here.\n\r", ch);
				return;
			}

			break;
		case TAR_OBJ_CHAR_DEF:
			if (arg2[0] == '\0')
			{
				vo = ch;
				target = TARGET_CHAR;
			}
			else if ((victim = get_char_room(ch, target_name)) != nullptr)
			{
				vo = victim;
				target = TARGET_CHAR;
			}
			else if ((obj = get_obj_carry(ch, target_name, ch)) != nullptr)
			{
				vo = obj;
				target = TARGET_OBJ;
			}
			else
			{
				send_to_char("You don't see that here.\n\r", ch);
				return;
			}

			break;
		case TAR_DIR:
			// Looked up only for a direction that is one. A word that is no
			// direction comes back as -1, and that was used as the index.
			where = direction_lookup(target_name);
			pexit = where >= 0 ? ch->in_room->exit[where] : nullptr;

			if (where < 0 || !pexit)
			{
				send_to_char("That's not a valid direction.\n\r", ch);
				return;
			}

			vo = SpellTarget::Direction(where);
			target = TARGET_DIR;
			break;
		default:
			RS.Logger.Warn("Do_cast: bad target for sn {}.", sn);
			return;
	}

	/*
	 * A TAR_OBJ_CHAR_OFF power that resolved to a character is an offensive power aimed at that
	 * character. Only the retaliation check at the end of this function ever treated it as one, so
	 * the protections below were skipped while the retaliation still fired.
	 */
	offensive_at_char = skill_table[sn].target == TAR_CHAR_OFFENSIVE
		|| (skill_table[sn].target == TAR_OBJ_CHAR_OFF && target == TARGET_CHAR);

	if (!is_npc(ch) && ch->mana < mana)
	{
		send_to_char("You don't have enough mana.\n\r", ch);
		return;
	}

	WAIT_STATE(ch, skill_table[sn].beats);

	if (!is_npc(ch) && (number_percent() > get_skill(ch, sn)))
	{
		send_to_char("You lost your concentration.\n\r", ch);

		if (sn != gsn_rage)
			check_improve(ch, sn, false, 1);

		ch->mana -= mana / 2;
	}
	else
	{
		ch->mana -= mana;

		if (offensive_at_char && is_safe(ch, victim))
			return;

		if (offensive_at_char)
		{
			if (!is_npc(ch) && !is_npc(victim) && (Deref(ch->fighting) == nullptr || Deref(victim->fighting) == nullptr))
			{
				switch (number_range(0, 2))
				{
					case 0:
					case 1:
						sprintf(buf, "Die, %s you sorcerous dog!", pers(ch, victim));
						break;
					case 2:
						sprintf(buf, "Help! %s is casting a spell on me!", pers(ch, victim));
						break;
				}

				if (victim != ch && !is_npc(ch))
					do_myell(victim, buf, ch);
			}

			if (check_volley(ch, victim))
			{
				act("$N reflects your spell right back at you!", ch, nullptr, victim, TO_CHAR);
				act("You reflect $n's spell right back at $m!", ch, nullptr, victim, TO_VICT);
				act("$N reflects $n's spell right back at $m!", ch, nullptr, victim, TO_NOTVICT);
				(*skill_table[sn].spell_fun)(sn, ch->level * 2, victim, ch, CastMode::Spell);
				return;
			}
		}

		(*skill_table[sn].spell_fun)(sn, ch->level, ch, vo, CastMode::Spell);
		check_improve(ch, sn, true, 1);
	}

	if (offensive_at_char
		&& victim != ch
		&& Deref(victim->master) != ch)
	{
		CHAR_DATA *vch;
		CHAR_DATA *vch_next;
		un_blade_barrier(ch, nullptr);

		for (vch = ch->in_room->people; vch; vch = vch_next)
		{
			vch_next = vch->next_in_room;

			if (victim == vch && Deref(victim->fighting) == nullptr)
			{
				multi_hit(victim, ch, TYPE_UNDEFINED);
				break;
			}
		}
	}
}

void do_snare(CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	ROOM_AFFECT_DATA af;
	AFFECT_DATA snaretimer;

	if (get_skill(ch, gsn_snare) < 5)
	{
		send_to_char("You lay some sticks down in a threatening snare to anyone under an inch tall.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_snaretimer))
	{
		send_to_char("You do not feel ready to lay a new snare yet.\n\r", ch);
		return;
	}

	if (is_affected_room(ch->in_room, gsn_snare))
	{
		send_to_char("There is already a snare here.\n\r", ch);
		return;
	}

	if ((ch->in_room->sector_type != SECT_FOREST
			&& ch->in_room->sector_type != SECT_MOUNTAIN
			&& ch->in_room->sector_type != SECT_DESERT
			&& ch->in_room->sector_type != SECT_FIELD
			&& ch->in_room->sector_type != SECT_HILLS
			&& !is_immortal(ch))
		|| (ch->in_room->vnum == 5700 || ch->in_room->cabal))
	{
		send_to_char("You cannot create a snare in this environment.\n\r", ch);
		return;
	}

	init_affect_room(&af);
	af.where = TO_ROOM_AFFECTS;
	af.aftype = AFT_SKILL;
	af.type = gsn_snare;
	af.level = ch->level;
	af.duration = 24;
	af.location = APPLY_ROOM_NONE;
	af.modifier = 0;
	af.owner = ch->self;
	af.end_fun = nullptr;
	af.tick_fun = nullptr;
	new_affect_to_room(ch->in_room, &af);

	init_affect(&snaretimer);
	snaretimer.where = TO_AFFECTS;
	snaretimer.type = gsn_snaretimer;
	snaretimer.level = ch->level;
	snaretimer.duration = 24;
	snaretimer.location = APPLY_NONE;
	snaretimer.modifier = 0;
	snaretimer.aftype = AFT_INVIS;
	affect_to_char(ch, &snaretimer);

	send_to_char("You lay down vines and plants in a cunningly concealed snare to trap the unwary.\n\r", ch);
	act("$n lays down vines and plants in a cunningly concealed snare to trap the unwary.\n\r", ch, nullptr, nullptr, TO_ROOM);

	WAIT_STATE(ch, PULSE_VIOLENCE * 4);
}

void mob_tell(CHAR_DATA *mob, CHAR_DATA *ch, char *tell)
{
	char buf[MSL];
	sprintf(buf, "%s %s", ch->name, tell);
	do_tell(mob, buf);
}

void do_forcewear(CHAR_DATA *ch, char *argument)
{
	char arg1[MSL];
	CHAR_DATA *victim;
	OBJ_DATA *obj;

	argument = one_argument(argument, arg1);

	if (!str_cmp(arg1, "")
		|| !str_cmp(argument, "")
		|| !(victim = get_char_room(ch, arg1))
		|| !(obj = get_obj_carry(ch, argument, ch)))
	{
		send_to_char("forcewear <character> <item in your inv>\n\r", ch);
		return;
	}

	obj_from_char(obj);
	obj_to_char(obj, victim);

	act("You put $p on $N.", ch, obj, victim, TO_CHAR);
	act("$n puts $p on you.", ch, obj, victim, TO_VICT);
	act("$n puts $p on $N.", ch, obj, victim, TO_NOTVICT);

	do_wear(victim, obj->name);
}

void do_forceremove(CHAR_DATA *ch, char *argument)
{
	char arg1[MSL];
	CHAR_DATA *victim;
	OBJ_DATA *obj;

	argument = one_argument(argument, arg1);

	if (!str_cmp(arg1, "")
		|| !str_cmp(argument, "")
		|| !(victim = get_char_room(ch, arg1))
		|| !(obj = get_obj_wear(victim, argument)))
	{
		send_to_char("forceremove <character> <item they're wearing>\n\r", ch);
		return;
	}

	act("You strip $N of $p.", ch, obj, victim, TO_CHAR);
	act("$n strips you of $p.", ch, obj, victim, TO_VICT);
	act("$n strips $N of $p.", ch, obj, victim, TO_NOTVICT);

	unequip_char(victim, obj, false);

	obj_from_char(obj);
	obj_to_char(obj, ch);
}

void do_createcosmetic(CHAR_DATA *ch, char *argument)
{
	char arg1[MSL], arg2[MSL], wlname[MSL];
	OBJ_DATA *obj;
	int value = 0;
	bool under= false, wear= false;

	if (!strcmp(argument, ""))
	{
		send_to_char("createcosmetic 'wear location' <name>\n\r", ch);
		send_to_char("createcosmetic under <eq location> 'wear location' <name>\n\r", ch);
		send_to_char("createcosmetic eqlocations\n\r", ch);
		send_to_char("createcosmetic wear <eq location> <name>\n\r\n\r", ch);
		send_to_char("Example 1: createcosmetic 'on earlobe' a jewel-encrusted earring\n\rwould produce 'a "\
					 "jewel-encrusted earring' that's <worn on earlobe>\n\r", ch);
		send_to_char("Example 2: createcosmetic under arms 'as undershirt' a plain white t-shirt\n\rwould produce 'a "\
					 "plain white t-shirt' that's <worn as undershirt> and visible only when arms are not covered.\n\r", ch);
		send_to_char("Example 3: createcosmetic eqlocations will show all valid values for <eq location>\n\r", ch);
		return;
	}

	argument = one_argument(argument, arg1);
	if (!str_cmp(arg1, "eqlocations"))
	{
		show_flag_cmds(ch, wear_flags);
		return;
	}
	else if (!str_cmp(arg1, "under"))
	{
		argument = one_argument(argument, arg2);
		argument = one_argument(argument, wlname);
		if (!str_cmp(arg2, "")
			|| !str_cmp(wlname, "")
			|| !str_cmp(argument, "")
			||  (value = flag_value(wear_flags, arg2)) == NO_FLAG)
		{
			send_to_char("Invalid arguments.\n\r", ch);
			return;
		}

		under = true;
	}
	else if (!str_cmp(arg1, "wear"))
	{
		argument = one_argument(argument, arg2);
		if (!str_cmp(arg2, "")
			|| !str_cmp(argument, "")
			|| (value = flag_value(wear_flags, arg2)) == NO_FLAG)
		{
			send_to_char("Invalid arguments.\n\r", ch);
			return;
		}

		wear = true;
	}
	else if (!wear && !under)
	{
		strcpy(&wlname[0], &arg1[0]);

		if (!str_cmp(argument, ""))
			return;
	}
	else
	{
		return;
	}

	obj = create_object(get_obj_index(40), 0);

	if (under)
		SET_BIT(obj->extra_flags, ITEM_UNDER_CLOTHES);

	if (under || wear)
		SET_BIT(obj->wear_flags, value);

	if (wear)
		REMOVE_BIT(obj->wear_flags, ITEM_WEAR_COSMETIC);

	free_pstring(obj->name);
	obj->name = palloc_string(argument);

	free_pstring(obj->short_descr);
	obj->short_descr = palloc_string(argument);

	obj_to_char(obj, ch);

	if (!wear)
	{
		if (obj->wear_loc_name)
			free_pstring(obj->wear_loc_name);

		obj->wear_loc_name = palloc_string(wlname);
	}

	act("You create $p.", ch, obj, nullptr, TO_CHAR);
}

OBJ_DATA *make_cosmetic(char *name, char *wearloc, char *underloc, char *cosmeticloc)
{
	CHAR_DATA *ch = nullptr;
	OBJ_DATA *obj;

	for (OwningListWalk<CHAR_DATA> walk(char_list); !walk.Done(); walk.Step())
	{
		CHAR_DATA *wch = walk.Current();

		if (is_npc(wch))
		{
			ch = wch;
			break;
		}
	}

	char buf[MSL];

	if (!ch)
	{
		RS.Logger.Warn("Make_cosmetic bug: no charlist?!");
		return 0;
	}

	if (!str_cmp(wearloc, "cosmetic"))
	{
		if (!underloc)
			sprintf(buf, "'%s' %s", cosmeticloc, name);
		else
			sprintf(buf, "under %s '%s' %s", underloc, cosmeticloc, name);
	}
	else
	{
		sprintf(buf, "wear %s %s", wearloc, name);
	}

	do_createcosmetic(ch, buf);
	obj = ch->carrying;

	obj_from_char(obj);
	return obj;
}

void pulse_prog_repop_container(OBJ_DATA *obj, [[maybe_unused]] bool isTick)
{
	if (obj->contains)
		return;
}
