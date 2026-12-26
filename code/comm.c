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
 *  Thanks to abaddon for proof-reading our comm.c and pointing out bugs.  *
 *  Any remaining bugs are, of course, our work, not his.  :)              *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 ***************************************************************************/

/***************************************************************************
 *  ROM 2.4 is copyright 1993-1996 Russ Taylor                             *
 *  ROM has been brought to you by the ROM consortium                      *
 *      Russ Taylor (rtaylor@pacinfo.com)                                  *
 *      Gabrielle Taylor (gtaylor@pacinfo.com)                             *
 *      Brian Moore (rom@rom.efn.org)                                      *
 *  By using this code, you have agreed to follow the terms of the         *
 *  ROM license, in the file Tartarus/doc/rom.license                      *
 ***************************************************************************/

/***************************************************************************
 *       Tartarus code is copyright (C) 1997-1998 by Daniel Graham         *
 *  In using this code you agree to comply with the Tartarus license       *
 *       found in the file /Tartarus/doc/tartarus.doc                      *
 ***************************************************************************/

/*
 * This file contains all of the OS-dependent stuff:
 *   startup, signals, BSD sockets for tcp/ip, i/o, timing.
 *
 * The data flow for input is:
 *    Game_loop ---> Read_from_descriptor ---> Read
 *    Game_loop ---> Read_from_buffer
 *
 * The data flow for output is:
 *    Game_loop ---> Process_Output ---> Write_to_descriptor -> Write
 *
 * The OS-dependent functions are Read_from_descriptor and Write_to_descriptor.
 * -- Furey  26 Jan 1993
 */

#include <sys/types.h>
#include <sys/time.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include "merc.h"
#include "entity/handles.h"
#include "entity/list_cursor.h"
#include "comm.h"
#include "persisted_enum.h"
#include "recycle.h"
#include "tables.h"
#include "olc.h"
#include "interp.h"
#include "act_comm.h"
#include "act_info.h"
#include "save.h"
#include "dioextra.h"
#include "mspec.h"
#include "pstring.h"
#include "handler.h"
#include "./repositories/playerrepository.h"
#include "characterClasses/sorcerer.h"
#include "act_wiz.h"
#include "alias.h"
#include "ban.h"
#include "update.h"
#include "fight.h"
#include "skills.h"
#include "db.h"
#include "devextra.h"
#include "magic.h"
#include "misc.h"
#include "editor.h"
#include "chardef.h"
#include "const.h"
#include "titles.h"
#include "utility.h"
#include "note.h"
#include "help.h"
#include "lookup.h"
#include "./include/spdlog/fmt/bundled/format.h"
#include "./include/spdlog/fmt/bundled/printf.h"

/*
 * Global variables.
 */
DescriptorList descriptor_list;	/* All open descriptors		*/
bool god;						  /* All new chars are gods!	*/
bool merc_down;					  /* Shutdown					*/
bool rebooting= false;
int reboot_num = -1;
bool wizlock= false;	/* Game is wizlocked		*/
bool newlock= false;	/* Game is newlocked		*/
bool MOBtrigger = true; /* act() switch				*/
char str_boot_time[MAX_INPUT_LENGTH];
time_t current_time; /* time of this pulse		*/
int mPort;

bool bDebug = false;

int init_socket(int port)
{
	static struct sockaddr_in sa_zero;
	struct sockaddr_in sa;
	int x = 1;
	int fd;
	int done = 0;

BIND_AGAIN:

	if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
	{
		RS.Logger.Error("Init_socket: socket: {}", std::strerror(errno));
		exit(0);
	}

	if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (char *)&x, sizeof(x)) < 0)
	{
		RS.Logger.Error("Init_socket: SO_REUSEADDR: {}", std::strerror(errno));
		close(fd);
		exit(0);
	}
	/*
	#ifdef SO_DONTLINGER
		{
		struct	linger	ld;

		ld.l_onoff  = 1;
		ld.l_linger = 1000;

		if ( setsockopt( fd, SOL_SOCKET, SO_DONTLINGER,
		(char *) &ld, sizeof(ld) ) < 0 )
		{
			RS.Logger.Error("Init_socket: SO_DONTLINGER: {}", std::strerror(errno));
			close(fd);
			exit( SAFE_EXIT );
		}
		}
	#endif
	*/
	sa = sa_zero;
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);

	if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0)
	{
		RS.Logger.Warn("Init_socket: bind: {}", std::strerror(errno));
		if (--done < 0)
		{
			fprintf(stderr, "Unable to allocate port.  Exiting.\n\r");
			close(fd);
			exit(0);
		}
		else
		{
			sleep(10);
			goto BIND_AGAIN;
		}
	}

	if (listen(fd, 3) < 0)
	{
		RS.Logger.Warn("Init_socket: listen: {}", std::strerror(errno));
		close(fd);
		exit(0);
	}

	return fd;
}

void init_descriptor(int control)
{
	char buf[MAX_STRING_LENGTH];
	DESCRIPTOR_DATA *dnew;
	struct sockaddr_in sock;
	struct hostent *from;
	int desc;
	int size;

	size = sizeof(sock);
	getsockname(control, (struct sockaddr *)&sock, (socklen_t *)&size);

	if ((desc = accept(control, (struct sockaddr *)&sock, (socklen_t *)&size)) < 0)
	{
		RS.Logger.Warn("Init_descriptor: accept: {}", std::strerror(errno));
		return;
	}

	if (fcntl(desc, F_SETFL, FNDELAY) == -1)
	{
		RS.Logger.Warn("Init_descriptor: fcntl FNDELAY: {}", std::strerror(errno));
		return;
	}

#ifndef _WIN32  /* windows doesn't lock files like this so we should be able to bypass */
	if (fcntl(desc, F_SETFL, FNDELAY) == -1)
	{
		RS.Logger.Warn("Init_descriptor: fcntl FNDELAY: {}", std::strerror(errno));
		return;
	}
#endif

	/*
	 * Cons a new descriptor.
	 */
	dnew = new_descriptor();
	dnew->descriptor = desc;
	dnew->connected = CON_GET_NAME;
	dnew->showstr_head = nullptr;
	dnew->showstr_point = nullptr;
	dnew->outsize = 2000;
	dnew->pEdit = nullptr;	  /* OLC */
	dnew->pString = nullptr; /* OLC */
	dnew->editor = 0;	  /* OLC */
	dnew->outbuf = new char[dnew->outsize];
	dnew->outtop = 0;

	size = sizeof(sock);

	if (getpeername(desc, (struct sockaddr *)&sock, (socklen_t *)&size) < 0)
	{
		RS.Logger.Warn("Init_descriptor: getpeername: {}", std::strerror(errno));
		dnew->host = palloc_string("(unknown)");
	}
	else
	{
		/*
		 * Would be nice to use inet_ntoa here but it takes a struct arg,
		 * which ain't very compatible between gcc and system libraries.
		 */
		int addr;

		addr = ntohl(sock.sin_addr.s_addr);

		// buf is both the subject of the banned-range check below and the host
		// string used when the reverse lookup fails, so it has to be built here
		// rather than formatted straight into the log line.
		sprintf(buf, "%d.%d.%d.%d", (addr >> 24) & 0xFF, (addr >> 16) & 0xFF, (addr >> 8) & 0xFF, (addr)&0xFF);

		RS.Logger.Info("Sock.sinaddr:  {}", buf);

		if (strstr(buf, "204.82.56."))
		{
			RS.Logger.Info("DNS lookup refused. Forbidding access.");
			write_to_descriptor(desc, "Your site has been banned from this mud due to DNS problems.\n\r", 0);

			close(desc);
			free_descriptor(dnew);
			return;
		}

		if ((from = gethostbyaddr((char *)&sock.sin_addr, sizeof(sock.sin_addr), AF_INET)) != nullptr)
		{
			dnew->host = palloc_string(from->h_name);
			dnew->type = 0;
		}
		else
		{
			dnew->host = palloc_string(buf);
			dnew->type = 1;
		}
	}

	/*
	 * Swiftest: I added the following to ban sites.  I don't
	 * endorse banning of sites, but Copper has few descriptors now
	 * and some people from certain sites keep abusing access by
	 * using automated 'autodialers' and leaving connections hanging.
	 *
	 * Furey: added suffix check by request of Nickel of HiddenWorlds.
	 */
	if (check_ban(dnew->host, NBAN_ALL, dnew->type))
	{
		write_to_descriptor(desc, "Your site has been banned from this mud.\n\r", 0);

		close(desc);
		free_descriptor(dnew);
		return;
	}
	/*
	 * Init descriptor data.
	 */
	// Ownership moves to the list here, not in new_descriptor: everything above
	// this point can still reject the connection and delete it outright.
	descriptor_list.push_back(std::unique_ptr<DESCRIPTOR_DATA>(dnew));
	dnew->globalNode = std::prev(descriptor_list.end());

	/*
	 * Send the greeting.
	 */
	// If there is one. LoadGreetingScreen only warns when the banner file is
	// missing, and leaves this null; the first connection then read through it.
	if (help_greeting != nullptr)
	{
		if (help_greeting[0] == '.')
			write_to_buffer(dnew, help_greeting + 1, 0);
		else
			write_to_buffer(dnew, help_greeting, 0);
	}
}

void ClosePendingConnections()
{
	// Closing a playing connection tells the room that the character lost
	// their link, and that can overflow, and so mark, a connection the walk has
	// already passed. So walk again until a pass closes nothing. Every pass
	// that continues has closed at least one connection, so this ends.
	bool closedAny = true;

	while (closedAny)
	{
		closedAny = false;

		// Protected rather than plain: close_socket erases the node it closes.
		for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
		{
			DESCRIPTOR_DATA *d = walk.Current();

			if (d->closePending)
			{
				close_socket(d);
				closedAny = true;
			}
		}
	}
}

void close_socket(DESCRIPTOR_DATA *dclose)
{
	CHAR_DATA *ch;
	char buf[MAX_STRING_LENGTH];

	if (dclose->outtop > 0)
		process_output(dclose, false);

	DESCRIPTOR_DATA *snooper = Deref(dclose->snoop_by);

	if (snooper != nullptr)
	{
		write_to_buffer(snooper, "Your victim has left the game.\n\r", 0);
	}

	if ((ch = Deref(dclose->character)) != nullptr)
	{
		RS.Logger.Info("Closing link to {}.", ch->name);

		/* cut down on wiznet spam when rebooting */
		if (dclose->connected == CON_PLAYING && !merc_down)
		{
			int ftime = current_time - ch->last_fight_time;
			if (ch->invis_level < 51)
				act("$n has lost $s link.", ch, nullptr, nullptr, TO_ROOM);

			CHAR_DATA *lastOpponent = Deref(ch->last_fight_opponent);

			sprintf(buf, "$N has lost $S link (Last fought %s %d %s ago).",
				lastOpponent != nullptr ? lastOpponent->true_name : "nobody",
				ch->last_fight_time ? ftime > 600 ? (int)(ftime / 60) : ftime : -1,
				ftime > 600 ? "minutes" : "seconds");
			wiznet(buf, ch, nullptr, WIZ_LINKS, 0, get_trust(ch));
		}
		else
		{
			free_char(Deref(dclose->original) ? Deref(dclose->original) : Deref(dclose->character));
		}
	}

	close(dclose->descriptor);

	// A descriptor that was never linked (init_descriptor's ban paths build
	// these, as do the test fixtures) has no node to erase. Nothing owns it
	// either, so it is the caller's to delete.
	if (dclose->globalNode == DescriptorList::iterator{})
	{
		RS.Logger.Warn("Close_socket: dclose was not on the descriptor list.");
		return;
	}

	// Advance the walks before the erase, while the node still links to its
	// successor. The erase is also the destruction point, so this is the last
	// moment `dclose` is readable. This subsumes the hand-written
	// `if (d_next == dclose) d_next = d_next->next;` that guarded exactly one
	// loop. Every walk over descriptor_list is covered now.
	OwningCursorRegistry<DESCRIPTOR_DATA>::Advance(dclose->globalNode);

	descriptor_list.erase(dclose->globalNode);
}

bool read_from_descriptor(DESCRIPTOR_DATA *d)
{
	unsigned int iStart;

	/* Hold horses if pending command already. */
	if (d->incomm[0] != '\0')
		return true;

	/* Check for overflow. */
	iStart = strlen(d->inbuf);
	if (iStart >= sizeof(d->inbuf) - 10)
	{
		RS.Logger.Info("{} input overflow!", d->host);

		write_to_descriptor(d->descriptor, "\n\r*** PUT A LID ON IT!!! ***\n\r", 0);
		return false;
	}

	for (;;)
	{
		int nRead = read(d->descriptor, d->inbuf + iStart, sizeof(d->inbuf) - 10 - iStart);

		if (nRead > 0)
		{
			iStart += nRead;

			if (d->inbuf[iStart - 1] == '\n' || d->inbuf[iStart - 1] == '\r')
				break;
		}
		else if (nRead == 0)
		{
			RS.Logger.Info("EOF encountered on read.");
			return false;
		}
		else if (errno == EAGAIN)
		{
			break;
		}
		else
		{
			RS.Logger.Warn("Init_descriptor: read: {}", std::strerror(errno));
			return false;
		}
	}

	d->inbuf[iStart] = '\0';
	return true;
}

/*
 * Transfer one line from input buffer to input line.
 */
void read_from_buffer(DESCRIPTOR_DATA *d)
{
	int i, j, k;

	/*
	 * Hold horses if pending command already.
	 */
	if (d->incomm[0] != '\0')
		return;

	/*
	 * Look for at least one new line.
	 */
	for (i = 0; d->inbuf[i] != '\n' && d->inbuf[i] != '\r'; i++)
	{
		if (d->inbuf[i] == '\0')
			return;
	}

	/*
	 * Canonical input processing.
	 */
	for (i = 0, k = 0; d->inbuf[i] != '\n' && d->inbuf[i] != '\r'; i++)
	{
		// MAX_INPUT_LINE and not the size of incomm: see comm.h for why a line
		// is held shorter than the buffer it is read into. This was
		// MAX_INPUT_LENGTH - 2.
		static_assert(MAX_INPUT_LINE <= MAX_INPUT_LENGTH - 2, "incomm also holds a terminator");

		if (k >= MAX_INPUT_LINE)
		{
			write_to_descriptor(d->descriptor, "Line too long.\n\r", 0);

			/* skip the rest of the line */
			for (; d->inbuf[i] != '\0'; i++)
			{
				if (d->inbuf[i] == '\n' || d->inbuf[i] == '\r')
					break;
			}

			d->inbuf[i] = '\n';
			d->inbuf[i + 1] = '\0';
			break;
		}

		if (d->inbuf[i] == '\b' && k > 0)
			--k;
		else if (isascii(d->inbuf[i]) && isprint(d->inbuf[i]))
			d->incomm[k++] = d->inbuf[i];
	}

	/*
	 * Finish off the line.
	 */
	if (k == 0)
		d->incomm[k++] = ' ';

	d->incomm[k] = '\0';

	/*
	 * Do '!' substitution.
	 */
	if (d->incomm[0] == '!')
		strcpy(d->incomm, d->inlast);
	else
		strcpy(d->inlast, d->incomm);

	/*
	 * Shift the input buffer.
	 */
	while (d->inbuf[i] == '\n' || d->inbuf[i] == '\r')
		i++;
	for (j = 0; (d->inbuf[j] = d->inbuf[i + j]) != '\0'; j++)
		;
	return;
}

