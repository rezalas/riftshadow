/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 *  Michael Seifert, Hans Henrik Stærfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                         *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 *  Chastain, Michael Quan, and Mitchell Tse.                              *
 *                                                                         *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc       *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                               *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 ***************************************************************************/

/***************************************************************************
 *  ROM 2.4 is copyright 1993-1996 Russ Taylor                             *
 *  ROM has been brought to you by the ROM consortium                      *
 *      Russ Taylor (rtaylor@efn.org)                                      *
 *      Gabrielle Taylor (gtaylor@pacinfo.com)                             *
 *      Brian Moore (zump@rom.org)                                         *
 *  By using this code, you have agreed to follow the terms of the         *
 *  ROM license, in the file Tartarus/doc/rom.license                      *
 ***************************************************************************/

/***************************************************************************
 *       Tartarus code is copyright (C) 1997-1998 by Daniel Graham         *
 *  In using this code you agree to comply with the Tartarus license       *
 *       found in the file /Tartarus/doc/tartarus.doc                      *
 ***************************************************************************/

#include <sys/types.h>
#include <sys/time.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "merc.h"
#include "note.h"
#include "rift.h"
#include "devextra.h"
#include "handler.h"
#include "recycle.h"
#include "tables.h"
#include "pstring.h"
#include "comm.h"
#include "interp.h"
#include "db.h"
#include "utility.h"
#include "./repositories/noterepository.h"
#include "./include/spdlog/fmt/bundled/format.h"
#include "./include/spdlog/fmt/bundled/printf.h"

NOTE_DATA *note_free;

/// Counts the number of type-specific notes related to the character.
/// @param ch: The character whose notes to count.
/// @param type: The type of note to count.
/// @returns The number of notes for the given character. 
int count_spool(CHAR_DATA *ch, int type)
{
	int count = 0;

	auto notes = NoteRepository(RS.DbRift);
	auto noteType = notes.FindByType(type);

	for (const auto &note : noteType)
	{
		if (!hide_note(ch, note))
			count++;
	}

	return count;
}

/// Sends the number of unread notes a character has to the player.
/// @param ch: The character being sent the message.
/// @param arg: unused
void do_unread(CHAR_DATA *ch, [[maybe_unused]] char *arg)
{
	char buf[MAX_STRING_LENGTH];

	if (is_npc(ch))
		return;

	auto count = count_spool(ch, NOTE_NOTE); 
	if (count > 0)
	{
		sprintf(buf, "You have %d new note%s waiting.\n\r", count, count > 1 ? "s" : "");
		send_to_char(buf, ch);
		return;
	}

	count = count_spool(ch, NOTE_IDEA);
	if (count > 0)
	{
		sprintf(buf, "You have %d unread idea%s to peruse.\n\r", count, count > 1 ? "s" : "");
		send_to_char(buf, ch);
		return;
	}

	send_to_char("You have no unread notes.\n\r", ch);
}

/// Processes the character's notes of type NOTE_NOTE by interpreting the given command. (eg. read, list, delete, send, etc)
/// @param ch: The character interacting with their associated notes.
/// @param argument: A command and its arguments used to describe the process (eg. read all).
void do_note(CHAR_DATA *ch, char *argument)
{
	parse_note(ch, argument, NOTE_NOTE);
}

/// Processes the character's notes of type NOTE_NEWS by interpreting the given command. (eg. read, list, delete, send, etc)
/// @param ch: The character interacting with their associated notes.
/// @param argument: A command and its arguments used to describe the process (eg. read all).
void do_news(CHAR_DATA *ch, char *argument)
{
	parse_note(ch, argument, NOTE_NEWS);
}

/// Processes the character's notes of type NOTE_CHANGES by interpreting the given command. (eg. read, list, delete, send, etc)
/// @param ch: The character interacting with their associated notes.
/// @param argument: A command and its arguments used to describe the process (eg. read all).
void do_changes(CHAR_DATA *ch, char *argument)
{
	parse_note(ch, argument, NOTE_CHANGES);
}

