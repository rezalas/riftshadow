/***************************************************************************
 *  File: editor.c                                                         *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 *                                                                         *
 *  This code was freely distributed with the The Isles 1.1 source code,   *
 *  and has been used here for OLC - OLC would not be what it is without   *
 *  all the previous coders who released their source code.                *
 *                                                                         *
 ***************************************************************************/

#ifdef macintosh
	#include <types.h>
#else
	#include <sys/types.h>
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>
#include "merc.h"
#include "editor.h"
#include "pstring.h"
#include "comm.h"
#include "interp.h"
#include "db.h"
#include "./include/spdlog/fmt/bundled/format.h"

/*****************************************************************************
 Name:		string_edit
 Purpose:	Clears string and puts player into editing mode.
 Called by:	none
 ****************************************************************************/
void string_edit(CHAR_DATA *ch, char **pString)
{
	send_to_char("-========- Entering EDIT Mode -=========-\n\r", ch);
	send_to_char("    Type .h on a new line for help\n\r", ch);
	send_to_char(" Terminate with a ~ or @ on a blank line.\n\r", ch);
	send_to_char("-=======================================-\n\r", ch);

	if (*pString == nullptr)
		*pString = palloc_string("");
	else
		**pString = '\0';

	DESCRIPTOR_DATA *connection = Deref(ch->desc);

	if (connection == nullptr)
		return;

	connection->pString = pString;
}

/*****************************************************************************
 Name:		string_append
 Purpose:	Puts player into append mode for given string.
 Called by:	(many)olc_act.c
 ****************************************************************************/
void string_append(CHAR_DATA *ch, char **pString)
{
	send_to_char("-=======- Entering APPEND Mode -========-\n\r", ch);
	send_to_char("    Type .h on a new line for help\n\r", ch);
	send_to_char(" Terminate with a ~ or @ on a blank line.\n\r", ch);
	send_to_char("-=======================================-\n\r", ch);

	if (*pString == nullptr)
		*pString = palloc_string("");

	send_to_char(*pString, ch);

	if (*(*pString + strlen(*pString) - 1) != '\r')
		send_to_char("\n\r", ch);

	DESCRIPTOR_DATA *connection = Deref(ch->desc);

	if (connection == nullptr)
		return;

	connection->pString = pString;
}

/*****************************************************************************
 Name:		string_replace
 Purpose:	Substitutes one string for another.
 Called by:	string_add(editor.c) (aedit_builder)olc_act.c.
 ****************************************************************************/
char *string_replace(char *orig, char *old, char *newstr)
{
	char xbuf[MAX_STRING_LENGTH];
	int i;

	xbuf[0] = '\0';
	strcpy(xbuf, orig);

	if (strstr(orig, old) != nullptr)
	{
		i = strlen(orig) - strlen(strstr(orig, old));

		xbuf[i] = '\0';

		strcat(xbuf, newstr);
		strcat(xbuf, &orig[i + strlen(old)]);

		free_pstring(orig);
	}

	return palloc_string(xbuf);
}

/*****************************************************************************
 Name:		string_add
 Purpose:	Interpreter for string editing.
 Called by:	game_loop_xxxx(comm.c).
 ****************************************************************************/