const char *get_battle_condition(CHAR_DATA *victim, int percent)
{

	AFFECT_DATA *b_af = affect_find(victim->affected, gsn_bluff);

	if (b_af != nullptr)
		percent *= (b_af->modifier * 3);

	if (percent >= 100)
		return "is in perfect condition.";
	else if (percent >= 90)
		return "has a few scratches.";
	else if (percent >= 75)
		return "has some small wounds.";
	else if (percent >= 50)
		return "is covered in bleeding wounds.";
	else if (percent >= 30)
		return "is gushing blood.";
	else if (percent >= 15)
		return "is writhing in pain.";
	else if (percent >= 0)
		return "is convulsing on the ground.";
	else
		return "is nearly dead.";
}

/*
 * Low level output function.
 */
bool process_output(DESCRIPTOR_DATA *d, bool fPrompt)
{
	/*
	 * Bust a prompt.
	 */
	if (!merc_down && d->showstr_point)
	{
		write_to_buffer(d, "[Hit Return to continue]\n\r", 0);
	}
	else if (d->pString != nullptr)
	{
		write_to_buffer(d, "EDIT> ", 0);
	}
	else if (!merc_down && fPrompt && d->connected == CON_PLAYING)
	{
		CHAR_DATA *ch;
		CHAR_DATA *victim;

		ch = Deref(d->character);

		// A connection in CON_PLAYING normally has a character, but the handle
		// expires as soon as anything frees it. There is nobody to write a
		// prompt for, so report the failure and let the caller close the link.
		if (ch == nullptr)
			return false;

		/* battle prompt */
		if ((victim = Deref(ch->fighting)) != nullptr)
		{
			int percent;
			char wound[100];
			char buf[MAX_STRING_LENGTH];

			if (victim->max_hit > 0)
				percent = victim->hit * 100 / victim->max_hit;
			else
				percent = -1;

			sprintf(wound, "%s", get_battle_condition(victim, percent));

			sprintf(buf, "%s %s \n\r",
				(can_see(ch, victim)) ? (is_npc(victim) ? victim->short_descr : pers(victim, ch)) : "Someone",
				wound);
			buf[0] = UPPER(buf[0]);
			write_to_buffer(d, buf, 0);

			if (is_immortal(ch))
			{
				sprintf(buf, "(Waiting: %d)\n\r", (ch->wait / PULSE_VIOLENCE));
				write_to_buffer(d, buf, 0);
			}
		}

		CHAR_DATA *original = Deref(d->original);

		// Re-read rather than reusing the local above. The write_to_buffer calls
		// in the battle prompt could overflow the output buffer, and that used to
		// close the socket and free the character on the spot. An overflow only
		// marks the connection now, but the guard below does not rely on that.
		ch = original ? original : Deref(d->character);

		// The re-read exists to produce this null. Acting on it is the other
		// half of the guard: everything below dereferences the result.
		if (ch == nullptr)
			return false;

		if (!IS_SET(ch->comm, COMM_COMPACT))
			write_to_buffer(d, "\n\r", 2);
		if (!is_npc(ch) && ch->pcdata->entering_text)
			write_to_buffer(d, ": ", 2);
		else if (IS_SET(ch->comm, COMM_PROMPT))
		{
			// The prompt is drawn for the body being driven rather than for the
			// player driving it, so this is deliberately not the local above.
			// It is resolved again because the write just made used to be able
			// to free it. An overflow only marks the connection now; the re-read
			// stays.
			CHAR_DATA *prompted = Deref(d->character);

			if (prompted == nullptr)
				return false;

			bust_a_prompt(prompted);
		}

		if (IS_SET(ch->comm, COMM_TELNET_GA))
			write_to_buffer(d, go_ahead_str, 0);
	}

	/*
	 * Short-circuit if nothing to write.
	 */
	if (d->outtop == 0)
		return true;

	/*
	 * Snoop-o-rama.
	 */
	DESCRIPTOR_DATA *snooper = Deref(d->snoop_by);

	if (snooper != nullptr)
	{
		CHAR_DATA *snooped = Deref(d->character);

		if (snooped != nullptr)
			write_to_buffer(snooper, snooped->name, 0);

		write_to_buffer(snooper, "> ", 2);
		write_to_buffer(snooper, d->outbuf, d->outtop);
	}

	/*
	 * OS-dependent output.
	 *
	 * now done at output_buffer( ) to deal with color codes.
	 * - Wreck
	 */
	/*    return output_buffer( d );*/
	if (!write_to_descriptor(d->descriptor, d->outbuf, d->outtop))
	{
		d->outtop = 0;
		return false;
	}
	else
	{
		d->outtop = 0;
		return true;
	}
}

/*
   Player customizable prompts. -Dev
 */
void bust_a_prompt(CHAR_DATA *ch)
{
	char buf[MAX_STRING_LENGTH];
	char buf2[MAX_STRING_LENGTH], buf3[MSL];
	/*const*/ char *str, *orig;
	const char *i = nullptr;
	char *point;
	char doors[MAX_INPUT_LENGTH];
	EXIT_DATA *pexit;
	int number_people;
	const char *dir_name[] = {"N", "E", "S", "W", "U", "D"};
	int door;
	point = buf;
	bool truncated = false;

	// Nothing below bounds a write into buf. The prompt is player authored and the
	// substitutions splice in room names, exit lists and cabal names, so a long
	// enough prompt runs off the end. Stop one byte short so the terminator fits.
	char *const limit = buf + sizeof(buf) - 1;

	if (is_npc(ch)
		|| !str_cmp(ch->prompt, "")
		|| !str_cmp(ch->prompt, "<%hhp %mm %vmv> ")
		|| !str_cmp(ch->prompt, "<%hhp %mm %vmv>"))
	{
		sprintf(buf, "%s<%dhp %dm %dmv>%s ", get_char_color(ch, "prompt"), ch->hit, ch->mana, ch->move, END_COLOR(ch));
		send_to_char(buf, ch);
		return;
	}

	if (IS_SET(ch->comm, COMM_AFK))
		send_to_char("<AFK> ", ch);

	sprintf(buf2, "%s%s%s", get_char_color(ch, "prompt"), ch->prompt, END_COLOR(ch));
	strcpy(&buf3[0], &buf2[0]);
	orig = &buf3[0];
	str = orig;

	while (*str != '\0' && !truncated)
	{
		if (*str != '%')
		{
			if (point >= limit)
			{
				truncated = true;
				break;
			}

			*point++ = *str++;
			continue;
		}

		++str;

		switch (*str)
		{
			case 'e':
				doors[0] = '\0';

				for (door = 0; door < 6; door++)
				{
					if ((pexit = ch->in_room->exit[door]) != nullptr
						&& pexit->u1.to_room != nullptr
						&& can_see_room(ch, pexit->u1.to_room)
						&& !IS_SET(pexit->exit_info, EX_NONOBVIOUS)
						&& (!IS_SET(pexit->exit_info, EX_CLOSED) || is_immortal(ch)))
					{
						strcat(doors, dir_name[door]);
					}
				}

				// TODO: this used to end by appending "none" when no exit was seen
				// or the character was blind -- to buf, with strcat, while buf is
				// being filled through `point` and has no terminator yet. The word
				// went to the first zero byte the stack happened to hold, which can
				// be past the end of buf, and when it did land inside buf the rest
				// of the prompt was written over it: it has never been displayed.
				// The write is gone and what the player sees is unchanged. Showing
				// "none" for a room with no exits, and hiding the exits from a
				// blind character, was plainly the intent and is not what the game
				// has ever done, so it is a decision and not part of this repair.

				sprintf(buf2, "%s", doors);
				i = buf2;
				break;
			case 'c':
				sprintf(buf2, "%s", "\n\r");
				i = buf2;
				break;
			case 'h':
				sprintf(buf2, "%d", ch->hit);

				i = buf2;
				break;
			case 'H':
				sprintf(buf2, "%d", ch->max_hit);
				i = buf2;
				break;
			case 'm':
				sprintf(buf2, "%d", ch->mana);
				i = buf2;
				break;
			case 'M':
				sprintf(buf2, "%d", ch->max_mana);
				i = buf2;
				break;
			case 'L':
				if (ch->wait > 1)
					sprintf(buf2, "+");
				else
					sprintf(buf2, "-");

				i = buf2;
				break;
			case 'v':
				sprintf(buf2, "%d", ch->move);
				i = buf2;
				break;
			case 'V':
				sprintf(buf2, "%d", ch->max_move);
				i = buf2;
				break;
			case '1':
				if (ch->max_hit == 0)
					sprintf(buf2, "0%%");
				else
					sprintf(buf2, "%d%s", (100 * ch->hit) / ch->max_hit, "%");

				i = buf2;
				break;
			case '2':
				if (ch->max_mana == 0)
					sprintf(buf2, "0%%");
				else
					sprintf(buf2, "%d%s", (100 * ch->mana) / ch->max_mana, "%");

				i = buf2;
				break;
			case '3':
				if (ch->max_move == 0)
					sprintf(buf2, "0%%");
				else
					sprintf(buf2, "%d%s", (100 * ch->move) / ch->max_move, "%");

				i = buf2;
				break;
			case 'x':
				sprintf(buf2, "%d", ch->exp);
				i = buf2;
				break;
			case 'X':
				sprintf(buf2, "%d", is_npc(ch) ? 0 : ch->level * exp_per_level(ch) - ch->exp);
				i = buf2;
				break;
			case 'g':
				sprintf(buf2, "%ld", ch->gold);
				i = buf2;
				break;
			case 'a':
				sprintf(buf2, "%s", is_good(ch) ? "good" : is_evil(ch) ? "evil" : "neutral");
				i = buf2;
				break;
			case 'r':
				if (ch->in_room != nullptr)
				{
					sprintf(buf2, "%s",
						((!is_npc(ch) && IS_SET(ch->act, PLR_HOLYLIGHT))
							|| (!is_affected_by(ch, AFF_BLIND) && !room_is_dark(ch->in_room)))
								? get_room_name(ch->in_room)
								: "darkness");
				}
				else
				{
					sprintf(buf2, " ");
				}

				i = buf2;
				break;
			case 'R':
				if (is_immortal(ch) && ch->in_room != nullptr)
					sprintf(buf2, "%d", ch->in_room->vnum);
				else
					sprintf(buf2, " ");

				i = buf2;
				break;
			case 'z':
				if (is_immortal(ch) && ch->in_room != nullptr)
					sprintf(buf2, "%s", ch->in_room->area->name);
				else
					sprintf(buf2, " ");

				i = buf2;
				break;
			case 'p':
				if (is_immortal(ch) && ch->in_room != nullptr)
				{
					number_people = 0;

					// Counting only. Nothing here can close a connection.
					for (auto &owned : descriptor_list)
					{
						CHAR_DATA *wch = Deref(owned->character);

						if (wch == nullptr)
							continue;

						if (owned->connected == CON_PLAYING
							&& wch->in_room != nullptr
							&& wch->in_room->area == ch->in_room->area
							&& !is_immortal(wch))
						{
							number_people++;
						}
					}

					sprintf(buf2, "%i", number_people);
				}
				else
				{
					sprintf(buf2, " ");
				}

				i = buf2;
				break;
			case 'P':
				if (is_immortal(ch) && ch->in_room != nullptr)
				{
					number_people = 0;
					for (auto &owned : descriptor_list)
					{
						CHAR_DATA *wch = Deref(owned->character);

						if (wch == nullptr)
							continue;

						if (owned->connected == CON_PLAYING
							&& wch->in_room != nullptr
							&& wch->in_room->area == ch->in_room->area
							&& can_see(ch, wch))
						{
							number_people++;
						}
					}

					sprintf(buf2, "%i", number_people);
				}
				else
				{
					sprintf(buf2, " ");
				}

				i = buf2;
				break;
			case 'C':
				if (is_immortal(ch))
				{
					number_people = 0;

					for (auto &owned : descriptor_list)
					{
						if (owned->connected == CON_PLAYING && can_see(ch, Deref(owned->character)))
							number_people++;
					}

					sprintf(buf2, "%i", number_people);
				}
				else
				{
					sprintf(buf2, " ");
				}

				i = buf2;
				break;
			case '%':
				sprintf(buf2, "%%");
				i = buf2;
				break;
			case 'o':
				if (is_editing(ch))
				{
					sprintf(buf2, " (%s - %s)", olc_ed_name(ch), olc_ed_vnum(ch));
					i = buf2;
				}
				else
				{
					// Every other code assigns i on every path. Leaving it alone here
					// meant %o substituted whatever the previous code had produced, or
					// dereferenced null when it was the first code in the prompt.
					i = "";
				}

				break;
			case 't':
				sprintf(buf2, "%d%s %s",
					(time_info.hour % 12 == 0) ? 12 : time_info.hour % 12,
					time_info.half ? ":30" : "",
					(time_info.hour >= 12) ? "pm" : "am");

				i = buf2;
				break;
			case 'q':
				sprintf(buf2, "%d", ch->pcdata->write_next);
				i = buf2;
				break;
			default:
				i = " ";
				break;
		}

		++str;

		while (*i != '\0')
		{
			if (point >= limit)
			{
				truncated = true;
				break;
			}

			*point++ = *i++;
		}
	}

	if (truncated)
		RS.Logger.Warn("Bust_a_prompt: prompt truncated to {} bytes for {}.", (int)(point - buf), ch->name);

	// The literal-character branch above advances point without terminating, so a
	// prompt that does not end in a % substitution leaves buf unterminated. We
	// therefore need to terminate it here so we avoid stack garabage.
	*point = '\0';

	write_to_buffer(Deref(ch->desc), buf, point - buf);
	//   free_pstring(orig);
}

/*
 * output_buffer( descriptor )
 * this function sends output down a socket. Color codes are stripped off
 * is the player is not using color, or converted to ANSI color sequences
 * to provide colored output.
 * When using ANSI, the buffer can become a lot larger due to the (sometimes)
 * lengthy ANSI sequences, thus potentially overflowing the buffer. Therefor
 * *new* buffer is send in chunks.
 * The 'bzero's may seem unnecessary, but i didn't want to take risks.
 *
 * - Wreck
 */

