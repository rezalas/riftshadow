#ifndef SAVE_H
#define SAVE_H

#include <stdio.h>

#include "entity/fwd.h"


//
// LOCAL FUNCTIONS
//

char *print_flags (long flag[]);
int isAftSpell (int aftype);
/*
 * Save a character and inventory.
 * Would be cool to save NPC's too for quest purposes,
 *   some of the infrastructure is provided.
 */
void save_char_obj (CHAR_DATA *ch);
void fwrite_charmie (CHAR_DATA *ch, FILE *fp);
void fread_charmie (CHAR_DATA *ch, FILE *fp);
void fwrite_char (CHAR_DATA *ch,  FILE *fp);
void fwrite_pet	(CHAR_DATA *pet, FILE *fp);
void fwrite_obj	(CHAR_DATA *ch,  OBJ_DATA  *obj, FILE *fp, int iNest);
/*
 * Load a char and inventory into a new ch structure.
 */
bool load_char_obj (DESCRIPTOR_DATA *d, char *name );

/// What is on disk for a player's name.
enum class PlayerFileState
{
	Missing,	///< No file: the name is free, or the player is new.
	Whole,		///< A file that ends the way every complete save ends.
	Damaged		///< A file that does not: a save that was cut short.
};

/// Says whether a player's file is there and whether it is whole.
///
/// save_char_obj writes "#END" and a line break last, and has since the first
/// version of this code, so a file that does not have them near its end was
/// not finished being written. The loader matches the marker in any case and
/// ignores whatever follows it, so this does too: "#End", and a note somebody
/// added after it by hand, are both whole. What is not whole is a file with no
/// marker in its last few thousand bytes, or with the marker as its very last
/// bytes and no line break after it, which the word reader cannot get past.
///
/// It reads the tail of the file and nothing else.
PlayerFileState player_file_state (const char *name);

/// The same question for a file named by its path, for the scans that walk the
/// player directory.
PlayerFileState player_file_state_at (const char *path);
void fread_char (CHAR_DATA *ch,  FILE *fp);
void fread_pet (CHAR_DATA *ch,  FILE *fp);
void fread_obj (CHAR_DATA *ch,  FILE *fp);

#endif /* SAVE_H */