void string_add(CHAR_DATA *ch, char *argument)
{
	// Read once, and read again below wherever a message has been sent since.
	// An earlier note here said nothing in this function can close the socket.
	// That was not so at the time: send_to_char reaches the output buffer, and a
	// buffer that passed its ceiling closed the connection and destroyed it.
	// Most of the touches below already happen before their message, and the two
	// that did not were reordered. An overflow only marks the connection now, so
	// the re-reads are belt and braces rather than load-bearing.
	DESCRIPTOR_DATA *connection = Deref(ch->desc);
	char buf[MAX_STRING_LENGTH];
	char obuf[MSL * 2];
	int len = 0;
	bool found = false;

	// A character can be in edit mode with no connection left to edit through.
	if (connection == nullptr)
		return;

	/*
	 * Thanks to James Seng
	 */
	smash_tilde(argument);

	if (*argument == '.')
	{
		char arg1[MAX_INPUT_LENGTH];
		char arg2[MAX_INPUT_LENGTH];
		char arg3[MAX_INPUT_LENGTH];

		argument = one_argument(argument, arg1);
		argument = first_arg(argument, arg2, false);
		argument = first_arg(argument, arg3, false);

		if (!str_cmp(arg1, ".c"))
		{
			**connection->pString = '\0';
			send_to_char("String cleared.\n\r", ch);
			return;
		}

		if (!str_cmp(arg1, ".s"))
		{
			send_to_char("String so far:\n\r", ch);

			// The heading has been sent, so the connection is read again before
			// the string is read through it.
			connection = Deref(ch->desc);

			if (connection == nullptr)
				return;

			send_to_char(*connection->pString, ch);
			return;
		}

		if (!str_cmp(arg1, ".r"))
		{
			if (arg2[0] == '\0')
			{
				send_to_char("usage:  .r \"old string\" \"new string\"\n\r", ch);
				return;
			}

			smash_tilde(arg3); /* Just to be sure -- Hugin */
			*connection->pString = string_replace(*connection->pString, arg2, arg3);

			auto buffer = fmt::format("'{}' replaced with '{}'.\n\r", arg2, arg3);
			send_to_char(buffer.c_str(), ch);
			return;
		}

		if (!str_cmp(arg1, ".f"))
		{
			*connection->pString = format_string(*connection->pString);
			send_to_char("String formatted.\n\r", ch);
			return;
		}

		if (!str_cmp(arg1, ".d"))
		{
			if (**connection->pString == '\0')
			{
				send_to_char("No lines left to delete.\n\r", ch);
				return;
			}

			strcpy(obuf, *connection->pString);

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
						free_pstring(*connection->pString);
						*connection->pString = palloc_string(obuf);
						return send_to_char("Line deleted.\n\r", ch);
					}
				}
			}

			obuf[0] = '\0';
			free_pstring(*connection->pString);
			*connection->pString = palloc_string(obuf);

			send_to_char("Line Deleted.\n\r", ch);
			return;
		}

		if (!str_cmp(arg1, ".h"))
		{
			send_to_char("Sedit help (commands on blank line):   \n\r", ch);
			send_to_char(".r 'old' 'new'   - replace a substring \n\r", ch);
			send_to_char("                   (requires '', \"\") \n\r", ch);
			send_to_char(".h               - get help (this info)\n\r", ch);
			send_to_char(".s               - show string so far  \n\r", ch);
			send_to_char(".f               - (word wrap) string  \n\r", ch);
			send_to_char(".c               - clear string so far \n\r", ch);
			send_to_char(".d               - delete the last line\n\r", ch);
			send_to_char("@                - end string          \n\r", ch);
			return;
		}

		send_to_char("SEdit:  Invalid dot command.\n\r", ch);
		return;
	}

	if (*argument == '~' || *argument == '@')
	{
		connection->pString = nullptr;
		return;
	}

	strcpy(buf, *connection->pString);

	/*
	 * Truncate strings to MAX_STRING_LENGTH.
	 * --------------------------------------
	 */
	if (strlen(buf) + strlen(argument) >= (MAX_STRING_LENGTH - 4))
	{
		/* Force character out of editing mode. */
		connection->pString = nullptr;

		send_to_char("String too long, last line skipped.\n\r", ch);
		return;
	}

	/*
	 * Ensure no tilde's inside string.
	 * --------------------------------
	 */
	smash_tilde(argument);

	strcat(buf, argument);
	strcat(buf, "\n\r");
	free_pstring(*connection->pString);
	*connection->pString = palloc_string(buf);
}

/*
 * Thanks to Kalgen for the new procedure (no more bug!)
 * Original wordwrap() written by Surreality.
 */
/*****************************************************************************
 Name:		format_string
 Purpose:	Special string formatting and word-wrapping.
 Called by:	string_add(editor.c) (many)olc_act.c
 ****************************************************************************/