bool output_buffer(DESCRIPTOR_DATA *d)
{
	char buf[MAX_STRING_LENGTH];
	char buf2[128];
	const char *str;
	char *i;
	char *point;
	bool flash= false, o_flash, bold= false, o_bold;
	bool act= false, ok = true, color_code= false;
	int color = 7, o_color;

	/* discard nullptr descriptor */
	if (d == nullptr)
		return false;

	// Safe to hold across the whole rewrite: this function only transforms the
	// buffer, it never writes to one, so nothing here can close the connection.
	CHAR_DATA *ch = Deref(d->character);

	memset(buf, '\0', MAX_STRING_LENGTH);
	point = buf;
	str = d->outbuf;
	o_color = color;
	o_bold = bold;
	o_flash = flash;

	while (*str != '\0' && (str - d->outbuf) < d->outtop)
	{
		if ((int)(point - buf) >= MAX_STRING_LENGTH - 32)
		{
			/* buffer is full, so send it through the socket */
			*point++ = '\0';

			if (!(ok = write_to_descriptor(d->descriptor, buf, strlen(buf))))
				break;

			memset(buf, '\0', MAX_STRING_LENGTH);
			point = buf;
		}

		if (*str != '{')
		{
			color_code= false;
			*point++ = *str++;
			continue;
		}

		if (!color_code && *(str + 1) != '<')
		{
			o_color = color;
			o_bold = bold;
			o_flash = flash;
		}

		color_code = true;
		act= false;
		str++;

		switch (*str)
		{
			case 'x':
				sprintf(buf2, "{");
				break;
			case '-':
				sprintf(buf2, "~");
				break;
			case '<':
				color = o_color;
				bold = o_bold;
				flash = o_flash;
				act = true;
				break;
			case '0':
				color = 0;
				act = true;
				break;
			case '1':
				color = 1;
				act = true;
				break;
			case '2':
				color = 2;
				act = true;
				break;
			case '3':
				color = 3;
				act = true;
				break;
			case '4':
				color = 4;
				act = true;
				break;
			case '5':
				color = 5;
				act = true;
				break;
			case '6':
				color = 6;
				act = true;
				break;
			case '7':
				color = 7;
				act = true;
				break;
			case 'B':
				bold = true;
				act = true;
				break;
			case 'b':
				bold= false;
				act = true;
				break;
			case 'F':
				flash = true;
				act = true;
				break;
			case 'f':
				flash= false;
				act = true;
				break;
			case 'n':
				if (ch && is_ansi(ch))
					sprintf(buf2, "%s", ANSI_NORMAL);
				else
					buf2[0] = '\0';

				bold= false;
				color = 7;
				flash= false;
				break;
			default:
				sprintf(buf2, "{%c", *str);
				break;
		}

		if (act)
		{
			if (ch && is_ansi(ch))
			{
				sprintf(buf2, "%s", color_value_string(color, bold, flash));
				color_code = true;
			}
			else
			{
				buf2[0] = '\0';
			}
		}

		i = buf2;
		str++;
		while ((*point = *i) != '\0')
		{
			++point, ++i;
		}
	}

	*point++ = '\0';
	ok = ok && (write_to_descriptor(d->descriptor, buf, strlen(buf)));
	d->outtop = 0;

	return ok;
}

/*
 * Append onto an output buffer.
 */
void write_to_buffer(DESCRIPTOR_DATA *d, const char *txt, int length)
{
	// A connection waiting to close has nobody left to read what it is told.
	if (d->closePending)
		return;

	/*
	 * Find length in case caller didn't.
	 */
	if (length <= 0)
		length = strlen(txt);

	/*
	 * Initial \n\r if needed.
	 */
	if (d->outtop == 0 && !d->fcommand)
	{
		d->outbuf[0] = '\n';
		d->outbuf[1] = '\r';
		d->outtop = 2;
	}

	/*
	 * Expand the buffer as needed.
	 */
	while (d->outtop + length >= d->outsize)
	{
		char *outbuf;

		if (d->outsize >= 32000)
		{
			// Marked rather than closed. Closing here destroyed the connection,
			// and freed the character on the end of it, inside whatever output
			// call happened to overflow, while its caller still held both. The
			// game loop closes it at the end of the pulse instead, through
			// ClosePendingConnections.
			RS.Logger.Warn("Buffer overflow. Closing at the end of the pulse.\n\r");
			d->outtop = 0;
			d->closePending = true;
			return;
		}

		d->outsize *= 2;
		outbuf = new char[d->outsize];
		strncpy(outbuf, d->outbuf, d->outtop);
		delete[] d->outbuf;
		d->outbuf = outbuf;
	}

	/*
	 * Copy.
	 */
	strcpy(d->outbuf + d->outtop, txt);
	d->outtop += length;
}

/*
 * Lowest level output function.
 * Write a block of text to the file descriptor.
 * If this gives errors on very long blocks (like 'ofind all'),
 *   try lowering the max block size.
 */
bool write_to_descriptor(int desc, char *txt, int length)
{
	int iStart;
	int nWrite;
	int nBlock;

	if (length <= 0)
		length = strlen(txt);

	for (iStart = 0; iStart < length; iStart += nWrite)
	{
		nBlock = std::min(length - iStart, 4096);
		if ((nWrite = write(desc, txt + iStart, nBlock)) < 0)
		{
			RS.Logger.Warn("Write_to_descriptor: write: {}", std::strerror(errno));
			return false;
		}
	}

	return true;
}

/*
 * Deal with sockets that haven't logged in yet.
 */