/// Inserts a new note directly into the underlying data store.
/// @param pnote: The note to insert.
void append_note(NOTE_DATA *pnote)
{
	Note note;
	note.type = pnote->type;
	note.sender = pnote->sender ? pnote->sender : "";
	note.date = pnote->date ? pnote->date : "";
	note.to_list = pnote->to_list ? pnote->to_list : "";
	note.subject = pnote->subject ? pnote->subject : "";
	note.message = pnote->text ? pnote->text : "";	// the note body is bound, so no escape_string
	note.timestamp = pnote->date_stamp;

	auto notes = NoteRepository(RS.DbRift);
	auto added = notes.Add(note);
	if (!added)
		RS.Logger.Warn("Append_note: failed to add note from {} to {}.", note.sender, note.to_list);
}

/// Determines if a character can read a note.
/// @param ch: The character to check for read privileges for the note.
/// @param sender: The sender of the note.
/// @param to_list: The recipient of the note.
/// @returns true if the character can read the note; false otherwise.
bool is_note_to(CHAR_DATA *ch, const char *sender, const char *to_list)
{
	if (!str_cmp(ch->true_name, sender))
		return true;

	if (is_name("all", to_list))
		return true;

	if (is_immortal(ch) && is_name("immortal", to_list))
		return true;

	if (is_heroimm(ch) && is_name("heroimm", to_list))
		return true;

	if (IS_SET(ch->act, PLR_CODER) && is_name("coder", to_list))
		return true;

	if (!is_npc(ch) && is_name(ch->Class()->name.c_str(), to_list))
		return true;

	if (ch->cabal && is_name(cabal_table[ch->cabal].name, to_list))
		return true;

	if (is_name(ch->true_name, to_list))
		return true;

	if (is_number(const_cast<char *>(to_list)) && ch->level >= atoi(to_list))
		return true;

	return false;
}

/// Attaches a new note to the character.
/// @param ch: The character whom to attach the note.
/// @param type: The type of the note being attached.
void note_attach(CHAR_DATA *ch, int type)
{
	if (ch->pnote != nullptr)
		return;

	auto pnote = new_note();
	pnote->next = nullptr;
	pnote->sender = (is_npc(ch))
		? palloc_string(ch->short_descr)
		: palloc_string(ch->true_name);
	pnote->date = palloc_string("");
	pnote->to_list = palloc_string("");
	pnote->subject = palloc_string("");
	pnote->text = palloc_string("");
	pnote->type = type;

	ch->pnote = pnote;
}

/// Determines if a note is to be hidden from the character.
/// @param ch: The character to potentially hide the note from.
/// @param note: The note to test for visibility.
/// @returns true if the note is to be hidden from the character; false otherwise.
bool hide_note(CHAR_DATA *ch, const Note &note)
{
	time_t last_read;

	if (is_npc(ch))
		return true;

	switch (note.type)
	{
		case NOTE_NOTE:
			last_read = ch->pcdata->last_note;
			break;
		case NOTE_IDEA:
			last_read = ch->pcdata->last_idea;
			break;
		case NOTE_PENALTY:
			last_read = ch->pcdata->last_penalty;
			break;
		case NOTE_NEWS:
			last_read = ch->pcdata->last_news;
			break;
		case NOTE_CHANGES:
			last_read = ch->pcdata->last_changes;
			break;
		default:
			return true;
	}

	if (note.timestamp <= last_read)
		return true;

	if (!str_cmp(ch->name, note.sender.c_str()))
		return true;

	if (!is_note_to(ch, note.sender.c_str(), note.to_list.c_str()))
		return true;

	return false;
}

/// Updates the last read timestamp of the type-specific note related to the character. 
/// @param ch: The character whose note to update.
/// @param stamp: The timestamp of the note when it was read.
/// @param type: The type of the note to update.
void update_read(CHAR_DATA *ch, long stamp, int type)
{
	if (is_npc(ch))
		return;

	switch (type)
	{
		case NOTE_NOTE:
			ch->pcdata->last_note = std::max(static_cast<long>(ch->pcdata->last_note), stamp);
			break;
		case NOTE_IDEA:
			ch->pcdata->last_idea = std::max(static_cast<long>(ch->pcdata->last_idea), stamp);
			break;
		case NOTE_PENALTY:
			ch->pcdata->last_penalty = std::max(static_cast<long>(ch->pcdata->last_penalty), stamp);
			break;
		case NOTE_NEWS:
			ch->pcdata->last_news = std::max(static_cast<long>(ch->pcdata->last_news), stamp);
			break;
		case NOTE_CHANGES:
			ch->pcdata->last_changes = std::max(static_cast<long>(ch->pcdata->last_changes), stamp);
			break;
		default:
			return;
	}
}