char *format_string(char *oldstring /*, bool fSpace */)
{
	// Both passes build their text in strings. They used to work in two buffers
	// of MAX_STRING_LENGTH, and nothing held the text to that: a description or
	// a role can be several times as long, and the first pass makes its text
	// longer still (two spaces after every sentence). A player's own
	// "description format" was enough to write past both.
	//
	// The reads are held to the text as well. The old code looked at up to three
	// characters behind the start of what it had built, three ahead of where it
	// was reading and one behind the start of the original. Outside the text
	// each of those now reads as a terminator, which is neither a space nor a
	// sentence end, so a text short enough to have fitted comes out as it did.
	std::string xbuf;
	const size_t length = strlen(oldstring);
	bool cap = true;

	// The character `back` places behind the end of what the first pass has
	// built so far: 1 is the last one written.
	auto built = [&xbuf](size_t back) -> char
	{
		return back <= xbuf.size() ? xbuf[xbuf.size() - back] : '\0';
	};

	// The character at an offset from the one being read.
	auto source = [oldstring, length](size_t at, int offset) -> char
	{
		if (offset < 0 && at < static_cast<size_t>(-offset))
			return '\0';

		return at + offset < length ? oldstring[at + offset] : '\0';
	};

	auto endsSentence = [](char c)
	{
		return c == '.' || c == '?' || c == '!';
	};

	for (size_t at = 0; at < length; at++)
	{
		const char c = oldstring[at];

		if (c == '\n' && !(source(at, 3) == '\n' && source(at, 2) == ' '))
		{
			if (built(1) != ' ')
				xbuf += ' ';
		}
		else if (c == '\r'); // TODO: possible logic issue
		else if (c == ' ')
		{
			if (built(1) != ' ')
				xbuf += ' ';
		}
		else if (c == ')')
		{
			if (built(1) == ' ' && built(2) == ' ' && endsSentence(built(3)))
			{
				// Pull the bracket back against the sentence it closes, and put
				// the two spaces after it instead.
				xbuf[xbuf.size() - 2] = c;
				xbuf[xbuf.size() - 1] = ' ';
				xbuf += ' ';
			}
			else
			{
				xbuf += c;
			}
		}
		else if ((c == '.' && source(at, 1) != '.' && source(at, -1) != '.') || c == '?' || c == '!')
		{
			if (built(1) == ' ' && built(2) == ' ' && endsSentence(built(3)))
			{
				xbuf[xbuf.size() - 2] = c;

				if (source(at, 1) != '\"')
				{
					xbuf[xbuf.size() - 1] = ' ';
					xbuf += ' ';
				}
				else
				{
					xbuf[xbuf.size() - 1] = '\"';
					xbuf += "  ";
					at++;
				}
			}
			else
			{
				xbuf += c;

				if (source(at, 1) != '\"')
				{
					xbuf += "  ";
				}
				else
				{
					xbuf += "\"  ";
					at++;
				}
			}

			cap = true;
		}
		else
		{
			if (cap)
			{
				cap = false;
				xbuf += UPPER(c);
			}
			else
			{
				xbuf += c;
			}
		}
	}

	// The second pass breaks what the first one built into lines: the first at
	// 73 columns and the rest at 76, at the last space that fits. A stretch with
	// no space in it is cut at 75 with a hyphen, and loses the character the
	// hyphen replaces, as it always has.
	std::string wrapped;
	size_t rdesc = 0;

	for (;;)
	{
		if (xbuf.size() - rdesc < 77)
			break;

		size_t i;

		for (i = (wrapped.empty() ? 73 : 76); i; i--)
		{
			if (xbuf[rdesc + i] == ' ')
				break;
		}

		if (i)
		{
			wrapped.append(xbuf, rdesc, i);
			wrapped += "\n\r";
			rdesc += i + 1;

			while (rdesc < xbuf.size() && xbuf[rdesc] == ' ')
			{
				rdesc++;
			}
		}
		else
		{
			RS.Logger.Warn("No spaces");
			wrapped.append(xbuf, rdesc, 75);
			wrapped += "-\n\r";
			rdesc += 76;
		}
	}

	// What is left is shorter than a line. The loop that stood here to trim it
	// began on the terminator and so never ran; the text goes on as it is.
	wrapped.append(xbuf, rdesc, std::string::npos);

	if (wrapped.size() < 2 || wrapped[wrapped.size() - 2] != '\n')
		wrapped += "\n\r";

	free_pstring(oldstring);
	return (palloc_string(wrapped.c_str()));
}

/*
 * Used above in string_add.  Because this function does not
 * modify case if fCase is false and because it understands
 * parenthesis, it would probably make a nice replacement
 * for one_argument.
 */
/*****************************************************************************
 Name:		first_arg
 Purpose:	Pick off one argument from a string and return the rest.
		Understands quates, parenthesis (barring ) ('s) and
		percentages.
 Called by:	string_add(editor.c)
 ****************************************************************************/
char *first_arg(char *argument, char *arg_first, bool fCase)
{
	char cEnd;

	while (*argument == ' ')
	{
		argument++;
	}

	cEnd = ' ';

	if (*argument == '\'' || *argument == '"' || *argument == '%' || *argument == '(')
	{
		if (*argument == '(')
		{
			cEnd = ')';
			argument++;
		}
		else
		{
			cEnd = *argument++;
		}
	}

	while (*argument != '\0')
	{
		if (*argument == cEnd)
		{
			argument++;
			break;
		}

		if (fCase)
			*arg_first = LOWER(*argument);
		else
			*arg_first = *argument;

		arg_first++;
		argument++;
	}

	*arg_first = '\0';

	while (*argument == ' ')
	{
		argument++;
	}

	return argument;
}

/*
 * Used in olc_act.c for aedit_builders.
 */
char *string_unpad(char *argument)
{
	char buf[MAX_STRING_LENGTH];
	char *s;

	s = argument;

	while (*s == ' ')
	{
		s++;
	}

	strcpy(buf, s);
	s = buf;

	if (*s != '\0')
	{
		while (*s != '\0')
		{
			s++;
		}

		s--;

		while (*s == ' ')
		{
			s--;
		}

		s++;
		*s = '\0';
	}

	free_pstring(argument);
	return palloc_string(buf);
}

/*
 * Same as capitalize but changes the pointer's data.
 * Used in olc_act.c in aedit_builder.
 */
char *string_proper(char *argument)
{
	char *s;

	s = argument;

	while (*s != '\0')
	{
		if (*s != ' ')
		{
			*s = UPPER(*s);

			while (*s != ' ' && *s != '\0')
			{
				s++;
			}
		}
		else
		{
			s++;
		}
	}

	return argument;
}