void nanny(DESCRIPTOR_DATA *d, char *argument)
{
	char buf[MAX_STRING_LENGTH];
	// The stat allocation words. one_argument copies a word of any length into
	// whatever it is handed, and the only bound on a word is the line it came
	// from: argument is d->incomm, which read_from_buffer filled to
	// MAX_INPUT_LENGTH - 2 characters when this was written and fills to
	// MAX_INPUT_LINE now. These were 200 bytes each, so a single
	// long token at that prompt, which is reached before any character has been
	// saved, wrote some 4,400 bytes over this frame. Sized to the line, the copy
	// cannot outrun the buffer. Don't shrink them without bounding the copy.
	char word[MAX_INPUT_LENGTH], tword[MAX_INPUT_LENGTH], cword[MAX_INPUT_LENGTH];
	std::string buffer, namebuf;
	char arg[MAX_INPUT_LENGTH];
	CHAR_DATA *ch;
	OBJ_DATA *fobj; /* For pfile limit bug */
	OBJ_DATA *fobj_next;
	char *pwd;
	char *pwdnew;
	char *p;
	int iClass, race, i, type, sn, modif, modamt;
	bool fOld;
	int dh = 0, col;
	FILE *deadchar;
	char buffile[MAX_STRING_LENGTH];
	int hometown;
	int ele_num = -1, gn = -1;

	while (isspace(*argument))
	{
		argument++;
	}

	ch = Deref(d->character);

	// Read once and dispatched on below, so that the guard and the switch are
	// asking about the same value. Cases assign d->connected to choose the state
	// the next call lands in, which is a different question from this one.
	int state = d->connected;

	// CON_GET_NAME is the one state that runs before a character exists, and it
	// is also the state that attaches one. Every state below it dereferences ch
	// without asking, so a null here is a connection that lost its character and
	// has nothing left to advance.
	if (ch == nullptr && state != CON_GET_NAME)
	{
		RS.Logger.Warn("nanny: connection in state {} has no character. Closing.", state);
		close_socket(d);
		return;
	}

	switch (state)
	{
		case CON_GET_NAME:
			if (argument[0] == '\'')
			{
				argument++;
			}

			if (argument[0] == '\0')
			{
				close_socket(d);
				return;
			}

			namebuf = lowstring(argument);
			namebuf[0] = UPPER(namebuf[0]);
			argument = namebuf.data();

			if (!check_parse_name(argument))
			{
				write_to_buffer(d, "Illegal name, try another.\n\rName: ", 0);
				return;
			}

			sprintf(buffile, "%s/dead_char/%s.plr", RIFT_PLAYER_DIR, argument);

			if ((deadchar = fopen(buffile, "r")) != nullptr)
			{ // 20191006 rezalas - previously this kicked players picking
			// a name of a dead char. Better practice is to notify them to
			// choose again vs 'spanking' them and closing the connection.
				write_to_buffer(d, "This char is dead, choose another name: ", 0);
				return;
			}

			// Looked at before it is read. A save that was cut short is not a
			// file the loader can be let loose on: depending on where it ends,
			// the readers exit the game, wait for ever for a line break, or
			// hand back nothing where a string was expected, and all of that
			// happens here, at the name prompt, before any password. Nor may
			// it be treated as no file at all, or the name would be offered as
			// a new character and the first save would write over what is
			// left. So the connection is told, and closed.
			if (player_file_state(argument) == PlayerFileState::Damaged)
			{
				RS.Logger.Warn("nanny: player file for {} is incomplete; login refused.", argument);
				write_to_buffer(d, "That character's file is damaged and cannot be loaded.\n\r"
					"Please let an immortal know.\n\r", 0);
				close_socket(d);
				return;
			}

			fOld = load_char_obj(d, argument);

			// This is the resolve that gives the rest of the state a character
			// to work with. load_char_obj attaches the one it builds before it
			// can fail, so the null is not expected, and every line below reads
			// through the result without asking again.
			ch = Deref(d->character);

			if (ch == nullptr)
			{
				RS.Logger.Warn("nanny: no character after loading {}. Closing.", argument);
				write_to_buffer(d, "Unable to start a session. Please reconnect.\n\r", 0);
				close_socket(d);
				return;
			}

			if (IS_SET(ch->act, PLR_DENY))
			{
				RS.Logger.Info("Denying access to {}@{}.", argument, d->host);

				write_to_buffer(d, "You are denied access.\n\r", 0);
				close_socket(d);
				return;
			}

			if (check_ban(d->host, NBAN_ALL, d->type) && !IS_SET(ch->act, PLR_PERMIT))
			{
				write_to_buffer(d, "Your site has been banned from this mud.\n\r", 0);
				close_socket(d);
				return;
			}

			if (check_reconnect(d, argument, false))
			{
				fOld = true;
			}
			else
			{
				if (wizlock && (!is_immortal(ch) && !(is_heroimm(ch))))
				{
					write_to_buffer(d, "The game is currently wizlocked.\n\r", 0);
					close_socket(d);
					return;
				}
			}

			if (fOld)
			{
				/* Old player */
				write_to_buffer(d, "Pass: ", 0);
				write_to_buffer(d, echo_off_str, 0);
				d->connected = CON_GET_OLD_PASSWORD;
				return;
			}
			else
			{
				/* New player */
				if (newlock)
				{
					write_to_buffer(d, "The game is newlocked.\n\r", 0);
					close_socket(d);
					return;
				}

				if (check_ban(d->host, NBAN_NEWBIE, d->type))
				{
					write_to_buffer(d, "New players are not allowed from your site.\n\r", 0);
					close_socket(d);
					return;
				}

				sprintf(buf, "Did I get that right, %s (Y/N)? ", argument);
				write_to_buffer(d, buf, 0);

				d->connected = CON_CONFIRM_NEW_NAME;
				return;
			}

			break;
		case CON_LEGIT_NAME:
			switch (*argument)
			{
				case 'Y':
				case 'y':
					break;
				case 'N':
				case 'n':
					write_to_buffer(d, "Thank you.  Please select a more suitable name: ", 0);

					free_char(Deref(d->character));
					d->connected = CON_GET_NAME;
					return;
				default:
					write_to_buffer(d, "Please enter yes or no.\n\r", 0);
					return;
			}

			sprintf(buf, "Give me a password for %s: %s", ch->name, echo_off_str);
			write_to_buffer(d, buf, 0);

			d->connected = CON_GET_NEW_PASSWORD;
			break;
		case CON_GET_OLD_PASSWORD:
			write_to_buffer(d, "\n\r", 2);

			pwd = crypt(argument, ch->pcdata->pwd);
			if (pwd == nullptr)
			{
				write_to_buffer(d, "Unable to process password.\n\r", 0);
				close_socket(d);

				RS.Logger.Warn("Possible issue with crypt lib when player [{}] tried inputting password. Error: {}", ch->name, std::strerror(errno));
				return;
			}

			if (strcmp(pwd, ch->pcdata->pwd))
			{
				write_to_buffer(d, "Wrong password.\n\r", 0);
				/*
				* This  should hopefully handle the pfile obj->limcount bug with bad pwds
				*/
				for (fobj = ch->carrying; fobj != nullptr; fobj = fobj_next)
				{
					fobj_next = fobj->next_content;
					fobj->pIndexData->limcount++; /* Increment count due to drop from */
												/* bad password bug */
				}

				close_socket(d);
				return;
			}

			write_to_buffer(d, echo_on_str, 0);

			if (check_playing(d, (ch->true_name ? ch->true_name : ch->name)))
				return;

			if (check_reconnect(d, ch->name, true))
				return;

			// free_pstring(ch->pcdata->logon_time); // rezalas 20191006
			ch->pcdata->logon_time = palloc_string(ctime(&current_time));
			ch->pcdata->logon_time[strlen(ch->pcdata->logon_time) - 1] = '\0';

			buffer = fmt::format("{}@{} has connected. [{} ({}) obj] {}",
				ch->true_name,
				d->host, count_carried(ch, false),
				count_carried(ch, true),
				auto_check_multi(d, d->host) ? " (MULTI)" : "");
			RS.Logger.Info(buffer);
			login_log(ch, 1);

			wiznet(buffer.data(), nullptr, nullptr, WIZ_SITES, 0, get_trust(ch));

			if (is_immortal(ch))
			{
				do_help(ch, "imotd");
				d->connected = CON_READ_IMOTD;
			}
			else
			{
				do_help(ch, "motd");
				write_to_buffer(d, "[Hit Return to continue]\n\r", 0);
				d->connected = CON_READ_MOTD;
			}

			break;

		/* RT code for breaking link */
		case CON_BREAK_CONNECT:
			switch (*argument)
			{
				case 'y':
				case 'Y':
				{
					for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
					{
						DESCRIPTOR_DATA *d_old = walk.Current();
						CHAR_DATA *oldDriving = Deref(d_old->character);
						CHAR_DATA *oldSwitchedFrom = Deref(d_old->original);
						char *oldName;

						if (d_old == d || oldDriving == nullptr)
							continue;

						oldName = oldSwitchedFrom
							? oldSwitchedFrom->name
							: (oldDriving->true_name ? oldDriving->true_name : oldDriving->name);

						// str_cmp is true when the names DIFFER, so this skips
						// every connection that is not the same player.
						if (str_cmp((ch->true_name ? ch->true_name : ch->name), oldName))
							continue;

						close_socket(d_old);
					}

					if (check_reconnect(d, ch->name, true))
						return;

					write_to_buffer(d, "Reconnect attempt failed.\n\rName: ", 0);

					CHAR_DATA *failed = Deref(d->character);

					if (failed != nullptr)
					{
						free_char(failed);
					}

					d->connected = CON_GET_NAME;
					break;
				}
				case 'n':
				case 'N':
				{
					write_to_buffer(d, "Name: ", 0);

					CHAR_DATA *declined = Deref(d->character);

					if (declined != nullptr)
					{
						free_char(declined);
					}

					d->connected = CON_GET_NAME;
					break;
				}
				default:
					write_to_buffer(d, "Please type Y or N? ", 0);
					break;
			}

			break;
		case CON_CONFIRM_NEW_NAME:
			switch (*argument)
			{
				case 'y':
				case 'Y':
					sprintf(buf, "Only original and genre-appropriate names are allowed on Riftshadow.\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "   1) Names may not be based on dictionary words (English or otherwise.)\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "      (e.g. 'Wintermoon', 'Darkblade', and the like are not acceptable.)\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "   2) Names must be original to the best of your knowledge.\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "      (i.e. not 'Aragorn' or 'Hercules' or 'Roosevelt' or... ) \n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "   3) Names must be suited to a serious medieval fantasy setting.\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "      ('Bobby' and 'Marilou' are wonderful names, but not appropriate here.)\n\r\n\r");
					write_to_buffer(d, buf, 0);

					sprintf(buf, "Names that fail to meet these basic standards will result in character denial.\n\rYou have been warned.  In light of the above, is your name suitable? ");
					write_to_buffer(d, buf, 0);

					d->connected = CON_LEGIT_NAME;
					break;
				case 'n':
				case 'N':
					write_to_buffer(d, "Ok, what IS it, then? ", 0);
					free_char(Deref(d->character));
					d->connected = CON_GET_NAME;
					break;
				default:
					write_to_buffer(d, "Please type Yes or No? ", 0);
					break;
			}

			break;
		case CON_GET_NEW_PASSWORD:
			write_to_buffer(d, "\n\r", 2);

			if (strlen(argument) < 5)
			{
				write_to_buffer(d, "Password must be at least five characters long.\n\rPassword: ", 0);
				return;
			}

			pwdnew = crypt(argument, ch->name);
			if (pwdnew == nullptr)
			{
				write_to_buffer(d, "Unable to process new password.\n\r", 0);

				RS.Logger.Warn("Possible issue with crypt lib when player [{}] tried changing passwords. Error: {}", ch->name, std::strerror(errno));
				return;
			}

			for (p = pwdnew; *p != '\0'; p++)
			{
				if (*p == '~')
				{
					write_to_buffer(d, "New password not acceptable, try again.\n\rPassword: ", 0);
					return;
				}
			}

			free_pstring(ch->pcdata->pwd);
			ch->pcdata->pwd = palloc_string(pwdnew);

			write_to_buffer(d, "Please retype password: ", 0);
			d->connected = CON_CONFIRM_NEW_PASSWORD;
			break;
		case CON_CONFIRM_NEW_PASSWORD:
			write_to_buffer(d, "\n\r", 2);

			pwd = crypt(argument, ch->pcdata->pwd);
			if (pwd == nullptr)
			{
				write_to_buffer(d, "Unable to process password.\n\r", 0);
				close_socket(d);

				RS.Logger.Warn("Possible issue with crypt lib when player [{}] tried confirming password. Error: {}", ch->name, std::strerror(errno));
				return;
			}

			if (strcmp(pwd, ch->pcdata->pwd))
			{
				write_to_buffer(d, "Passwords don't match.\n\rRetype password: ", 0);
				d->connected = CON_GET_NEW_PASSWORD;
				return;
			}

			write_to_buffer(d, echo_on_str, 0);
			write_to_buffer(d, "\n\rChoose your race:\n\r", 0);

			col = 0;

			for (race = 1; race < MAX_PC_RACE; race++)
			{
				if (race == race_lookup("lich") || race == race_lookup("idiot"))
					continue;

				((pc_race_table[race].xpadd == 0)
					? sprintf(buf, "%-15s ( no extra xp)", pc_race_table[race].name)
					: sprintf(buf, "%-15s (%3d extra xp)", pc_race_table[race].name, pc_race_table[race].xpadd));
				write_to_buffer(d, buf, 0);

				if (++col == 2)
				{
					write_to_buffer(d, "\n\r", 0);
					col = 0;
				}
				else
				{
					write_to_buffer(d, "   ", 0);
				}
			}

			write_to_buffer(d, "\n\r", 0);
			race = race_lookup(argument);

			write_to_buffer(d, "What is your race (type 'help' for more information)? ", 0);
			d->connected = CON_GET_NEW_RACE;
			break;
		case CON_GET_NEW_RACE:
			one_argument(argument, arg);

			if (!str_cmp(arg, "help"))
			{
				argument = one_argument(argument, arg);
				if (argument[0] == '\0')
					do_help(ch, "races");
				else
					do_help(ch, argument);

				write_to_buffer(d, "\n\rWhat is your race (type 'help' for more information)? ", 0);
				break;
			}

			race = race_lookup(argument);

			if (race < 1 || !race_table[race].pc_race || race == race_lookup("lich") || race == race_lookup("idiot"))
			{
				write_to_buffer(d, "\n\rThat is not a valid race. Choose one of the following:\n\r", 0);

				col = 0;

				for (race = 1; race < MAX_PC_RACE; race++)
				{
					if (race == race_lookup("lich") || race == race_lookup("idiot"))
						continue;

					((pc_race_table[race].xpadd == 0)
						? sprintf(buf, "%-15s ( no extra xp)", pc_race_table[race].name)
						: sprintf(buf, "%-15s (%3d extra xp)", pc_race_table[race].name, pc_race_table[race].xpadd));

					write_to_buffer(d, buf, 0);

					if (++col == 2)
					{
						write_to_buffer(d, "\n\r", 0);
						col = 0;
					}
					else
					{
						write_to_buffer(d, "   ", 0);
					}
				}

				write_to_buffer(d, "\n\rWhat is your race (type 'help' for more information)? ", 0);
				break;
			}

			ch->race = race;

			/* initialize stats */

			ch->race = race;
			copy_vector(ch->affected_by, race_data_lookup(race)->aff);
			copy_vector(ch->imm_flags, race_data_lookup(race)->imm);
			copy_vector(ch->res_flags, race_data_lookup(race)->res);
			copy_vector(ch->vuln_flags, race_data_lookup(race)->vuln);
			copy_vector(ch->form, race_data_lookup(race)->form);
			copy_vector(ch->parts, race_data_lookup(race)->parts);

			/* add skills */
			for (i = 0; i < 5; i++)
			{
				if (pc_race_table[race].skills[i] == nullptr)
					break;

				sn = skill_lookup(pc_race_table[race].skills[i]);
				ch->pcdata->learned[sn] = 100;
			}

			if (!str_cmp(pc_race_table[race].name, "minotaur"))
				gn_add(ch, group_lookup("minotaur"));

			if (!str_cmp(pc_race_table[race].name, "elf"))
				gn_add(ch, group_lookup("elf"));

			if (!str_cmp(pc_race_table[race].name, "drow"))
				gn_add(ch, group_lookup("drow"));

			ch->size = pc_race_table[race].size;
			write_to_buffer(d,"Please choose the adjective that best describes your character's appearance.\n\r"\
				"Note that there is no gameplay advantage or disadvantage based on this choice.\n\r\n\r"\
				"1)  Ugly\n\r"\
				"2)  Unattractive\n\r"\
				"3)  Ordinary\n\r"\
				"4)  Pleasant-looking\n\r"\
				"5)  Handsome\n\r"\
				"6)  Striking\n\r"\
				"----------------\n\r"\
				"Choose: ", 0);

			d->connected = CON_GET_BEAUTY;
			break;
		case CON_GET_BEAUTY:
			if (!str_cmp(argument, "1")
				|| !str_cmp(argument, "2")
				|| !str_cmp(argument, "3")
				|| !str_cmp(argument, "4")
				|| !str_cmp(argument, "5")
				|| !str_cmp(argument, "6"))
			{
				ch->pcdata->beauty = atoi(argument) + 2;
				write_to_buffer(d, "\n\rWhat is your sex (M/F)? ", 0);
				d->connected = CON_GET_NEW_SEX;
			}
			else
			{
				write_to_buffer(d, "That is not a valid option.\n\rChoose: ", 0);
				return;
			}

			break;
		case CON_GET_NEW_SEX:
			switch (argument[0])
			{
				case 'm':
				case 'M':
					ch->sex = SEX_MALE;
					ch->pcdata->true_sex = SEX_MALE;
					break;
				case 'f':
				case 'F':
					ch->sex = SEX_FEMALE;
					ch->pcdata->true_sex = SEX_FEMALE;
					break;
				default:
					write_to_buffer(d, "That's not a sex.\n\rWhat IS your sex? ", 0);
					return;
			}

			write_to_buffer(d, "\n\rThe following classes are available:\n\r", 0);

			col = 0;
			for (int classind = 1; classind < MAX_CLASS; classind++)
			{
				CClass *tClass = CClass::GetClass(static_cast<CharClass>(classind));

				if (tClass->status == CLASS_CLOSED)
					continue;

				sprintf(buf, "%-15s ( no extra xp)", tClass->name.c_str());
				write_to_buffer(d, buf, 0);

				if (++col == 2)
				{
					write_to_buffer(d, "\n\r", 0);
					col = 0;
				}
				else
				{
					write_to_buffer(d, "   ", 0);
				}
			}

			write_to_buffer(d, "\n\r\n\r", 0);

			strcpy(buf, "Your race may be one of these classes:\n\r");

			for (iClass = 1; iClass < MAX_CLASS; iClass++)
			{
				CClass *available = CClass::GetClass(static_cast<CharClass>(iClass));

				if (pc_race_table[ch->race].classes[iClass] == 1 && available->status == CLASS_OPEN)
				{
					strcat(buf, available->name.c_str());
					strcat(buf, " ");
				}
			}

			strcat(buf, "\n\r");
			write_to_buffer(d, buf, 0);
			write_to_buffer(d, "\n\r", 0);
			write_to_buffer(d, "Choose your class (type 'help' for more information): ", 0);

			d->connected = CON_GET_NEW_CLASS;
			break;
		case CON_GET_NEW_CLASS:
		{
			one_argument(argument, arg);

			if (!strcmp(arg, "help"))
			{
				argument = one_argument(argument, arg);
				if (argument[0] == '\0')
					do_help(ch, "class");
				else
					do_help(ch, argument);
				write_to_buffer(d, "\n\rChoose your class (type 'help' for more information): ", 0);
				break;
			}

			auto chosen = CClass::Lookup(argument);
			if (!chosen || CClass::GetClass(*chosen)->status == CLASS_CLOSED)
			{
				write_to_buffer(d, "That's not a class.\n\rChoose your class (type 'help' for more information): ", 0);
				return;
			}

			if (pc_race_table[ch->race].classes[class_index(*chosen)] != 1)
			{
				strcpy(buf, "Your race may only be one of these classes:\n\r");
				for (iClass = 1; iClass < MAX_CLASS; iClass++)
				{
					CClass *available = CClass::GetClass(static_cast<CharClass>(iClass));

					if (pc_race_table[ch->race].classes[iClass] == 1 && available->status == CLASS_OPEN)
					{
						strcat(buf, available->name.c_str());
						strcat(buf, " ");
					}
				}

				strcat(buf, "\n\r");
				write_to_buffer(d, buf, 0);
				write_to_buffer(d, "What is your class? (type 'help' for more information): ", 0);
				return;
			}

			ch->SetClass(*chosen);
			buffer = fmt::format("{}@{} new player.{}",
				ch->name, d->host,
				auto_check_multi(d, d->host) ? " (MULTI-CHAR?)" : "");
			RS.Logger.Info(buffer);
			login_log(ch, 0);

			wiznet("Newbie alert!  $N sighted.", ch, nullptr, WIZ_NEWBIE, 0, 0);
			wiznet(buffer.data(), nullptr, nullptr, WIZ_SITES, 0, get_trust(ch));

			if (ch->Class()->GetIndex() == CLASS_SORCERER)
			{
				ch->pcdata->ele_temp[1] = -1;
				ch->pcdata->ele_temp[2] = -1;
				ch->pcdata->ele_temp[3] = -1;

				write_to_buffer(d, "\n\rChoose your Thermal focus [Heat/Cold] (type 'help' for more information):", 0);
				d->connected = CON_GET_THERMAL;
			}
			else if (ch->Class()->GetIndex() == CLASS_WARRIOR)
			{
				write_to_buffer(d, "\n\rChoose your starting weapon (this does not affect you in the long run):\n\r[ ", 0);

				for (i = 0; weapon_table[i].name; i++)
				{
					if (weapon_table[i].type == WEAPON_HAND)
						continue;

					write_to_buffer(d, weapon_table[i].name, 0);
					write_to_buffer(d, " ", 0);
				}

				write_to_buffer(d, "] ", 0);
				d->connected = CON_CHOOSE_WEAPON;
				ch->pcdata->start_weapon = -1;
				return;
			}
			else
			{
				ch->perm_stat[STAT_STR] = 12;
				ch->perm_stat[STAT_INT] = 12;
				ch->perm_stat[STAT_WIS] = 12;
				ch->perm_stat[STAT_DEX] = 12;
				ch->perm_stat[STAT_CON] = 12;
				ch->train = get_allocate_points(ch);
				show_allocate(ch, 0);

				d->connected = CON_ALLOCATE_STATS;
			}

			return;
		}
		case CON_GET_THERMAL:
			one_argument(argument, arg);

			if (!strcmp(arg, "help"))
			{
				argument = one_argument(argument, arg);
				if (argument[0] == '\0')
					do_help(ch, "261");
				else
					do_help(ch, argument);

				write_to_buffer(d, "\n\rChoose your Thermal focus [Heat/Cold] (type 'help' for more information):", 0);
				break;
			}

			ele_num = ele_name_lookup(arg);

			if (ele_num != ELE_HEAT && ele_num != ELE_COLD)
			{
				write_to_buffer(d, "That is not a valid element.\n\rChoose your Thermal focus [Heat/Cold] (type 'help' for more information):", 0);
				return;
			}

			ch->pcdata->ele_temp[1] = ele_num;

			sprintf(buf, "You have chosen a Thermal focus of %s.\n\r", sphere_table[ele_num].name);
			write_to_buffer(d, buf, 0);

			sprintf(buf, "\n\rChoose your Material focus [Air/Earth] (type 'help' for more information):");
			write_to_buffer(d, buf, 0);

			d->connected = CON_GET_MATERIAL;
			return;
		case CON_GET_MATERIAL:
			one_argument(argument, arg);

			if (!strcmp(arg, "help"))
			{
				argument = one_argument(argument, arg);

				if (argument[0] == '\0')
					do_help(ch, "261");
				else
					do_help(ch, argument);

				write_to_buffer(d, "\n\rChoose your Material focus [Air/Earth] (type 'help' for more information): ", 0);
				break;
			}

			ele_num = ele_name_lookup(arg);

			if (ele_num != ELE_AIR && ele_num != ELE_EARTH)
			{
				write_to_buffer(d, "That is not a valid element.\n\rChoose your Material focus [Air/Earth] (type 'help' for more information): ", 0);
				return;
			}

			ch->pcdata->ele_temp[2] = ele_num;

			sprintf(buf, "You have chosen a Material focus of %s.\n\r", sphere_table[ele_num].name);
			write_to_buffer(d, buf, 0);

			sprintf(buf, "\n\rChoose your Dynamic focus [Water/Electricity] (type 'help' for more information): ");
			write_to_buffer(d, buf, 0);

			d->connected = CON_GET_DYNAMIC;
			return;
		case CON_GET_DYNAMIC:
			one_argument(argument, arg);

			if (!strcmp(arg, "help"))
			{
				argument = one_argument(argument, arg);

				if (argument[0] == '\0')
					do_help(ch, "261");
				else
					do_help(ch, argument);

				write_to_buffer(d,"\n\rChoose your Dynamic focus [Water/Electricity] (type 'help' for more information): ", 0);
				break;
			}

			ele_num = ele_name_lookup(arg);

			if (ele_num != ELE_WATER && ele_num != ELE_ELECTRICITY)
			{
				write_to_buffer(d, "That is not a valid element.\n\rChoose your Dynamic focus [Water/Electricity] (type 'help' for more information): ", 0);
				return;
			}

			ch->pcdata->ele_temp[3] = ele_num;

			sprintf(buf, "You have chosen a Dynamic focus of %s.\n\r", sphere_table[ele_num].name);
			write_to_buffer(d, buf, 0);

			sprintf(buf,
					"\n\rYou have chosen to study the elements of %s, %s, and %s.\n\r"\
					"Please select which of the three you wish to make your Major focus.\n\r"\
					"The remaining two will combine to form your Para-Elemental Minor focus:",
					sphere_table[ch->pcdata->ele_temp[1]].name,
					sphere_table[ch->pcdata->ele_temp[2]].name,
					sphere_table[ch->pcdata->ele_temp[3]].name);
			write_to_buffer(d, buf, 0);

			d->connected = CON_CHOOSE_ELE;
			return;
		case CON_CHOOSE_ELE:
			one_argument(argument, arg);

			if (!strcmp(arg, "help"))
			{
				argument = one_argument(argument, arg);

				if (argument[0] == '\0')
					do_help(ch, "elements");
				else
					do_help(ch, argument);

				write_to_buffer(d, "\n\rChoose your elemental foci (type 'help' for more information): ", 0);
				break;
			}

			ele_num = ele_name_lookup(arg);

			if (!(ele_num == ch->pcdata->ele_temp[1]
				|| ele_num == ch->pcdata->ele_temp[2]
				|| ele_num == ch->pcdata->ele_temp[3]))
			{
				sprintf(buf,
						"That is not a valid element.\n\r"\
						"You have chosen to study the elements of %s, %s, and %s.\n\r"\
						"Please select which of the three you wish to make your Major focus.\n\r"\
						"The remaining two will combine to form your Para-Elemental Minor focus:",
						sphere_table[ch->pcdata->ele_temp[1]].name,
						sphere_table[ch->pcdata->ele_temp[2]].name,
						sphere_table[ch->pcdata->ele_temp[3]].name);
				write_to_buffer(d, buf, 0);

				return;
			}

			if (ele_num == ch->pcdata->ele_temp[1])
			{
				ch->pcdata->ele_major = ch->pcdata->ele_temp[1];
				ch->pcdata->ele_para = para_compute(ch->pcdata->ele_temp[2], ch->pcdata->ele_temp[3]);
			}
			else if (ele_num == ch->pcdata->ele_temp[2])
			{
				ch->pcdata->ele_major = ch->pcdata->ele_temp[2];
				ch->pcdata->ele_para = para_compute(ch->pcdata->ele_temp[1], ch->pcdata->ele_temp[3]);
			}
			else if (ele_num == ch->pcdata->ele_temp[3])
			{
				ch->pcdata->ele_major = ch->pcdata->ele_temp[3];
				ch->pcdata->ele_para = para_compute(ch->pcdata->ele_temp[1], ch->pcdata->ele_temp[2]);
			}

			gn = group_lookup(sphere_table[ch->pcdata->ele_major].name);
			gn_add(ch, gn);

			gn = group_lookup(sphere_table[ch->pcdata->ele_para].name);
			gn_add(ch, gn);

			sprintf(buf, "Your Major focus is %s.\n\r", sphere_table[ch->pcdata->ele_major].name);
			write_to_buffer(d, buf, 0);

			sprintf(buf, "Your Para-Elemental focus is %s.\n\r", sphere_table[ch->pcdata->ele_para].name);
			write_to_buffer(d, buf, 0);

			ch->perm_stat[STAT_STR] = 12;
			ch->perm_stat[STAT_INT] = 12;
			ch->perm_stat[STAT_WIS] = 12;
			ch->perm_stat[STAT_DEX] = 12;
			ch->perm_stat[STAT_CON] = 12;
			ch->train = get_allocate_points(ch);
			show_allocate(ch, 0);

			d->connected = CON_ALLOCATE_STATS;
			return;
		case CON_CHOOSE_WEAPON:
			if ((i = weapon_lookup(argument)) < 0 || weapon_table[i].type == WEAPON_HAND)
			{
				write_to_buffer(d, "\n\rInvalid weapon choice.  Please select from the following:\n\r[ ", 0);

				for (i = 0; weapon_table[i].name; i++)
				{
					write_to_buffer(d, weapon_table[i].name, 0);
					write_to_buffer(d, " ", 0);
				}

				write_to_buffer(d, "] ", 0);
				return;
			}

			sprintf(buf, "You have chosen to begin using a %s.\n\r", weapon_table[i].name);

			ch->pcdata->start_weapon = i;
			write_to_buffer(d, buf, 0);

			ch->perm_stat[STAT_STR] = 12;
			ch->perm_stat[STAT_INT] = 12;
			ch->perm_stat[STAT_WIS] = 12;
			ch->perm_stat[STAT_DEX] = 12;
			ch->perm_stat[STAT_CON] = 12;
			ch->train = get_allocate_points(ch);
			show_allocate(ch, 0);

			d->connected = CON_ALLOCATE_STATS;
			return;
		case CON_ALLOCATE_STATS:
			argument = one_argument(argument, word);
			if (word[0] == '\0')
			{
				write_to_buffer(d, "> ", 0);
				break;
			}

			if (str_prefix(word, "FINISH"))
			{
				modif = -1;
				strcpy(tword, word);
				argument = one_argument(argument, cword);

				if (!str_cmp(tword, "STR"))
					modif = STAT_STR;

				if (!str_cmp(tword, "INT"))
					modif = STAT_INT;

				if (!str_cmp(tword, "WIS"))
					modif = STAT_WIS;

				if (!str_cmp(tword, "DEX"))
					modif = STAT_DEX;

				if (!str_cmp(tword, "CON"))
					modif = STAT_CON;

				if (modif < 0)
				{
					write_to_buffer(d, "That's not a valid choice.\n\r> ", 0);
					break;
				}

				modamt = 1;

				if (cword[0] != '\0')
					modamt = atoi(cword);

				if (modamt > ch->train)
				{
					write_to_buffer(d, "You don't have that many points left.\n\r> ", 0);
					break;
				}

				if ((ch->perm_stat[modif] + modamt) < 12)
				{
					write_to_buffer(d, "Statistics cannot go below 12.\n\r> ", 0);
					break;
				}

				if ((ch->perm_stat[modif] + modamt) > pc_race_table[ch->race].max_stats[modif]
					&& (strcmp(pc_race_table[ch->race].name, "human")
						|| modif != ch->Class()->attr_prime
						|| ch->perm_stat[modif] + modamt > pc_race_table[ch->race].max_stats[modif] + 3))
				{
					write_to_buffer(d, "That statistic is already at its racial maximum.\n\r> ", 0);
					break;
				}

				ch->train -= modamt;
				ch->perm_stat[modif] += modamt;
				show_allocate(ch, 1);

				break;
			}

			if (!str_prefix(word, "FINISH"))
			{
				ch->mod_stat[STAT_STR] = 0;
				ch->mod_stat[STAT_INT] = 0;
				ch->mod_stat[STAT_WIS] = 0;
				ch->mod_stat[STAT_DEX] = 0;
				ch->mod_stat[STAT_CON] = 0;

				if (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_ANY)
				{
					write_to_buffer(d, "\n\r", 2);
					write_to_buffer(d, "You may be good, neutral, or evil.\n\r", 0);
					write_to_buffer(d, "Which alignment (G/N/E)? ", 0);
				}
				else if ((pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_GN)
					|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_GN)
					|| (pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_ANY))
				{
					write_to_buffer(d, "\n\r", 2);
					write_to_buffer(d, "You may be good or neutral.\n\r", 0);
					write_to_buffer(d, "Which alignment (G/N)? ", 0);
				}
				else if ((pc_race_table[ch->race].align == ALIGN_GE && ch->Class()->align == ALIGN_GE)
					|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_GE)
					|| (pc_race_table[ch->race].align == ALIGN_GE && ch->Class()->align == ALIGN_ANY))
				{
					write_to_buffer(d, "\n\r", 2);
					write_to_buffer(d, "You may be good or evil.\n\r", 0);
					write_to_buffer(d, "Which alignment (G/E)? ", 0);
				}
				else if ((pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_NE)
					|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_NE)
					|| (pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_ANY))
				{
					write_to_buffer(d, "\n\r", 2);
					write_to_buffer(d, "You may be neutral or evil.\n\r", 0);
					write_to_buffer(d, "Which alignment (N/E)? ", 0);
				}
				else
				{
					write_to_buffer(d, "Your alignment is determined by your race.\n\r[Hit Return to Continue]", 0);
				}

				d->connected = CON_GET_ALIGNMENT;
				break;
			}

			write_to_buffer(d, "That's not a valid choice.\n\r", 0);
			show_allocate(ch, 0);

			write_to_buffer(d, "> ", 0);
			break;
		case CON_GET_ALIGNMENT:
			if (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_ANY)
			{
				switch (argument[0])
				{
					case 'g':
					case 'G':
						ch->alignment = 1000;
						break;
					case 'n':
					case 'N':
						ch->alignment = 0;
						break;
					case 'e':
					case 'E':
						ch->alignment = -1000;
						break;
					default:
						write_to_buffer(d, "That's not a valid alignment.\n\r", 0);
						write_to_buffer(d, "Which alignment (G/N/E)? ", 0);
						return;
				}
			}
			else if ((pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_GN)
				|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_GN)
				|| (pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_ANY))
			{
				switch (argument[0])
				{
					case 'g':
					case 'G':
						ch->alignment = 1000;
						break;
					case 'n':
					case 'N':
						ch->alignment = 0;
						break;
					default:
						write_to_buffer(d, "That's not a valid alignment.\n\r", 0);
						write_to_buffer(d, "Which alignment (G/N)? ", 0);
						return;
				}
			}
			else if ((pc_race_table[ch->race].align == ALIGN_GE && ch->Class()->align == ALIGN_GE)
				|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_GE)
				|| (pc_race_table[ch->race].align == ALIGN_GE && ch->Class()->align == ALIGN_ANY))
			{
				switch (argument[0])
				{
					case 'g':
					case 'G':
						ch->alignment = 1000;
						break;
					case 'e':
					case 'E':
						ch->alignment = -1000;
						break;
					default:
						write_to_buffer(d, "That's not a valid alignment.\n\r", 0);
						write_to_buffer(d, "Which alignment (G/E)? ", 0);
						return;
				}
			}
			else if ((pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_NE)
				|| (pc_race_table[ch->race].align == ALIGN_ANY && ch->Class()->align == ALIGN_NE)
				|| (pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_ANY))
			{
				switch (argument[0])
				{
					case 'n':
					case 'N':
						ch->alignment = 0;
						break;
					case 'e':
					case 'E':
						ch->alignment = -1000;
						break;
					default:
						write_to_buffer(d, "That's not a valid alignment.\n\r", 0);
						write_to_buffer(d, "Which alignment (N/E)? ", 0);
						return;
				}
			}
			else if ((pc_race_table[ch->race].align == ALIGN_G || ch->Class()->align == ALIGN_G)
				|| (pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_GE))
			{
				write_to_buffer(d, "\n\rYou must be of good alignment.\n\r", 0);
				ch->alignment = 1000;
			}
			else if ((pc_race_table[ch->race].align == ALIGN_N || ch->Class()->align == ALIGN_N)
				|| (pc_race_table[ch->race].align == ALIGN_GN && ch->Class()->align == ALIGN_NE)
				|| (pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_GN))
			{
				write_to_buffer(d, "\n\rYou must be of neutral alignment.\n\r", 0);
				ch->alignment = 0;
			}
			else if ((pc_race_table[ch->race].align == ALIGN_E || ch->Class()->align == ALIGN_E)
				|| (pc_race_table[ch->race].align == ALIGN_NE && ch->Class()->align == ALIGN_GE))
			{
				write_to_buffer(d, "\n\rYou must be of evil alignment.\n\r", 0);
				ch->alignment = -1000;
			}

			if (ch->Class()->GetIndex() != CLASS_PALADIN)
			{
				write_to_buffer(d, "\n\r", 2);
				write_to_buffer(d, "You may be lawful, neutral, or chaotic.\n\r", 0);
				write_to_buffer(d, "Which ethos (L/N/C)? ", 0);
			}
			else
			{
				write_to_buffer(d, "\n\r", 0);
				write_to_buffer(d, "[Hit Return to Continue]", 0);
			}

			d->connected = CON_GET_ETHOS;
			break;
		case CON_GET_ETHOS:
			if (ch->Class()->GetIndex() == CLASS_PALADIN)
			{
				write_to_buffer(d, "\n\rYou must be lawful.\n\r", 0);
				ch->pcdata->ethos = 1000;
			}
			else
			{
				switch (argument[0])
				{
					case 'l':
					case 'L':
						ch->pcdata->ethos = 1000;
						break;
					case 'n':
					case 'N':
						ch->pcdata->ethos = 0;
						break;
					case 'c':
					case 'C':
						ch->pcdata->ethos = -1000;
						break;
					default:
						write_to_buffer(d, "That's not a valid ethos.\n\r", 0);
						write_to_buffer(d, "Which ethos (L/N/C)? ", 0);
						return;
				}
			}

			write_to_buffer(d, "\n\r", 0);
			group_add(ch, "class basics", false);

			ch->pcdata->learned[gsn_recall] = 100;

			for (type = 0; weapon_table[type].name != nullptr; type++)
			{
				if ((ch->Class()->GetIndex() == CLASS_WARRIOR && type == ch->pcdata->start_weapon)
					|| (ch->Class()->GetIndex() != CLASS_WARRIOR && ch->Class()->weapon == weapon_table[type].vnum))
				{
					ch->pcdata->learned[*weapon_table[type].gsn] = 40;
				}
			}

			SET_BIT(ch->comm, COMM_SHOW_AFFECTS);

			do_help(ch, "hometown");
			sprintf(buf, "Your hometown can be: ");

			for (hometown = 0; hometown < MAX_HOMETOWN; hometown++)
			{
				if (can_live_in(ch, hometown))
				{
					strcat(buf, hometown_table[hometown].name);
					strcat(buf, ", ");
				}
			}

			chop(buf);
			chop(buf);

			strcat(buf, ".\n\rNew players should choose Cimar.\n\rChoose your hometown? ");
			write_to_buffer(d, buf, 0);

			d->connected = CON_DEFAULT_CHOICE;
			break;
		case CON_DEFAULT_CHOICE:

			if (hometown_lookup(argument) && (can_live_in(ch, hometown_lookup(argument))))
			{
				ch->hometown = hometown_lookup(argument);
			}
			else
			{
				sprintf(buf, "Invalid selection. Your hometown can be: ");

				for (hometown = 0; hometown < MAX_HOMETOWN; hometown++)
				{
					if (can_live_in(ch, hometown))
					{
						strcat(buf, hometown_table[hometown].name);
						strcat(buf, ", ");
					}
				}

				chop(buf);
				chop(buf);
				strcat(buf, ".\n\rChoose your hometown? ");
				write_to_buffer(d, buf, 0);
				return;
			}

			write_to_buffer(d, "\n\r", 2);
			d->connected = CON_NEW_CHAR;

			[[fallthrough]];
		case CON_NEW_CHAR:
			// motd
			do_help(ch, "motd");
			write_to_buffer(d, "[Hit Return to continue]\n\r", 0);
			d->connected = CON_READ_MOTD;
			break;
		case CON_GEN_GROUPS:
			send_to_char("\n\r", ch);
			do_help(ch, "menu choice");
			break;
		case CON_READ_IMOTD:
			write_to_buffer(d, "\n\r", 2);
			// motd
			do_help(ch, "motd");
			write_to_buffer(d, "[Hit Return to continue]\n\r", 0);
			d->connected = CON_READ_MOTD;
			break;
		case CON_READ_MOTD:
			if (ch->pcdata == nullptr || ch->pcdata->pwd[0] == '\0')
			{
				write_to_buffer(d, "Warning! Null password!\n\r", 0);
				write_to_buffer(d, "Please report old password with bug.\n\r", 0);
				write_to_buffer(d, "Type 'password null <new password>' to fix.\n\r", 0);
			}

			write_to_buffer(d, "\n\rWelcome to Riftshadow! Remember to wipe your feet!\n\r\n\r", 0);
			// The login hands the character over to the world here. Everything
			// before this point can still reject it and free it outright.
			char_list.push_front(std::unique_ptr<CHAR_DATA>(ch));
			ch->globalNode = char_list.begin();

			d->connected = CON_PLAYING;
			reset_char(ch);

			free_pstring(ch->pcdata->logon_time);
			ch->pcdata->logon_time = palloc_string(ctime(&current_time));
			ch->pcdata->logon_time[strlen(ch->pcdata->logon_time) - 1] = '\0';

			if (ch->level == 0)
			{
				/* Let's set up the basic auto-actions players usually set on logging in */
				SET_BIT(ch->act, PLR_AUTOASSIST);
				SET_BIT(ch->act, PLR_AUTOEXIT);
				SET_BIT(ch->act, PLR_AUTOGOLD);
				SET_BIT(ch->act, PLR_COLOR);
				SET_BIT(ch->act, PLR_AUTOABORT);
				SET_BIT(ch->comm, COMM_ANSI);
				send_to_char("Autoassist, autoexit, autoabort and autogold have been set.\n\r", ch);
				send_to_char("Type 'auto' to see a list of all auto-actions that may be set.\n\r", ch);

				ch->level = START_LEVEL;
				ch->exp = (ch->level - 1) * exp_per_level(ch);
				ch->max_hit = (ch->Class()->gainconst + 2) * 8;
				ch->hit = ch->max_hit;
				ch->pcdata->perm_hit = ch->max_hit;
				ch->max_mana = std::max(ch->perm_stat[STAT_INT] - 10, 11) * 15;
				ch->pcdata->perm_mana = ch->max_mana;
				ch->max_move = (short)((ch->perm_stat[STAT_DEX] + ch->perm_stat[STAT_CON]) * 7.5);
				ch->mana = ch->max_mana;
				ch->move = ch->max_move;

				if (ch->perm_stat[STAT_WIS] / 3 < 5)
					ch->practice = 5;
				else
					ch->practice = ch->perm_stat[STAT_WIS] / 3;

				ch->true_name = palloc_string(ch->name);
				ch->pcdata->special = 0;
				ch->ghost = 0;
				ch->pcdata->shifted = -1;
				ch->pcdata->energy_state = 0;
				ch->pcdata->condition[COND_THIRST] = 1;
				ch->pcdata->condition[COND_HUNGER] = 1;
				ch->pcdata->roll_time = current_time;
				ch->pcdata->birth_date = time_info.year;
				ch->pcdata->death_time = 400 + pc_race_table[ch->race].death_modifier * 25 + number_range(-35, 50);
				ch->pcdata->style = 0;
				ch->position = POS_STANDING;

				zero_vector(ch->pcdata->styles);
				zero_vector(ch->pcdata->ele_sphere);

				ch->pcdata->tribe = 0;

				Player newPlayer;
				newPlayer.name = ch->true_name;
				newPlayer.lastlogin = (int)ch->logon;
				newPlayer.level = ch->level;
				newPlayer.class_ = write_persisted(ch->Class()->GetIndex());
				newPlayer.race = ch->race;
				newPlayer.cabal = ch->cabal;
				newPlayer.sex = write_persisted(ch->sex);
				newPlayer.hours = (int)(ch->played + current_time - ch->logon) / 3600;
				newPlayer.align = ch->alignment;
				newPlayer.ethos = ch->pcdata->ethos;

				auto players = PlayerRepository(RS.Db);
				auto added = players.Add(newPlayer);
				if (!added)
					RS.Logger.Warn("Failed to add new player [{}]", newPlayer.name);

				sprintf(buf, "the %s", title_table[class_index(ch->Class()->GetIndex())][ch->level][ch->sex == SEX_FEMALE ? 1 : 0]);
				set_title(ch, buf);
				save_char_obj(ch);

				char_to_room(ch, get_room_index(24525));
				send_to_char("\n\r", ch);
				do_help(ch, "newbie");

				send_to_char("\n\r", ch);
				do_outfit(ch, "");

				for (i = 0; i < MAX_STORED_ITEMS; i++)
				{
					ch->pcdata->deposited_items[i] = 0;
				}

				if (ch->Class()->GetIndex() == CLASS_ANTI_PALADIN)
					ch->pcdata->learned[skill_lookup("steal")] = -2;

				if (!str_cmp(race_table[ch->race].name, "minotaur"))
				{
					ch->pcdata->learned[skill_lookup("gore")] = 70;
					ch->pcdata->learned[skill_lookup("headbutt")] = 70;
				}
				else if (!str_cmp(race_table[ch->race].name, "elf") || !str_cmp(race_table[ch->race].name, "drow"))
				{
					ch->pcdata->learned[skill_lookup("silent movement")] = 70;
				}

				ch->gold = 500;
				RS.Queue.AddToQueue(3, "nanny", "create_academy_pet", create_academy_pet, ch);
				// academy pet here, on queue
			}
			else if (ch->in_room != nullptr)
			{
				char_to_room(ch, ch->in_room);
			}
			else if (is_immortal(ch))
			{
				char_to_room(ch, get_room_index(ROOM_VNUM_CHAT));
			}
			else
			{
				char_to_room(ch, get_room_index(24525));
			}

			ch->pcdata->host = palloc_string(Deref(ch->desc)->host);

			if (!is_immortal(ch))
				act("$n awakens into the world of Shalar.", ch, nullptr, nullptr, TO_ROOM);

			group_add(ch, "class basics", false);

			race = ch->race;

			ch->pcdata->condition[COND_DEHYDRATED] = dh;

			/* Destroy all cabal items...make sure players don't relog with items, can
			occur if mud crashes, etc. Don't want cabal items being brought in while
			another one exists.
			*/
			{
				for (OwningListWalk<OBJ_DATA> walk(object_list); !walk.Done(); walk.Step())
				{
					OBJ_DATA *obj = walk.Current();

					if (obj->carried_by == ch->self)
					{
						if (isCabalItem(obj))
						{
							extract_obj(obj);
						}
						else if (obj->pIndexData->limtotal != 0 && ch->level < 10)
						{
							extract_obj(obj);
						}
					}
				}
			}

			do_look(ch, "auto");
			ch->pcdata->old_room = 0;

			sprintf(buf, "$N (%s) has left real life behind.", (ch->cabal > 0) ? capitalize(cabal_table[ch->cabal].name) : "Uncaballed");
			wiznet(buf, ch, nullptr, WIZ_LOGINS, 0, get_trust(ch));

			if (is_immortal(ch))
			{
				do_unread(ch, "");
				do_listoffer(ch, "auto");
				if (IS_SET(ch->act, PLR_CODER))
					do_buglist(ch, "auto");
				break;
			}

			{
				auto players = PlayerRepository(RS.Db);
				auto recorded = players.RecordLogin(ch->true_name, (int)ch->logon);
				if (!recorded)
					RS.Logger.Warn("Failed to record login for [{}]", ch->true_name);
			}

			if (Deref(ch->pet) != nullptr)
			{
				char_to_room(Deref(ch->pet), ch->in_room);
				act("$n awakens into the world of Shalar.", Deref(ch->pet), nullptr, nullptr, TO_ROOM);
			}

			if (ch->cabal != 0)
				announce_login(ch);
			// grep for LOWBIE LEVEL
			// note: the advance code will be in update, per tick

			if (ch->Class()->GetIndex() == CLASS_ZEALOT
				|| ch->Class()->GetIndex() == CLASS_HEALER
				|| ch->Class()->GetIndex() == CLASS_PALADIN)
			{
				SET_BIT(ch->act, PLR_EMPOWERED);
			}

			do_unread(ch, "");
			break;
		default:
			RS.Logger.Warn("Nanny: bad d->connected {}.", d->connected);
			close_socket(d);
			return;
	}
}