/// Processes the character's notes by interpreting the given command. (eg. read, list, delete, send, etc)
/// @param ch: The character interacting with their associated notes.
/// @param argument: A command and its arguments used to describe the process (eg. read all).
/// @param type: The type of note to process.
void parse_note(CHAR_DATA *ch, char *argument, int type)
{
	// TODO: Break this function up into its constituent parts. It's doing like 12 different things.
	BUFFER buffer;
	char buf[MAX_STRING_LENGTH];
	char arg[MAX_INPUT_LENGTH];
	char *list_name;
	int vnum;
	int anum;

	switch (type)
	{
		case NOTE_NOTE:
			list_name = "notes";
			break;
		case NOTE_IDEA:
			list_name = "ideas";
			break;
		case NOTE_PENALTY:
			list_name = "penalties";
			break;
		case NOTE_NEWS:
			list_name = "news";
			break;
		case NOTE_CHANGES:
			list_name = "changes";
			break;
		default:
			return;
	}

	argument = one_argument(argument, arg);
	smash_tilde(argument);

	if (arg[0] == '\0' || !str_prefix(arg, "read"))
	{
		bool fAll;

		if (!str_cmp(argument, "all"))
		{
			fAll = true;
			anum = 0;
		}
		else if (argument[0] == '\0' || !str_prefix(argument, "next"))
		{
			/* read next unread note */

			vnum = 0;

			auto notes = NoteRepository(RS.DbRift);
			auto noteType = notes.FindByType(type);

			for (const auto &note : noteType)
			{
				if (!hide_note(ch, note))
				{
					sprintf(buf, "[%3d] %s: %s\n\r%s\n\rTo: %s\n\r", vnum,
						note.sender.c_str(), note.subject.c_str(), note.date.c_str(), note.to_list.c_str());
					send_to_char(buf, ch);

					page_to_char(note.message.c_str(), ch);

					update_read(ch, note.timestamp, note.type);
					return;
				}
				else if (is_note_to(ch, note.sender.c_str(), note.to_list.c_str()))
				{
					vnum++;
				}
			}

			sprintf(buf, "You have no unread %s.\n\r", list_name);
			send_to_char(buf, ch);
			return;
		}
		else if (is_number(argument))
		{
			fAll = false;
			anum = atoi(argument);
		}
		else
		{
			send_to_char("Read which number?\n\r", ch);
			return;
		}

		vnum = 0;

		auto notes = NoteRepository(RS.DbRift);
		auto noteType = notes.FindByType(type);

		for (const auto &note : noteType)
		{
			if (is_note_to(ch, note.sender.c_str(), note.to_list.c_str()) && (vnum++ == anum))
			{
				sprintf(buf, "[%3d] %s: %s\n\r%s\n\rTo: %s\n\r", anum,
					note.sender.c_str(), note.subject.c_str(), note.date.c_str(), note.to_list.c_str());
				send_to_char(buf, ch);

				page_to_char(note.message.c_str(), ch);
				update_read(ch, note.timestamp, note.type);
				return;
			}
		}

		sprintf(buf, "There aren't that many %s.\n\r", list_name);
		send_to_char(buf, ch);
		return;
	}

	if (!str_prefix(arg, "list"))
	{
		vnum = 0;

		auto notes = NoteRepository(RS.DbRift);
		auto noteType = notes.FindByType(type);

		for (const auto &note : noteType)
		{
			if (is_note_to(ch, note.sender.c_str(), note.to_list.c_str()))
			{
				sprintf(buf, "[%3d%s] %s: %s\n\r", vnum, hide_note(ch, note) ? " " : "N",
					note.sender.c_str(), note.subject.c_str());
				send_to_char(buf, ch);
				vnum++;
			}
		}

		if (!vnum)
		{
			switch (type)
			{
				case NOTE_NOTE:
					send_to_char("There are no notes for you.\n\r", ch);
					break;
				case NOTE_IDEA:
					send_to_char("There are no ideas for you.\n\r", ch);
					break;
				case NOTE_PENALTY:
					send_to_char("There are no penalties for you.\n\r", ch);
					break;
				case NOTE_NEWS:
					send_to_char("There is no news for you.\n\r", ch);
					break;
				case NOTE_CHANGES:
					send_to_char("There are no changes for you.\n\r", ch);
					break;
			}
		}

		return;
	}

	if (!str_prefix(arg, "remove"))
	{
		if (!is_number(argument))
		{
			send_to_char("Note remove which number?\n\r", ch);
			return;
		}

		anum = atoi(argument);
		vnum = 0;

		auto notes = NoteRepository(RS.DbRift);
		auto noteType = notes.FindByType(type);

		for (const auto &note : noteType)
		{
			if (!str_cmp(ch->true_name, note.sender.c_str()) && vnum++ == anum)
			{
				auto removed = notes.Remove(note.timestamp, note.sender);
				if (!removed)
					RS.Logger.Warn("Parse_note: failed to remove note from {} to {}.", note.sender, note.to_list);

				send_to_char("Ok.\n\r", ch);
				return;
			}
		}

		send_to_char("You must provide the number of a note you have written to remove.\n\r", ch);
		return;
	}

	if (!str_prefix(arg, "delete") && get_trust(ch) >= MAX_LEVEL - 2)
	{
		if (!is_number(argument))
		{
			send_to_char("Note delete which number?\n\r", ch);
			return;
		}

		anum = atoi(argument);
		vnum = 0;

		auto notes = NoteRepository(RS.DbRift);
		auto noteType = notes.FindByType(type);

		for (const auto &note : noteType)
		{
			if (is_note_to(ch, note.sender.c_str(), note.to_list.c_str()) && vnum++ == anum)
			{
				auto removed = notes.Remove(note.timestamp, note.sender);
				if (!removed)
					RS.Logger.Warn("Parse_note: failed to remove note from {} to {}.", note.sender, note.to_list);

				send_to_char("Ok.\n\r", ch);
				return;
			}
		}

		sprintf(buf, "There aren't that many %s.\n\r", list_name);
		send_to_char(buf, ch);
		return;
	}

	/* below this point only certain people can edit notes */
	if ((type == NOTE_NEWS && !is_trusted(ch, ANGEL)) || (type == NOTE_CHANGES && !is_trusted(ch, CREATOR)))
	{
		sprintf(buf, "You aren't high enough level to write %s.", list_name);
		send_to_char(buf, ch);
		return;
	}

	if (!str_cmp(arg, "+"))
	{
		note_attach(ch, type);

		if (ch->pnote->type != type)
		{
			send_to_char("You already have a different note in progress.\n\r", ch);
			return;
		}

		if (strlen(ch->pnote->text) + strlen(argument) >= 4096)
		{
			send_to_char("Note too long.\n\r", ch);
			return;
		}

		buffer.add(ch->pnote->text);
		buffer.add(argument);
		buffer.add("\n\r");

		free_pstring(ch->pnote->text);
		ch->pnote->text = palloc_string(buffer.str());

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (!str_cmp(arg, "-"))
	{
		int len;
		bool found= false;

		note_attach(ch, type);

		if (ch->pnote->type != type)
		{
			send_to_char("You already have a different note in progress.\n\r", ch);
			return;
		}

		if (ch->pnote->text == nullptr || ch->pnote->text[0] == '\0')
		{
			send_to_char("No lines left to remove.\n\r", ch);
			return;
		}

		snprintf(buf, sizeof(buf), "%s", ch->pnote->text);

		for (len = strlen(buf); len > 0; len--)
		{
			if (buf[len] == '\r')
			{
				if (!found) /* back it up */
				{
					if (len > 0)
						len--;

					found = true;
				}
				else /* found the second one */
				{
					buf[len + 1] = '\0';

					free_pstring(ch->pnote->text);
					ch->pnote->text = palloc_string(buf);
					return;
				}
			}
		}

		buf[0] = '\0';

		free_pstring(ch->pnote->text);
		ch->pnote->text = palloc_string(buf);
		return;
	}

	if (!str_prefix(arg, "subject"))
	{
		note_attach(ch, type);

		if (ch->pnote->type != type)
		{
			send_to_char("You already have a different note in progress.\n\r", ch);
			return;
		}

		free_pstring(ch->pnote->subject);
		ch->pnote->subject = palloc_string(argument);

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (!str_prefix(arg, "to"))
	{
		note_attach(ch, type);
		if (ch->pnote->type != type)
		{
			send_to_char("You already have a different note in progress.\n\r", ch);
			return;
		}

		if (is_name("all", argument)
			&& !is_immortal(ch)
			&& !is_heroimm(ch)
			&& ch->pcdata->induct != CABAL_LEADER)
		{
			send_to_char("Sorry, you can't do that!\n\r", ch);
			return;
		}

		if (is_number(argument) && !is_immortal(ch))
		{
			send_to_char("You can't do that.\n\r", ch);
			return;
		}

		free_pstring(ch->pnote->to_list);
		ch->pnote->to_list = palloc_string(argument);

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (!str_prefix(arg, "clear"))
	{
		if (ch->pnote != nullptr)
		{
			free_note(ch->pnote);
			ch->pnote = nullptr;
		}

		send_to_char("Ok.\n\r", ch);
		return;
	}

	if (!str_prefix(arg, "show"))
	{
		if (ch->pnote == nullptr)
		{
			send_to_char("You have no note in progress.\n\r", ch);
			return;
		}

		if (ch->pnote->type != type)
		{
			send_to_char("You aren't working on that kind of note.\n\r", ch);
			return;
		}

		// A string. The subject and the list of recipients are each kept as the
		// rest of an input line, with nothing holding them shorter, and an input
		// line is as long as buf. Either of them with the sender's name in front
		// was enough to write past the end of it.
		auto heading = fmt::sprintf("%s: %s\n\rTo: %s\n\r", ch->pnote->sender, ch->pnote->subject, ch->pnote->to_list);
		send_to_char(heading.c_str(), ch);
		send_to_char(ch->pnote->text, ch);
		return;
	}

	if (!str_prefix(arg, "post") || !str_prefix(arg, "send"))
	{
		char *strtime;

		if (ch->pnote == nullptr)
		{
			send_to_char("You have no note in progress.\n\r", ch);
			return;
		}

		if (ch->pnote->type != type)
		{
			send_to_char("You aren't working on that kind of note.\n\r", ch);
			return;
		}

		if (!str_cmp(ch->pnote->to_list, ""))
		{
			send_to_char("You need to provide a recipient (name, all, or immortal).\n\r", ch);
			return;
		}

		if (!str_cmp(ch->pnote->subject, ""))
		{
			send_to_char("You need to provide a subject.\n\r", ch);
			return;
		}

		if (is_affected_prof(ch, "note_written") && !is_immortal(ch))
		{
			send_to_char("You have written a note too recently.\n\r", ch);
			return;
		}

		ch->pnote->next = nullptr;
		strtime = ctime(&current_time);
		strtime[strlen(strtime) - 1] = '\0';
		ch->pnote->date = palloc_string(strtime);
		ch->pnote->date_stamp = current_time;

		append_note(ch->pnote);
		ch->pnote = nullptr;
		send_to_char("Note sent.\n\r", ch);
		add_prof_affect(ch, "note_written", 4, true);
		return;
	}

	send_to_char("You can't do that.\n\r", ch);
}

/// Creates a note by preferably recycling old ones.
/// @returns A new note
NOTE_DATA *new_note()
{
	NOTE_DATA *note;

	if (note_free == nullptr)
	{
		note = new NOTE_DATA;
	}
	else
	{
		note = note_free;
		note_free = note_free->next;
	}

	note->valid = true;
	return note;
}

/// Frees a note by recycling it.
/// @param note: The note to recycle.
void free_note(NOTE_DATA *note)
{
	if (!(note != nullptr && note->valid))
		return;

	free_pstring(note->text);
	free_pstring(note->subject);
	free_pstring(note->to_list);
	free_pstring(note->date);
	free_pstring(note->sender);

	note->valid = false;
	note->next = note_free;
	note_free = note;
}