/*
 * Parse a name for acceptability.
 */
bool check_parse_name(char *name)
{
	if (strlen(name) < 2 || strlen(name) > 12)
		return false;

	/*
	 * Reserved words.
	 */
	const char *reservedWords =
		"all auto immortal self zzz someone something the you scion theatre horde bounty common anti-paladin sorcerer " \
		"warrior thief paladin zealot healer necromancer chronomancer";

	if (is_name(name, reservedWords))
		return false;

	/*
	 * Alphanumerics only.
	 * Lock out IllIll twits.
	 */
	{
		char *pc;
		bool fIll= false;
		bool adjcaps= false;
		bool cleancaps= false;
		unsigned int total_caps = 0;

		fIll = true;

		for (pc = name; *pc != '\0'; pc++)
		{
			if (!isalpha(*pc))
				return false;

			if (isupper(*pc)) /* ugly anti-caps hack */
			{
				if (adjcaps)
					cleancaps = true;

				total_caps++;
				adjcaps = true;
			}
			else
			{
				adjcaps= false;
			}

			if (LOWER(*pc) != 'i' && LOWER(*pc) != 'l')
				fIll= false;
		}

		if (fIll)
			return false;

		if (cleancaps || (total_caps > (strlen(name)) / 2 && strlen(name) < 3))
			return false;
	}

	/*
	 * Prevent players from naming themselves after mobs.
	 */
	{
		MOB_INDEX_DATA *pMobIndex;
		int iHash;

		for (iHash = 0; iHash < MAX_KEY_HASH; iHash++)
		{
			for (pMobIndex = mob_index_hash[iHash]; pMobIndex != nullptr; pMobIndex = pMobIndex->next)
			{
				if (is_name(name, pMobIndex->player_name))
					return false;
			}
		}
	}

	return true;
}

/*
 * Look for link-dead player to reconnect.
 */
bool check_reconnect(DESCRIPTOR_DATA *d, char *name, bool fConn)
{
	OBJ_DATA *obj;

	// The half-built character sitting on the login screen, which this function
	// either copies a password out of or replaces with the reconnected body.
	// Read once -- nothing below frees it until the free_char that ends its
	// life, and nothing reads it after that.
	CHAR_DATA *pending = Deref(d->character);

	for (OwningListWalk<CHAR_DATA> walk(char_list); !walk.Done(); walk.Step())
	{
		CHAR_DATA *ch = walk.Current();

		if (!is_npc(ch)
			&& (!fConn || Deref(ch->desc) == nullptr)
			&& !str_cmp((pending->true_name ? pending->true_name : pending->name), (ch->true_name ? ch->true_name : ch->name)))
		{
			if (fConn == false)
			{
				free_pstring(pending->pcdata->pwd);
				pending->pcdata->pwd = palloc_string(ch->pcdata->pwd);
			}
			else
			{
				for (OwningListWalk<CHAR_DATA> walk(char_list); !walk.Done(); walk.Step())
				{
					CHAR_DATA *fch = walk.Current();

					if (is_npc(fch)
						&& (is_affected(fch, gsn_animate_dead) || is_affected_by(fch, AFF_CHARM))
						&& Deref(fch->master) == pending)
					{
						extract_char(fch, true);
					}
				}

				free_char(pending);
				d->character = ch->self;

				ch->desc = d->self;
				ch->timer = 0;

				send_to_char("Reconnecting. Type replay to see missed tells.\n\r", ch);

				if (ch->invis_level < 51)
					act("$n has reconnected.", ch, nullptr, nullptr, TO_ROOM);

				ch->pcdata->host = palloc_string(Deref(ch->desc)->host);
				/* Limit crap to balance reconnect objects from extracted link object */
				for (obj = ch->carrying; obj != nullptr; obj = obj->next_content)
				{
					obj->pIndexData->limcount++;
				}

				RS.Logger.Info("{}@{} reconnected.", ch->name, d->host);

				wiznet("$N recovers from link death.", ch, nullptr, WIZ_LINKS, 0, get_trust(ch));
				d->connected = CON_PLAYING;
			}

			return true;
		}
	}

	return false;
}

/*
 * Check if already playing.
 */
bool check_playing(DESCRIPTOR_DATA *d, char *name)
{
	// Protected rather than plain. The writes below used to be able to close a
	// connection mid-walk, back when an overflowing buffer closed on the spot.
	// An overflow only marks the connection now, but the protected walk costs
	// nothing and does not depend on that.
	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *dold = walk.Current();

		// A switched immortal answers to the name of their own body, not the
		// mob they are driving -- hence the original-first pick. The guard
		// stays on `character`, as it always has: this loop is looking for
		// connections that are driving somebody.
		CHAR_DATA *driving = Deref(dold->character);
		CHAR_DATA *switchedFrom = Deref(dold->original);

		if (dold != d
			&& driving != nullptr
			&& dold->connected != CON_GET_NAME
			&& dold->connected != CON_GET_OLD_PASSWORD
			&& !str_cmp(name, switchedFrom ? switchedFrom->true_name : driving->true_name))
		{
			write_to_buffer(d, "That character is already playing.\n\r", 0);
			write_to_buffer(d, "Do you wish to connect anyway (Y/N)?", 0);

			d->connected = CON_BREAK_CONNECT;
			return true;
		}
	}

	return false;
}

void stop_idling(CHAR_DATA *ch)
{
	if (ch == nullptr
		|| Deref(ch->desc) == nullptr
		|| Deref(ch->desc)->connected != CON_PLAYING
		|| ch->was_in_room == nullptr
		|| ch->in_room != get_room_index(ROOM_VNUM_LIMBO))
		return;

	ch->timer = 0;

	char_from_room(ch);
	char_to_room(ch, ch->was_in_room);

	ch->was_in_room = nullptr;

	act("$n has returned from the void.", ch, nullptr, nullptr, TO_ROOM);
}

///
/// Send a message to a character 
/// @param txt: The message to send
/// @param ch: The character to receive it
///
void send_to_char(const char *txt, CHAR_DATA *ch)
{
	if (txt != nullptr && Deref(ch->desc) != nullptr)
		write_to_buffer(Deref(ch->desc), txt, strlen(txt));
}

void send_to_char_queue (std::string txt, CHAR_DATA *ch)
{
	send_to_char(txt.c_str(), ch);
}

void send_to_chars(const char *txt, CHAR_DATA *ch, int min, ...)
{
	if (txt != nullptr && Deref(ch->desc) != nullptr)
		write_to_buffer(Deref(ch->desc), txt, strlen(txt));
}

/*
 * Send a page to one char.
 */
void page_to_char(const char *txt, CHAR_DATA *ch)
{
	DESCRIPTOR_DATA *connection = Deref(ch->desc);

	if (txt == nullptr || connection == nullptr)
		return;

	if (ch->lines == 0)
	{
		send_to_char(txt, ch);
		return;
	}

	connection->showstr_head = new char[strlen(txt) + 1];
	strcpy(connection->showstr_head, txt);

	connection->showstr_point = connection->showstr_head;
	show_string(connection, "");
}

/* string pager */
void show_string(struct descriptor_data *d, char *input)
{
	// The page being put together. A string, because a page is measured in
	// line breaks and not in bytes: this was a buffer of four times
	// MAX_STRING_LENGTH, and a text with long lines in it (the tells kept for a
	// player who lost their link, each of which can be a whole input line) put
	// more than that into one page.
	std::string buffer;
	char buf[MAX_INPUT_LENGTH];
	char *chk;
	int lines = 0, toggle = 1;
	int show_lines;

	one_argument(input, buf);
	if (buf[0] != '\0')
	{
		if (d->showstr_head)
		{
			delete[] d->showstr_head;
			d->showstr_head = 0;
		}

		d->showstr_point = 0;
		return;
	}

	if (Deref(d->character))
		show_lines = Deref(d->character)->lines;
	else
		show_lines = 0;

	for (;; d->showstr_point++)
	{
		const char c = *d->showstr_point;

		if ((c == '\n' || c == '\r') && (toggle = -toggle) < 0)
		{
			buffer += c;
			lines++;
		}
		else if (!c || (show_lines > 0 && lines >= show_lines))
		{
			// The character that ended the page is not part of it, and the
			// place in the text is left on it for the next page.
			write_to_buffer(d, buffer.c_str(), buffer.size());
			// Scanning for the first non-space is the whole of this loop. The
			// empty body is deliberate, and the block below runs once after it
			// rather than being the body.
			for (chk = d->showstr_point; isspace(*chk); chk++)
			{
			}

			if (!*chk)
			{
				if (d->showstr_head)
				{
					delete[] d->showstr_head;
					d->showstr_head = 0;
				}

				d->showstr_point = 0;
			}

			return;
		}
		else
		{
			buffer += c;
		}
	}
}

/* quick sex fixer */
void fix_sex(CHAR_DATA *ch)
{
	if (!is_character_sex(ch->sex))
		ch->sex = is_npc(ch) ? SEX_NEUTRAL : ch->pcdata->true_sex;
}

///
/// Exists for compatibility only with older code that may use it.
/// @deprecated Please use act_new instead.
///
void act(const char *format, CHAR_DATA *ch, ActArg arg1, ActArg arg2, ActTarget type)
{
	act_new(format, ch, arg1, arg2, type, POS_RESTING);
}

void act_queue(std::string format, CHAR_DATA *ch, OBJ_DATA *arg1, CHAR_DATA *arg2, ActTarget type)
{
	act_new(format.c_str(), ch, arg1, arg2, type, POS_RESTING);
}

void act_area(const char *format, CHAR_DATA *ch, CHAR_DATA *victim)
{
	static char *const he_she[] = {"it", "he", "she"};
	static char *const him_her[] = {"it", "him", "her"};
	static char *const his_her[] = {"its", "his", "her"};
	char buf[MAX_STRING_LENGTH], buf2[MSL];
	CHAR_DATA *to;
	const char *str;
	const char *i;
	char *point;

	// Same unbounded write as act_new below. get_descr_form output and the format
	// itself are both arbitrary length, so stop one byte short of the end and
	// leave room for the terminator.
	char *const limit = buf + sizeof(buf) - 1;

	/*
	 * Discard null and zero-length messages.
	 */
	if (format == nullptr || format[0] == '\0')
		return;

	/*colorconv(format, format, ch);*/
	// Protected rather than plain. The write_to_buffer below used to be able to
	// overflow and close the connection it was writing to, which erased a node
	// in this list. An overflow only marks the connection now, but the protected
	// walk costs nothing and does not depend on that.
	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		to = Deref(d->character);

		if (d->connected == CON_PLAYING
			&& to
			&& to->in_room != nullptr
			&& to->in_room->area == ch->in_room->area
			&& !IS_SET(to->comm, COMM_QUIET))
		{
			if (IS_SET(to->in_room->room_flags, ROOM_SILENCE))
				continue;

			if (!is_awake(to))
				continue;

			if ((!is_npc(to) && Deref(to->desc) == nullptr))
				continue;

			point = buf;
			str = format;
			bool truncated = false;

			while (*str != '\0' && !truncated)
			{
				if (*str != '$')
				{
					if (point >= limit)
					{
						truncated = true;
						break;
					}

					*point++ = *str++;
					continue;
				}

				++str;

				if (*str >= 'A' && *str <= 'Z')
				{
					RS.Logger.Warn("Act: missing arg2 for code {}.", *str);
					i = " <@@@> ";
				}
				else
				{
					switch (*str)
					{
						/* Thx alex for 't' idea */
						case 'n':
							i = get_descr_form(victim, ch, false);
							break;
						case 'e':
							i = he_she[URANGE(0, static_cast<int>(victim->sex), 2)];
							break;
						case 'm':
							i = him_her[URANGE(0, static_cast<int>(victim->sex), 2)];
							break;
						case 's':
							i = his_her[URANGE(0, static_cast<int>(victim->sex), 2)];
							break;
						default:
							RS.Logger.Warn("Act: bad code {}.", *str);
							i = " <@@@> ";
							break;
					}
				}

				// A format that ends in '$' has brought str to its terminator here, and
				// has already been answered as a bad code. Stepping over the terminator
				// as if it were the code's letter carried the scan on into whatever
				// followed the string.
				if (*str != '\0')
					++str;

				while (*i != '\0')
				{
					if (point >= limit)
					{
						truncated = true;
						break;
					}

					*point++ = *i++;
				}
			}

			if (truncated)
				RS.Logger.Warn("Act_area: message truncated to {} bytes for {}. -- {}", (int)(point - buf), to->name, format);

			*point = '\0';

			if (Deref(to->desc) != nullptr)
			{
				sprintf(buf2, "%s yells '%s", ch->short_descr, get_char_color(to, "yells"));
				buf2[0] = UPPER(buf2[0]);
				send_to_char(buf2, to);

				write_to_buffer(Deref(to->desc), buf, point - buf);

				sprintf(buf2, "%s'\n\r", END_COLOR(to));
				send_to_char(buf2, to);
			}
		}
	}
}

///
/// Sends a message to an area, group, etc. E.g. "The shopkeeper gives jimmyDean the magic blender."
///
/// @param format: The format of the text to send
/// @param ch: The character sending the words
/// @param arg1: The first subject mentioned
/// @param arg2: (optional) The second subject mentioned
/// @param type: The scope of the message, e.g. TO_ROOM, TO_GROUP, etc.
/// @param min_pos: The minimum position for the act (lowest default is POS_RESTING)
void act_new(const char *format, CHAR_DATA *ch, ActArg arg1, ActArg arg2, ActTarget type, Position min_pos)
{
	static char *const he_she[] = {"it", "he", "she"};
	static char *const him_her[] = {"it", "him", "her"};
	static char *const his_her[] = {"its", "his", "her"};

	char buf[MAX_STRING_LENGTH], buf2[100];
	char fname[MAX_INPUT_LENGTH];
	CHAR_DATA *to;
	CHAR_DATA *vch = arg2.AsCharacter();
	OBJ_DATA *obj1 = arg1.AsObject();
	OBJ_DATA *obj2 = arg2.AsObject();
	const char *str;
	const char *i;
	const int *number;
	const char *door_name;
	char *point;

	// Neither the format nor the substituted text is bounded by anything. Object
	// short descriptions, get_descr_form output and the caller strings spliced in
	// by $t and $T are all arbitrary length, so a long enough one runs off the end
	// of buf. Stop three bytes short so the "\n\r\0" tail below always fits.
	char *const limit = buf + sizeof(buf) - 3;

	/*
	 * Discard null and zero-length messages.
	 */
	if (format == nullptr || format[0] == '\0')
		return;

	/* discard null rooms and chars */
	if (ch == nullptr || ch->in_room == nullptr)
		return;

	/*colorconv(format, format, ch);*/
	to = ch->in_room->people;

	if (type == TO_VICT)
	{
		if (vch == nullptr)
		{
			// Worth telling apart. The first is a caller that forgot an argument.
			// The second used to be a char pointer or an object read as a
			// character and dereferenced a few lines below this, with nothing
			// anywhere in the function able to notice.
			if (arg2.IsEmpty())
				RS.Logger.Warn("Act: null vch with TO_VICT. -- {}", format);
			else
				RS.Logger.Warn("Act: arg2 with TO_VICT is not a character. -- {}", format);

			return;
		}

		if (vch->in_room == nullptr)
			return;

		to = vch->in_room->people;
	}

	for (; to != nullptr; to = to->next_in_room)
	{
		if ((!is_npc(to) && Deref(to->desc) == nullptr) || to->position < min_pos)
			continue;

		if ((type == TO_CHAR) && to != ch)
			continue;

		if (type == TO_VICT && (to != vch || to == ch))
			continue;

		if (type == TO_ROOM && to == ch)
			continue;

		if (type == TO_NOTVICT && (to == ch || to == vch))
			continue;

		if (type == TO_IMMINROOM && (!(is_immortal(to)) || (to == ch) || !(can_see(to, ch))))
			continue;

		if (type == TO_GROUP && !is_same_group(to, ch))
			continue;

		if (type == TO_NOTGROUP && is_same_group(to, ch))
			continue;

		if ((type == TO_GROUP || type == TO_NOTGROUP) && to == ch)
			continue;

		point = buf;
		str = format;
		bool truncated = false;

		while (*str != '\0' && !truncated)
		{
			if (*str != '$')
			{
				if (point >= limit)
				{
					truncated = true;
					break;
				}

				*point++ = *str++;
				continue;
			}

			++str;

			if (arg2.IsEmpty() && *str >= 'A' && *str <= 'Z')
			{
				RS.Logger.Warn("Act: missing arg2 for code {}.", *str);
				i = " <@@@> ";
			}
			else
			{
				switch (*str)
				{
					/* Thx alex for 't' idea */
					case 't':
						i = arg1.AsText();
						break;
					case 'T':
						i = arg2.AsText();
						break;
					case 'n':
						i = get_descr_form(ch, to, false);
						break;
					case 'N':
						i = vch != nullptr ? get_descr_form(vch, to, false) : nullptr;
						break;
					case 'f':
						i = (ch->true_name ? ch->true_name : ch->name);
						break;
					case 'F':
						i = vch != nullptr ? (vch->true_name ? vch->true_name : vch->name) : nullptr;
						break;
					case 'i':
						number = arg1.AsNumber();

						if (number != nullptr)
						{
							sprintf(buf2, "%d", *number);
							i = buf2;
						}
						else
						{
							i = nullptr;
						}

						break;
					case 'I':
						number = arg2.AsNumber();

						if (number != nullptr)
						{
							sprintf(buf2, "%d", *number);
							i = buf2;
						}
						else
						{
							i = nullptr;
						}

						break;
					case 'e':
						i = he_she[URANGE(0, static_cast<int>(ch->sex), 2)];
						break;
					case 'E':
						i = vch != nullptr ? he_she[URANGE(0, static_cast<int>(vch->sex), 2)] : nullptr;
						break;
					case 'm':
						i = him_her[URANGE(0, static_cast<int>(ch->sex), 2)];
						break;
					case 'M':
						i = vch != nullptr ? him_her[URANGE(0, static_cast<int>(vch->sex), 2)] : nullptr;
						break;
					case 's':
						i = his_her[URANGE(0, static_cast<int>(ch->sex), 2)];
						break;
					case 'S':
						i = vch != nullptr ? his_her[URANGE(0, static_cast<int>(vch->sex), 2)] : nullptr;
						break;
					case 'p':
						if (obj1 == nullptr)
						{
							i = arg1.IsEmpty() ? "something" : nullptr;
							break;
						}

						i = can_see_obj(to, obj1) ? obj1->short_descr : "something";

						// obj article truncation: back up 2-don't truncate the/a from obj short descr unless it's preceded
						// by Your or 's
						if (((str - format) >= 4 && *(str - 4) == '\'' && *(str - 3) == 's')
							|| ((str - format) >= 6 && *(str - 5) == 'o' && *(str - 4) == 'u' && *(str - 3) == 'r'))
						{
							if (!str_prefix("the ", i))
								i += 4;

							if (!str_prefix("a ", i))
								i += 2;
						}

						break;
					case 'P':
						if (obj2 == nullptr)
						{
							i = arg2.IsEmpty() ? "something" : nullptr;
							break;
						}

						i = can_see_obj(to, obj2) ? obj2->short_descr : "something";
						break;
					case 'd':
						door_name = arg2.AsText();

						if (arg2.IsEmpty() || (door_name != nullptr && door_name[0] == '\0'))
						{
							i = "door";
						}
						else if (door_name == nullptr)
						{
							// arg2 holds something, and it is not the door name this code wants.
							i = nullptr;
						}
						else
						{
							one_argument(const_cast<char *>(door_name), fname);
							i = fname;
						}

						break;
					default:
						RS.Logger.Warn("Act: bad code {}.", *str);
						i = " <@@@> ";
						break;
				}
			}

			// A code asked its argument for something the argument does not hold.
			// This is the case that used to reinterpret the pointer and read whatever
			// was behind it. The message names the code and the format so the call
			// site can be found.
			if (i == nullptr)
			{
				RS.Logger.Warn("Act: code {} cannot read its argument. -- {}", *str, format);
				i = " <@@@> ";
			}

			// A format that ends in '$' has brought str to its terminator here, and
			// has already been answered as a bad code. Stepping over the terminator
			// as if it were the code's letter carried the scan on into whatever
			// followed the string.
			if (*str != '\0')
				++str;

			while (*i != '\0')
			{
				if (point >= limit)
				{
					truncated = true;
					break;
				}

				*point++ = *i++;
			}
		}

		if (truncated)
			RS.Logger.Warn("Act: message truncated to {} bytes for {}. -- {}", (int)(point - buf), to->name, format);

		*point++ = '\n';
		*point++ = '\r';
		*point = '\0';

		if (!str_prefix("\x01B[0m", buf))
			buf[4] = UPPER(buf[4]);
		else if (!str_prefix("\x01B", buf))
			buf[7] = UPPER(buf[7]);
		else
			buf[0] = UPPER(buf[0]);

		if (Deref(to->desc) != nullptr)
			write_to_buffer(Deref(to->desc), buf, point - buf);
	}
}

void announce_login(CHAR_DATA *ch)
{
	CHAR_DATA *guardian;

	if (ch->cabal == 0 || ch->cabal > MAX_CABAL || is_immortal(ch))
		return;

	guardian = get_cabal_guardian(ch->cabal);

	if (!guardian)
		return;

	auto buffer = fmt::sprintf(cabal_messages[ch->cabal].login, ch->name);
	buffer = fmt::format("\x01B[1;37m{}\x01B[0;37m", buffer);
	do_cb(guardian, buffer.data());
}

void announce_logout(CHAR_DATA *ch)
{
	CHAR_DATA *guardian;

	if (ch->cabal == 0 || ch->cabal > MAX_CABAL || is_immortal(ch))
		return;

	guardian = get_cabal_guardian(ch->cabal);

	if (!guardian)
		return;

	auto buffer = fmt::sprintf(cabal_messages[ch->cabal].logout, ch->name);
	buffer = fmt::format("\x01B[1;37m{}\x01B[0;37m", buffer);
	do_cb(guardian, buffer.data());
}

void do_rename(CHAR_DATA *ch, char *argument)
{
	char old_name[MAX_INPUT_LENGTH], new_name[MAX_INPUT_LENGTH], strsave[MAX_INPUT_LENGTH], *cname;
	CHAR_DATA *victim;

	argument = one_argument(argument, old_name);
	one_argument(argument, new_name);

	if (old_name[0] == '\0')
	{
		send_to_char("Rename who?\n\r", ch);
		return;
	}

	if (new_name[0] == '\0')
	{
		send_to_char("Rename to what new name?\n\r", ch);
		return;
	}

	victim = get_char_world(ch, old_name);

	if (!victim)
	{
		send_to_char("There is no such a person online.\n\r", ch);
		return;
	}

	if (is_npc(victim))
	{
		send_to_char("Use string.\n\r", ch);
		return;
	}

	if ((victim != ch) && (get_trust(victim) >= get_trust(ch)))
	{
		send_to_char("You failed.\n\r", ch);
		return;
	}

	if (!Deref(victim->desc) || Deref(victim->desc)->connected != CON_PLAYING)
	{
		send_to_char("They are link-dead.\n\r", ch);
		return;
	}

	if (!check_parse_name(new_name))
	{
		send_to_char("That new name is illegal.\n\r", ch);
		return;
	}

	if (is_affected(victim, gsn_cloak_form) || is_shifted(victim))
	{
		send_to_char("They must be in normal form.\n\r", ch);
		return;
	}

	sprintf(strsave, "%s/%s.plr", RIFT_PLAYER_DIR, capitalize(new_name));

	if (fopen(strsave, "r") != nullptr)
	{
		send_to_char("A player with that name already exists.\n\r", ch);
		return;
	}

	if (get_char_world(ch, new_name))
	{
		send_to_char("A player with the name you specified already exists.\n\r", ch);
		return;
	}

	auto players = PlayerRepository(RS.Db);
	auto renamed = players.Rename(victim->true_name, capitalize(new_name));
	if (!renamed)
		RS.Logger.Warn("Failed to rename player [{}]", victim->true_name);

	cname = palloc_string(victim->true_name);

	free_pstring(victim->name);
	free_pstring(victim->true_name);
	free_pstring(victim->backup_true_name);
	victim->name = palloc_string(capitalize(new_name));
	victim->true_name = palloc_string(capitalize(new_name));
	victim->backup_true_name = palloc_string(capitalize(new_name));

	save_char_obj(victim);

	delete_char(cname, false);

	//	unlink(strsave);

	send_to_char("Character renamed.\n\r", ch);
	act("$n has renamed you to $N!", ch, nullptr, victim, TO_VICT);
}

void do_renam(CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	send_to_char("If you want to RENAME an existing player your must type rename in full.\n\r", ch);
	send_to_char("rename <current name> <new name>\n\r", ch);
}

int color(char type, CHAR_DATA *ch, char *string)
{
	char code[20];
	char *p = (char *)'\0';

	if (is_npc(ch) && !IS_SET(ch->act, ACT_WARD_MOB))
		return 0;

	switch (type)
	{
		case 'x':
			sprintf(code, CLEAR);
			break;
		case 'b':
			sprintf(code, C_BLUE);
			break;
		case 'c':
			sprintf(code, C_CYAN);
			break;
		case 'g':
			sprintf(code, C_GREEN);
			break;
		case 'm':
			sprintf(code, C_MAGENTA);
			break;
		case 'r':
			sprintf(code, C_RED);
			break;
		case 'w':
			sprintf(code, C_WHITE);
			break;
		case 'y':
			sprintf(code, C_YELLOW);
			break;
		case 'B':
			sprintf(code, C_B_BLUE);
			break;
		case 'C':
			sprintf(code, C_B_CYAN);
			break;
		case 'G':
			sprintf(code, C_B_GREEN);
			break;
		case 'M':
			sprintf(code, C_B_MAGENTA);
			break;
		case 'R':
			sprintf(code, C_B_RED);
			break;
		case 'W':
			sprintf(code, C_B_WHITE);
			break;
		case 'Y':
			sprintf(code, C_B_YELLOW);
			break;
		case 'D':
			sprintf(code, C_D_GREY);
			break;
		case '*':
			sprintf(code, "%c", 007);
			break;
		case '/':
			sprintf(code, "%c", 012);
			break;
		case '{':
			sprintf(code, "%c", '{');
			break;
		case '|':
			sprintf(code, "\n\r");
			break;
		default:
			sprintf(code, CLEAR);
			break;
	}

	p = code;

	while (*p != '\0')
	{
		*string = *p++;
		*++string = '\0';
	}

	return strlen(code);
}

void colorconv(char *buffer, const char *txt, CHAR_DATA *ch)
{
	const char *point;
	int skip = 0;

	if (txt)
	{
		if (IS_SET(ch->act, PLR_COLOR) || is_npc(ch))
		{
			for (point = txt; *point; point++)
			{
				if (*point == '{')
				{
					point++;

					// A text that ends in '{' has no color letter after it, only
					// its terminator, and the loop's own step would carry the
					// scan past that.
					if (*point == '\0')
						break;

					skip = color(*point, ch, buffer);

					while (skip-- > 0)
					{
						++buffer;
					}

					continue;
				}

				*buffer = *point;
				*++buffer = '\0';
			}

			*buffer = '\0';
		}
		else
		{
			for (point = txt; *point; point++)
			{
				if (*point == '{')
				{
					point++;

					if (*point == '\0')
						break;

					continue;
				}

				*buffer = *point;
				*++buffer = '\0';
			}

			*buffer = '\0';
		}
	}
}

int get_allocate_points(CHAR_DATA *ch)
{
	int allocate = 0, i;

	for (i = STAT_STR; i < MAX_STATS; i++)
	{
		allocate += (pc_race_table[ch->race].max_stats[i] - 13);
	}

	if (!strcmp(pc_race_table[ch->race].name, "human"))
		allocate += 2;

	return allocate;
}

void show_allocate(CHAR_DATA *ch, int finish)
{
	char buf[MSL];

	if (!finish)
	{
		write_to_buffer(Deref(ch->desc), "Type '<str/int/wis/dex/con> <amount>' to modify a particular stat.\n\r", 0);
		write_to_buffer(Deref(ch->desc), "The default amount is 1, use negative numbers to deallocate points.\n\r", 0);
		write_to_buffer(Deref(ch->desc), "Type 'finish' when you're done.\n\r", 0);
		write_to_buffer(Deref(ch->desc), "\n\rTime to allocate points to your stats.\n\r", 0);
	}

	sprintf(buf, "You have %d points to allocate.\n\r", ch->train);
	write_to_buffer(Deref(ch->desc), buf, 0);

	sprintf(buf, "Your stats: Str: %d (Max %d)  Int: %d (Max %d)  Wis: %d (Max %d)  Dex: %d (Max %d)  Con: %d (Max %d)\n\r",
		ch->perm_stat[STAT_STR],
		pc_race_table[ch->race].max_stats[STAT_STR],
		ch->perm_stat[STAT_INT],
		pc_race_table[ch->race].max_stats[STAT_INT],
		ch->perm_stat[STAT_WIS],
		pc_race_table[ch->race].max_stats[STAT_WIS],
		ch->perm_stat[STAT_DEX],
		pc_race_table[ch->race].max_stats[STAT_DEX],
		ch->perm_stat[STAT_CON],
		pc_race_table[ch->race].max_stats[STAT_CON]);
	send_to_char(buf, ch);

	write_to_buffer(Deref(ch->desc), "> ", 0);
}

void process_text(CHAR_DATA *ch, char *text)
{
	char obuf[MSL * 2], tbuf[MSL], rbuf[MSL];
	bool found= false;
	unsigned int len, rcount, i, iloc;

	if (!str_cmp(text, ""))
		return;

	if (!str_cmp(text, "exit"))
	{
		ch->pcdata->entering_text= false;
		ch->pcdata->entered_text[0] = '\0';
		ch->pcdata->end_fun = nullptr;

		send_to_char("Exiting without saving changes.\n\r", ch);
		return;
	}

	if (!str_cmp(text, "finish"))
	{
		send_to_char("Saving changes and exiting...\n\r", ch);

		if (ch->pcdata->end_fun)
			(*ch->pcdata->end_fun)(ch, ch->pcdata->entered_text);

		ch->pcdata->entering_text= false;
		ch->pcdata->end_fun = nullptr;
		return;
	}

	if (!str_cmp(text, "backline"))
	{
		if (ch->pcdata->entered_text == nullptr || ch->pcdata->entered_text[0] == '\0')
		{
			send_to_char("No lines left to remove.", ch);
			return;
		}

		strcpy(obuf, ch->pcdata->entered_text);

		for (len = strlen(obuf); len > 0; len--)
		{
			if (obuf[len] == '\r')
			{
				if (!found)
				{
					if (len > 0)
						len--;

					found = true;
				}
				else
				{
					obuf[len + 1] = '\0';

					free_pstring(ch->pcdata->entered_text);
					ch->pcdata->entered_text = palloc_string(obuf);

					send_to_char("Line deleted.", ch);
					return;
				}
			}
		}

		obuf[0] = '\0';

		free_pstring(ch->pcdata->entered_text);
		ch->pcdata->entered_text = palloc_string(obuf);

		send_to_char("Line deleted.", ch);
		send_to_char(ch->pcdata->entered_text, ch);
		return;
	}

	if (!str_cmp(text, "show"))
	{
		send_to_char(ch->pcdata->entered_text, ch);
		return;
	}

	if (text[0] != '\0')
	{
		obuf[0] = '\0';

		if (strlen(text) > 80)
		{
			sprintf(tbuf, "%s", text);

			for (i = 1; i <= strlen(text) / 80; i++)
			{
				for (rcount = 80 * i; rcount > (80 * i) - 15; rcount--)
				{
					if (tbuf[rcount] == ' ')
						break;
				}

				if (rcount <= (80 * i) - 15)
					rcount = 80 * i;

				for (iloc = rcount; tbuf[iloc + 1]; iloc++)
				{
					rbuf[iloc - rcount] = tbuf[iloc + 1];
				}

				rbuf[iloc - rcount] = '\0';
				tbuf[rcount] = '\n';
				tbuf[rcount + 1] = '\r';
				tbuf[rcount + 2] = '\0';
				strcat(tbuf, rbuf);
			}

			send_to_char("Over 80 characters, wrapping line.\n\r", ch);
		}

		if (ch->pcdata->entered_text)
			strcat(obuf, ch->pcdata->entered_text);

		if (strlen(text) < 80)
		{
			for (i = 0; i <= strlen(text); i++)
			{
				if (text[i] == '~')
				{
					send_to_char("Tilde found, line will not be added.\n\r", ch);
					return;
				}
			}

			strcat(obuf, text);
		}
		else
		{
			strcat(obuf, tbuf);

			for (i = 0; i <= strlen(tbuf); i++)
			{
				if (tbuf[i] == '~')
				{
					send_to_char("Tilde found, line will not be added.\n\r", ch);
					return;
				}
			}
		}

		strcat(obuf, "\n\r");

		if (strlen(obuf) >= MSL * 2)
		{
			send_to_char("String exceeds buffer.\n\r", ch);
			return;
		}

		free_pstring(ch->pcdata->entered_text);
		ch->pcdata->entered_text = palloc_string(obuf);
	}
	else if (text[0] == '\0')
	{
		send_to_char("Add what?", ch);
		return;
	}

	send_to_char("Line added.", ch);
	return;
}
