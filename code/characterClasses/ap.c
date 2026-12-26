/* Home for everything Anti */
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <time.h>
#include <math.h>
#include "../merc.h"
#include "../persisted_enum.h"
#include "../entity/handles.h"
#include "ap.h"
#include "../interp.h"
#include "../tables.h"
#include "../recycle.h"
#include "../magic.h"
#include "../db.h"
#include "../lookup.h"
#include "../fight.h"
#include "../act_ente.h"
#include "../act_info.h"
#include "../act_move.h"
#include "../pstring.h"
#include "../comm.h"
#include "../act_comm.h"
#include "../act_info.h"
#include "../const.h"
#include "../utility.h"
#include "../skills.h"
#include "../direction.h"
#include "../devextra.h"
#include "../dioextra.h"

void check_bloodlust(CHAR_DATA *ch, CHAR_DATA *victim)
{
	AFFECT_DATA *af_old, af;
	int skill;
	int level = ch->level;

	if ((skill = get_skill(ch, gsn_bloodlust)) < number_percent())
	{
		check_improve(ch, gsn_bloodlust, false, 1);
		return;
	}

	send_to_char("The sight of innocent blood fills your heart with unholy vigor!\n\r", ch);

	af_old = affect_find(ch->affected, gsn_bloodlust);

	if (af_old != nullptr)
	{
		af_old->duration += std::min(288, af_old->duration + 96);
	}
	else
	{
		init_affect(&af);
		af.where = TO_AFFECTS;
		af.aftype = AFT_SKILL;
		af.type = gsn_bloodlust;
		af.owner = ch->self;
		af.level = level;
		af.duration = 96;
		af.modifier = level * 2;
		af.location = APPLY_HIT;
		affect_to_char(ch, &af);

		af.location = APPLY_MANA;
		affect_to_char(ch, &af);

		af.modifier = level / 4;
		af.location = APPLY_DAMROLL;
		affect_to_char(ch, &af);

		af.location = APPLY_HITROLL;
		affect_to_char(ch, &af);
	}

	check_improve(ch, gsn_bloodlust, true, 6);
}

void check_leech(CHAR_DATA *ch, CHAR_DATA *victim)
{
	int leeched, skill;

	if ((skill = get_skill(ch, gsn_leech)) < number_percent())
		return;

	if (IS_SET(victim->imm_flags, IMM_MAGIC))
		return;

	leeched = std::min(victim->hit / 100, number_range(8, 12));

	if (victim->hit <= leeched)
		return;

	victim->hit -= leeched;
	ch->hit += leeched;

	check_improve(ch, gsn_leech, true, 6);
}

void spell_indomitability(int /* sn */, int level, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	AFFECT_DATA af;

	act("You call upon the force of your will, using it to maintain your body's current state.", ch, nullptr, nullptr, TO_CHAR);
	act("$n looks more determined.", ch, nullptr, nullptr, TO_ROOM);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.aftype = AFT_SPELL;
	af.type = gsn_indom;
	af.owner = ch->self;
	af.level = level;
	af.duration = level / 5;
	af.modifier = 0;
	af.location = APPLY_NONE;
	affect_to_char(ch, &af);
}

void do_taunt(CHAR_DATA *ch, char *argument)
{
	CHAR_DATA *victim;
	int chance;
	char arg[MAX_INPUT_LENGTH];
	argument = one_argument(argument, arg);

	if ((victim = get_char_room(ch, arg)) == nullptr)
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if (ch == victim)
	{
		send_to_char("Funny.\n\r", ch);
		return;
	}

	chance = get_skill(ch, skill_lookup("taunt")) - 20;

	if (!is_npc(victim) && is_lawful(victim) && IS_SET(victim->in_room->room_flags, ROOM_LAW))
		chance -= 50;

	chance += 4 * (get_curr_stat(ch, STAT_INT) - get_curr_stat(victim, STAT_INT));

	if (number_percent() < chance)
	{
		act("You shout and jeer at $N, angering $M until $E attacks!", ch, nullptr, victim, TO_CHAR);
		act("$n shouts insults and curses at you and you attack $m in a fit of rage!", ch, nullptr, victim, TO_VICT);
		act("$n shouts and curses at $N, angering $M until $E attacks!", ch, nullptr, victim, TO_NOTVICT);

		do_murder(victim, ch->name);

		check_improve(ch, skill_lookup("taunt"), true, 1);
	}
	else
	{
		act("You shout and jeer at $N, but $E shrugs it off.", ch, nullptr, victim, TO_CHAR);
		act("$n shouts insults and curses at you, but you calmly ignore $m.", ch, nullptr, victim, TO_VICT);
		act("$n shouts and curses at $N, but $N ignores $m.", ch, nullptr, victim, TO_NOTVICT);

		check_improve(ch, skill_lookup("taunt"), false, 1);
	}

	WAIT_STATE(ch, PULSE_VIOLENCE * 2);
}

void spell_wrack(int sn, int level, CHAR_DATA *ch, SpellTarget vo, [[maybe_unused]] CastMode mode)
{
	CHAR_DATA *victim = vo.AsChar();
	AFFECT_DATA af;

	if (is_affected(victim, skill_lookup("wrack")))
	{
		send_to_char("They are already wracked with anger.\n\r", ch);
		return;
	}

	act("You infuse $N's body with your anger, causing $M to be vulnerable to attack!", ch, nullptr, victim, TO_CHAR);
	act("You feel a sudden surge of anger, followed by wracking pain.", ch, nullptr, victim, TO_VICT);
	act("$n infuses $s anger into $N, leaving $M vulnerable.", ch, nullptr, victim, TO_NOTVICT);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.type = sn;
	af.aftype = AFT_INVIS;
	af.duration = ch->level / 15;
	af.level = level;
	af.location = APPLY_DAM_MOD;
	af.modifier = 20;
	af.owner = ch->self;
	affect_to_char(victim, &af);

	af.aftype = AFT_MALADY;
	af.modifier = -1;
	af.location = APPLY_STR;
	af.tick_fun = wrack_tick;
	affect_to_char(victim, &af);

	af.modifier = -1;
	af.location = APPLY_DEX;
	af.tick_fun = wrack_tick;
	affect_to_char(victim, &af);
}

void spell_radiance(int sn, int level, CHAR_DATA *ch, [[maybe_unused]] SpellTarget vo, [[maybe_unused]] CastMode mode)
{
	AFFECT_DATA af;

	act("You channel your magic towards augmenting your beauty.", ch, nullptr, nullptr, TO_CHAR);
	act("$n appears to glow momentarily.", ch, nullptr, nullptr, TO_ROOM);

	if (is_affected(ch, sn))
	{
		send_to_char("You are already augmenting your beauty.\n\r", ch);
		return;
	}

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.owner = ch->self;
	af.level = level;
	af.location = APPLY_NONE;
	af.modifier = 3;
	af.type = sn;
	af.aftype = AFT_SPELL;
	af.duration = level / 10;
	af.mod_name = MOD_APPEARANCE;
	affect_to_char(ch, &af);
}

void wrack_tick(CHAR_DATA *ch, AFFECT_DATA *af)
{
	if (number_percent() > (4 * get_curr_stat(ch, STAT_CON) - 5))
	{
		send_to_char("Searing pain shoots through your limbs, sapping your strength!\n\r", ch);
		af->modifier -= 2;
	}
}

void spell_inspire_lust(int sn, int level, CHAR_DATA *ch, SpellTarget vo, [[maybe_unused]] CastMode mode)
{

	CHAR_DATA *victim = vo.AsChar();
	AFFECT_DATA af;
	char buf[MSL];

	if (is_affected(victim, sn))
	{
		send_to_char("They are already filled with lust.", ch);
		return;
	}

	if (!is_npc(victim) && is_lawful(victim) && IS_SET(victim->in_room->room_flags, ROOM_LAW))
		level -= 15;

	if ((victim != ch) && (!saves_spell(level, victim, DAM_NEGATIVE)))
	{
		act("You call upon your unholy powers to taint $N's mind with greed!", ch, nullptr, victim, TO_CHAR);
		act("A dark flash of greed fills your mind with thoughts of riches.", ch, nullptr, victim, TO_VICT);

		init_affect(&af);
		af.where = TO_AFFECTS;
		af.aftype = AFT_SPELL;
		af.level = level;
		af.location = APPLY_NONE;
		af.modifier = 0;
		af.owner = ch->self;
		af.pulse_fun = lust_pulse;
		af.type = sn;
		af.duration = level / 6;
		affect_to_char(victim, &af);
		return;
	}
	else if (victim != ch)
	{
		act("You failed to fill $N's mind with greed.", ch, nullptr, victim, TO_CHAR);

		if (!is_npc(victim))
		{
			sprintf(buf, "Die, %s, you sorcerous dog!", ch->name);
			do_myell(victim, buf, ch);
		}

		multi_hit(victim, ch, TYPE_UNDEFINED);
		return;
	}

	if (victim == ch)
	{
		act("A dark flash of greed fills your mind with thoughts of riches.", ch, nullptr, victim, TO_CHAR);

		init_affect(&af);
		af.where = TO_AFFECTS;
		af.aftype = AFT_SPELL;
		af.level = level;
		af.location = APPLY_NONE;
		af.modifier = 0;
		af.owner = ch->self;
		af.pulse_fun = lust_pulse;
		af.type = sn;
		af.duration = level / 6;
		affect_to_char(victim, &af);
	}
}

void lust_pulse(CHAR_DATA *ch, [[maybe_unused]] AFFECT_DATA *af)
{
	OBJ_DATA *steal;
	CHAR_DATA *victim;
	char buf[MSL];
	int skill;

	if (Deref(ch->fighting) || !is_awake(ch))
		return;

	skill = (int)(get_skill(ch, skill_lookup("steal")) * 0.8);

	if (skill == 0)
		skill = 50;

	for (victim = ch->in_room->people; victim; victim = victim->next_in_room)
	{
		if ((victim == ch) || (is_safe_new(victim, ch, false)) || number_percent() < 95)
			continue;

		for (steal = victim->carrying; steal; steal = steal->next_content)
		{
			if (steal->wear_loc != WEAR_NONE || !can_see_obj(ch, steal) || number_percent() < 95)
				continue;

			act("Overcome by greed, you suddenly reach for $N's pack!", ch, nullptr, victim, TO_CHAR);

			if (number_percent() > skill)
			{
				sprintf(buf, "%s tried to steal from me!", ch->name);
				do_myell(victim, buf, ch);

				if (is_npc(victim))
					multi_hit(victim, ch, TYPE_UNDEFINED);
			}
			else
			{
				obj_from_char(steal);
				obj_to_char(steal, ch);
				act("You carefully slip $p away from $N.", ch, steal, victim, TO_CHAR);
			}

			return;
		}
	}
}

void spell_dispaters(int /* sn */, int /* level */, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	CHAR_DATA *victim;
	OBJ_DATA *obj;
	char buf[MSL], arg[MAX_INPUT_LENGTH], buf2[MSL];

	target_name = one_argument(target_name, arg);

	if (((victim = get_char_world(ch, arg)) == nullptr) || (!can_see(ch, victim)))
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	sprintf(buf, "Your lusty senses find %s at %s.\n\r", victim->name, get_room_name(victim->in_room));
	sprintf(buf2, "%s is wearing:\n\r", victim->name);
	send_to_char(buf, ch);
	send_to_char(buf2, ch);

	for (int slot = 0; slot < MAX_WEAR; slot++)
	{
		WearLocation wear = wear_slot(slot);

		if ((obj = get_eq_char(victim, wear)) != nullptr && (can_see_obj(ch, obj)))
		{
			send_to_char(get_where_name(wear), ch);
			send_to_char(format_obj_to_char(obj, ch, true), ch);
			send_to_char("\n\r", ch);
		}
	}
}

void do_consume(CHAR_DATA *ch, char *argument)
{
	OBJ_DATA *corpse;
	char arg[MAX_INPUT_LENGTH];
	int skill = get_skill(ch, skill_lookup("consume"));

	argument = one_argument(argument, arg);

	if (arg[0] == '\0')
	{
		send_to_char("Consume what?\n\r", ch);
		return;
	}

	if (skill <= 1)
	{
		send_to_char("The thought of such a loathesome act repels you.\n\r", ch);
		return;
	}

	if ((corpse = get_obj_here(ch, arg)) == nullptr)
	{
		send_to_char("You do not see that here.\n\r", ch);
		return;
	}

	if (corpse->item_type != ITEM_CORPSE_PC && corpse->item_type != ITEM_CORPSE_NPC)
	{
		send_to_char("That is not a suitable corpse.\n\r", ch);
		return;
	}

	if (corpse->item_type == ITEM_CORPSE_PC && corpse->contains != nullptr)
	{
		send_to_char("It's too heavily laden for you to eat.\n\r", ch);
		return;
	}

	if (corpse->item_type == ITEM_CORPSE_NPC && (ch->level - corpse->level > 9))
	{
		send_to_char("That corpse is not powerful enough to feast on.\n\r", ch);
		return;
	}

	if (number_percent() > skill)
	{
		act("You tear at $p with your teeth, but fail to heal yourself from it.", ch, corpse, nullptr, TO_CHAR);
		act("$n tears at $p with $s teeth and comes up looking angry.", ch, corpse, nullptr, TO_ROOM);
		extract_obj(corpse);
	}
	else
	{
		act("You tear at $p with your teeth and heal yourself with its blood.", ch, corpse, nullptr, TO_CHAR);
		act("$n tears at $p with $s teeth and suddenly looks better.", ch, corpse, nullptr, TO_ROOM);
		ch->hit += dice(corpse->level, 2);
		extract_obj(corpse);
	}
}

void spell_baals_mastery(int /* sn */, int /* level */, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	AFFECT_DATA af;
	int weapon;

	if (is_affected(ch, gsn_baals_mastery))
	{
		send_to_char("Your Lord will only grant you mastery of one type of weapon!\n\r", ch);
		return;
	}

	if (!str_cmp(target_name, "axe"))
	{
		weapon = WEAPON_AXE;
	}
	else if (!str_cmp(target_name, "mace"))
	{
		weapon = WEAPON_MACE;
	}
	else if (!str_cmp(target_name, "sword"))
	{
		weapon = WEAPON_SWORD;
	}
	else if (!str_cmp(target_name, "spear"))
	{
		weapon = WEAPON_SPEAR;
	}
	else if (!str_cmp(target_name, "flail"))
	{
		weapon = WEAPON_FLAIL;
	}
	else
	{
		send_to_char("That is not a valid weapon type.\n\r", ch);
		send_to_char("Syntax: c 'baals mastery' <axe/flail/mace/spear/sword>\n\r", ch);
		return;
	}

	act("In a terrifying flash of dark insight, your Lord grants you mastery of $ts.", ch, target_name, nullptr, TO_CHAR);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.aftype = AFT_INVIS;
	af.type = gsn_baals_mastery;
	af.owner = ch->self;
	af.level = MAX_LEVEL;
	af.location = APPLY_NONE;
	af.modifier = weapon;
	af.duration = -1;

	SET_BIT(af.bitvector, AFF_PERMANENT);

	af.end_fun = nullptr;
	af.tick_fun = nullptr;
	affect_to_char(ch, &af);
}

void check_baals_mastery(CHAR_DATA *ch, CHAR_DATA *victim)
{
	AFFECT_DATA *af, af2;
	OBJ_DATA *weapon;
	int skill = get_skill(ch, gsn_baals_mastery);

	if (skill == 0)
		return;

	if (!is_affected(ch, gsn_baals_mastery))
		return;

	if (victim != Deref(ch->fighting))
		return;

	if (!(af = affect_find(ch->affected, gsn_baals_mastery)))
		return;

	if (!(weapon = get_eq_char(ch, WEAR_WIELD)))
		return;

	if (weapon->value[0] != af->modifier)
		return;

	if (skill / 10 <= number_percent())
		return;

	switch (af->modifier)
	{
		case WEAPON_AXE:
			act("With a rush of unholy might, you hack brutally with your axe at $N's flesh!", ch, nullptr, victim, TO_CHAR);
			act("A wicked grin flashes across $n's face as $s axe rends your flesh!", ch, nullptr, victim, TO_VICT);
			act("A wicked grin flashes across $n's face as $s axe rends $N's flesh!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 150, nullptr);
			break;
		case WEAPON_SWORD:
			act("With a surge of unholy vigor, your drive your blade deep into $N!", ch, nullptr, victim, TO_CHAR);
			act("A wicked grin flashes across $n's face as $e plunges $s sword into you!", ch, nullptr, victim, TO_VICT);
			act("A wicked grin flashes across $n's face as $e plunges $s sword into $N!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 150, nullptr);
			break;
		case WEAPON_MACE:
			act("With a surge of unholy might, you bring your mace crashing down upon $N!", ch, nullptr, victim, TO_CHAR);
			act("A wicked grin flashes across $n's face as $e brings $s mace down upon you!", ch, nullptr, victim, TO_VICT);
			act("A wicked grin flashes across $n's face as $e brings $s mace down upon $N!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 150, nullptr);
			break;
		case WEAPON_SPEAR:
			act("With a surge of unholy might, you thrust your spear through $N's guard!", ch, nullptr, victim, TO_CHAR);
			act("A wicked grin flashes across $n's face as $e drives $s spear into you!", ch, nullptr, victim, TO_VICT);
			act("A wicked grin flashes across $n's face as $e drives $s spear into $N!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 200, nullptr);

			if (number_percent() < 40 && !is_affected(victim, gsn_bleeding))
			{
				act("Your dark heart exults as blood fountains forth from the wound!", ch, nullptr, victim, TO_CHAR);
				act("$n's eyes flicker darkly as blood fountains forth from the wound!", ch, nullptr, victim, TO_ROOM);
				init_affect(&af2);
				af2.where = TO_AFFECTS;
				af2.aftype = AFT_MALADY;
				af2.type = gsn_bleeding;
				af2.owner = ch->self;
				af2.level = ch->level;
				af2.location = APPLY_STR;
				af2.modifier = -4;
				af2.duration = 6;
				af2.end_fun = 0;
				af2.tick_fun = bleeding_tick;
				affect_to_char(ch, &af2);
			}

			break;
		case WEAPON_FLAIL:
			act("With a surge of unholy might, you bring your flail crashing down upon $N!", ch, nullptr, victim, TO_CHAR);
			act("A wicked grin flashes across $n's face as $e brings $s flail down upon you!", ch, nullptr, victim, TO_VICT);
			act("A wicked grin flashes across $n's face as $e brings $s flail down upon $N!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 175, nullptr);
			break;
		default:
			return;
	}

	check_improve(ch, gsn_baals_mastery, true, 5);

	return;
}

void spell_word_of_command(int /* sn */, int level, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	char arg1[MSL], arg2[MSL], buf[MSL];
	AFFECT_DATA af;
	CHAR_DATA *victim;

	target_name = one_argument(target_name, arg1);
	target_name = one_argument(target_name, arg2);

	if (arg1[0] == '\0' || arg2[0] == '\0' || target_name[0] == '\0')
	{
		ch->wait = 0;
		ch->mana += 150;

		send_to_char("Syntax: cast 'word of command' <target> <command phrase> <action>\n\r", ch);
		return;
	}

	if ((victim = get_char_room(ch, arg1)) == nullptr)
	{
		ch->wait = 0;
		ch->mana += 150;

		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if (ch == victim)
	{
		send_to_char("As persuasive as you are, you're unable to corrupt your own mind.\n\r", ch);
		return;
	}

	if (is_immortal(victim) && !is_immortal(ch))
	{
		send_to_char("Don't even think about it.\n\r", ch);
		return;
	}

	if (is_safe_new(ch, victim, true))
		return;

	if (is_npc(victim))
	{
		send_to_char("You cannot manipulate such a being's mind.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_word_of_command))
	{
		send_to_char("They already have a word of command implanted in their mind.\n\r", ch);
		return;
	}

	if (is_immortal(victim) && get_trust(ch) < get_trust(victim))
	{
		send_to_char("Don't do that.  No, really.  Don't.\n\r", ch);
		return;
	}

	if (!str_prefix(target_name, "delete")
		|| !str_prefix(target_name, "quit")
		|| !str_prefix(target_name, "pass")
		||
		!str_prefix(target_name, "pray"))
	{
		send_to_char("What the hell do you think you're doing?\n\r", ch);

		act("A bolt from the heavens smites you!", ch, nullptr, nullptr, TO_CHAR);
		act("A bolt from the heavens smites $n!", ch, nullptr, nullptr, TO_ROOM);

		ch->hit /= 2;
		return;
	}

	if (saves_spell(level + 20 - get_curr_stat(victim, STAT_INT), victim, DAM_CHARM))
	{
		act("$N's mind resists your word of command.", ch, nullptr, victim, TO_CHAR);
		act("You fend off a dark mental assault by $n!", ch, nullptr, victim, TO_VICT);

		sprintf(buf, "Die, %s you sorcerous dog!", ch->name);
		do_myell(victim, buf, ch);

		multi_hit(victim, ch, TYPE_UNDEFINED);
		return;
	}

	act("You successfully implant a word of command in $N's malleable mind.", ch, nullptr, victim, TO_CHAR);

	arg2[strlen(arg2)] = '\0';

	victim->pcdata->command[0] = palloc_string(arg2);
	victim->pcdata->command[1] = palloc_string(target_name);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.aftype = AFT_INVIS;
	af.type = gsn_word_of_command;
	af.owner = ch->self;
	af.level = level;
	af.location = APPLY_NONE;
	af.duration = -1;
	af.modifier = 0;
	af.tick_fun = 0;
	af.end_fun = 0;
	affect_to_char(victim, &af);
}

void command_execute(CHAR_DATA *ch)
{
	char buf[MSL];

	if (!is_affected(ch, gsn_word_of_command))
		return;

	if (ch->position < POS_FIGHTING)
		do_wake(ch, "");

	if (ch->position < POS_FIGHTING)
		return;

	affect_strip(ch, gsn_word_of_command);

	sprintf(buf, "An irresistible urge forces you to '%s'.\n\r", ch->pcdata->command[1]);
	send_to_char(buf, ch);

	RS.Queue.AddToQueue(1, "command_execute", "command_execute_delay", command_execute_delay, ch, ch->pcdata->command[1]);

	WAIT_STATE(ch, PULSE_PER_SECOND + 1);

	free_pstring(ch->pcdata->command[0]);
}

void command_execute_delay(CHAR_DATA *ch, char *command)
{
	interpret(ch, command);

	free_pstring(ch->pcdata->command[1]);
}

void spell_mark_of_wrath(int /* sn */, int level, CHAR_DATA *ch, SpellTarget vo, CastMode /* mode */)
{
	CHAR_DATA *victim = vo.AsChar();
	AFFECT_DATA af;

	if (is_npc(victim))
	{
		send_to_char("That foe is not deserving of your Lord's mark.\n\r", ch);
		return;
	}

	if (victim == ch)
	{
		send_to_char("Even great self-loathing has its limits.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_mark_of_wrath))
	{
		send_to_char("You may only mark one foe at a time.\n\r", ch);
		return;
	}

	act("You intone unholy words and a flaming brand appears on $N's forehead!", ch, nullptr, victim, TO_CHAR);
	act("A wave of rage clouds your thoughts as $n chants in an unintelligible tongue.", ch, nullptr, victim, TO_VICT);
	act("A flaming brand appears on $N's forehead, radiating malevolence.", ch, nullptr, victim, TO_NOTVICT);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.aftype = AFT_INVIS;
	af.type = gsn_mark_of_wrath;
	af.owner = victim->self;
	af.level = level;

	if (is_good(victim))
		af.duration = (int)(level * 0.8);
	else
		af.duration = (int)(level * 0.4);

	af.location = APPLY_NONE;
	af.modifier = 0;
	af.tick_fun = 0;
	af.end_fun = 0;
	new_affect_to_char(ch, &af);

	return;
}

void spell_living_blade(int /* sn */, int level, CHAR_DATA *ch, SpellTarget vo, CastMode /* mode */)
{
	OBJ_DATA *weapon = vo.AsObj();
	OBJ_AFFECT_DATA oaf;

	if (weapon->item_type != ITEM_WEAPON)
	{
		send_to_char("That is not a weapon!\n\r", ch);
		return;
	}

	act("You call upon the power of Baal to imbue $p with a dark vitality.", ch, weapon, nullptr, TO_CHAR);
	act("$p writhes briefly in $n's grasp.", ch, weapon, nullptr, TO_ROOM);

	init_affect_obj(&oaf);
	oaf.where = TO_OBJ_APPLY;
	oaf.type = gsn_living_blade;
	oaf.aftype = AFT_SPELL;
	oaf.owner = ch->self;
	oaf.level = level;
	oaf.duration = level;
	oaf.location = obj_location(APPLY_DAMROLL);
	oaf.modifier = 0;
	oaf.end_fun = living_blade_end;
	oaf.tick_fun = 0;
	oaf.pulse_fun = living_blade_pulse;
	affect_to_obj(weapon, &oaf);

	oaf.location = obj_location(APPLY_HITROLL);
	affect_to_obj(weapon, &oaf);
}

/* Note: this is fugly. */

void living_blade_pulse(OBJ_DATA *obj, OBJ_AFFECT_DATA *af)
{
	char buf[MSL];
	CHAR_DATA *ch;

	if ((ch = Deref(obj->carried_by)) == nullptr)
		return;

	if (ch != Deref(af->owner))
	{
		if (number_percent() < 7 && af->location == obj_location(APPLY_DAMROLL))
		{
			switch (number_range(1, 3))
			{
				case 1:
					act("$p hisses at you: 'Insignificant whelp, you are unworthy of my power!'", ch, obj, nullptr, TO_CHAR);
					break;
				case 2:
					act("$p writhes in your grasp as you hear a faint cry of outrage.", ch, obj, nullptr, TO_CHAR);
					break;
				case 3:
					act("$p whispers menacingly: 'My master will devour your soul, blasphemer.'", ch, obj, nullptr, TO_CHAR);
					break;
			}
		}

		return;
	}

	if (!Deref(ch->fighting) && af->modifier == 0)
	{
		if (number_percent() < 4 && af->location == obj_location(APPLY_DAMROLL))
		{
			switch (number_range(1, 4))
			{
				case 1:
					sprintf(buf, "%sBlood... give me blood, %s, lest I feast upon thine....%s\n\r",
						get_char_color(ch, "red"),
						ch->name,
						END_COLOR(ch));
					break;
				case 2:
					sprintf(buf, "%sBaal will be most displeased to learn of your timidity....%s\n\r",
						get_char_color(ch, "red"),
						END_COLOR(ch));
					break;
				case 3:
					sprintf(buf, "%sI was meant to be wielded by hands more powerful than thine, mortal.%s\n\r",
						get_char_color(ch, "red"),
						END_COLOR(ch));
					break;
				case 4:
					sprintf(buf, "%sFool!  Wield me in battle and I will make thee as a god!%s\n\r",
						get_char_color(ch, "red"),
						END_COLOR(ch));
					break;
			}

			act("$p twists in your grasp, hissing caustically:", ch, obj, nullptr, TO_CHAR);
			send_to_char(buf, ch);
		}
	}

	if (!Deref(ch->fighting) && number_percent() <= 33)
	{
		OBJ_AFFECT_DATA af2;
		af2.where = af->where;
		af2.aftype = af->aftype;
		af2.type = af->type;
		af2.owner = af->owner;
		af2.level = af->level;
		af2.location = af->location;
		af2.modifier = af->modifier;
		af2.duration = af->duration;
		af2.end_fun = af->end_fun;
		af2.pulse_fun = af->pulse_fun;
		affect_remove_obj(obj, af, false);

		af2.modifier--;
		af2.modifier = std::max(0, (int)af2.modifier);
		affect_to_obj(obj, &af2);

		return;
	}
	else if (!Deref(ch->fighting))
	{
		return;
	}

	if (!(obj->wear_loc == WEAR_WIELD || obj->wear_loc == WEAR_DUAL_WIELD))
		return;

	if (is_npc(Deref(ch->fighting)) && number_percent() > 5)
		return;

	OBJ_AFFECT_DATA af2;
	af2.where = af->where;
	af2.aftype = af->aftype;
	af2.type = af->type;
	af2.owner = af->owner;
	af2.level = af->level;
	af2.location = af->location;
	af2.modifier = af->modifier;
	af2.duration = af->duration;
	af2.end_fun = af->end_fun;
	af2.pulse_fun = af->pulse_fun;
	affect_remove_obj(obj, af, false);

	if (is_npc(Deref(ch->fighting)) && af2.modifier <= 15)
	{
		af2.modifier++;
		af2.modifier = std::min((int)af2.modifier, 15);
	}
	else if (is_npc(Deref(ch->fighting)))
	{
		af2.modifier -= 2;
	}
	else
	{
		af2.modifier++;
		af2.modifier = std::min((int)af2.modifier, 50);
	}

	affect_to_obj(obj, &af2);

	if (number_percent() < 10 && af2.location == obj_location(APPLY_DAMROLL))
	{
		switch (number_range(1, 3))
		{
			case 1:
				act("A hollow laughter reaches your ears as $p pulses in your grasp.", ch, obj, nullptr, TO_CHAR);
				break;
			case 2:
				act("$p writhes as you faintly hear sounds not unlike cries of carnal ecstasy.", ch, obj, nullptr, TO_CHAR);
				break;
			case 3:
				act("$p cries with glee: 'Yes!  Yes!  Tear their heart out!'", ch, obj, nullptr, TO_CHAR);
				break;
		}
	}
}

void living_blade_end(OBJ_DATA *obj, OBJ_AFFECT_DATA *af)
{
	if (af->location == obj_location(APPLY_HITROLL))
		return;

	CHAR_DATA *carrier = Deref(obj->carried_by);

	if (carrier == nullptr)
		return;

	act("$p ceases its slight writhing and seems less animated.", carrier, obj, nullptr, TO_CHAR);
}

void traitor_pulse(CHAR_DATA *ch, AFFECT_DATA *af)
{
	if (!Deref(af->owner))
	{
		affect_remove(ch, af);
		return;
	}

	if (!is_same_group(ch, Deref(af->owner)) && af->duration == -1)
	{
		af->duration = 10;
		return;
	}
}

void spell_dark_familiar(int /* sn */, int /* level */, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	CHAR_DATA *fam;
	AFFECT_DATA af;
	char buf[MSL];
	int devil = -1;
	int vnum;
	int i;
	float hp_mod = 1;
	bool found = false;

	for (OwningListWalk<CHAR_DATA> walk(char_list); !walk.Done(); walk.Step())
	{
		CHAR_DATA *check = walk.Current();

		if (is_npc(check) && Deref(check->leader) == ch)
		{
			found = true;
			break;
		}
	}

	if (is_affected(ch, gsn_dark_familiar) && found)
	{
		send_to_char("You cannot call another familiar so soon.\n\r", ch);
		return;
	}

	for (i = 0; i < MAX_DEVIL; i++)
	{
		if (ch->pcdata->devildata[i] > 0)
		{
			devil = i;
			break;
		}
	}

	if (devil == -1)
	{
		send_to_char("You have not been granted the right to call upon an infernal familiar.\n\r", ch);
		return;
	}

	switch (devil)
	{
		case DEVIL_ASMODEUS:
			if (ch->pcdata->devildata[DEVIL_ASMODEUS] == 1)
			{
				vnum = MOB_VNUM_HAMATULA_FAM;
				hp_mod = 1.5;
			}
			else
			{
				vnum = MOB_VNUM_PITFIEND_FAM;
				hp_mod = 2.5;
			}
			break;
		case DEVIL_MOLOCH:
			vnum = MOB_VNUM_CORNOGUN_FAM;
			hp_mod = 0.75;
			break;
		case DEVIL_BAAL:
			vnum = MOB_VNUM_MINOTAUR_FAM;
			hp_mod = 2;
			break;
		case DEVIL_DISPATER:
			vnum = MOB_VNUM_IMP_FAM;
			hp_mod = 0.667;
			break;
		case DEVIL_MEPHISTO:
			vnum = MOB_VNUM_GEULGON_FAM;
			hp_mod = 1;
			break;
		default:
			RS.Logger.Warn("dark_familiar: invalid devil");
			return;
	}

	fam = create_mobile(get_mob_index(vnum));

	fam->level = ch->level;
	fam->max_hit = (short)(ch->max_hit * hp_mod);
	fam->hit = fam->max_hit;
	fam->damage[DICE_TYPE] = 3;
	fam->damage[DICE_NUMBER] = ch->level;
	fam->damage[DICE_BONUS] = ch->level / 3;

	if (ch->cabal)
		fam->cabal = ch->cabal;

	add_follower(fam, ch);

	fam->leader = ch->self;

	SET_BIT(fam->affected_by, AFF_CHARM);

	char_to_room(fam, ch->in_room);

	sprintf(buf, "%sA jagged incarnadine rift opens in mid-air, and $N emerges.%s",
		get_char_color(ch, "red"),
		END_COLOR(ch));

	act(buf, ch, nullptr, fam, TO_ALL);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.type = gsn_dark_familiar;
	af.aftype = AFT_TIMER;
	af.level = ch->level;
	af.owner = ch->self;
	af.duration = 64;
	affect_to_char(ch, &af);
}

/* The spell used to begin the demon-summoning rituals for AP favors. */
void spell_unholy_communion(int /* sn */, int level, CHAR_DATA *ch, SpellTarget /* vo */, CastMode /* mode */)
{
	AFFECT_DATA af;

	if (str_cmp(ch->Class()->name.c_str(), "anti-paladin"))
	{
		send_to_char("Only anti-paladins may call upon the demonic powers in this manner.\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_unholy_communion))
	{
		send_to_char("It would be most unwise to disturb the unholy powers again so soon.\n\r", ch);
		return;
	}

	if (ch->ghost > 0)
	{
		send_to_char("Dabbling with such powers while a ghost could easily result in your destruction.\n\r", ch);
		return;
	}

	if (!IS_SET(ch->in_room->room_flags, ROOM_DARK) && sun != SolarPosition::Sunset && sun != SolarPosition::Dark)
	{
		send_to_char("The unholy powers prefer to conduct their affairs under cover of darkness.\n\r", ch);
		return;
	}

	act("A chill breeze sweeps through the area as the shadows flicker malevolently.", ch, nullptr, nullptr, TO_ROOM);
	act("A sudden chill runs down your spine as you call upon the powers of darkness.", ch, nullptr, nullptr, TO_CHAR);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.type = gsn_unholy_communion;
	af.aftype = AFT_SPELL;
	af.level = level;
	af.owner = ch->self;
	af.duration = 12;
	af.end_fun = communion_end;
	affect_to_char(ch, &af);
}

void communion_end(CHAR_DATA *ch, AFFECT_DATA *af)
{
	AFFECT_DATA timer;

	if (af->duration == 0)
		send_to_char("The sense of palpable darkness dissipates as the period of communion ends.\n\r", ch);

	init_affect(&timer);
	timer.where = TO_AFFECTS;
	timer.type = gsn_unholy_communion;
	timer.aftype = AFT_TIMER;
	timer.level = ch->level;
	timer.owner = ch->self;
	timer.duration = 96;
	affect_to_char(ch, &timer);
}

void check_unholy_communion(CHAR_DATA *ch, char *argument)
{
	AFFECT_DATA *af;
	int demon = -1, type = -1;
	int i;
	int failed = 0;
	char *said;

	if (is_npc(ch))
		return;

	af = affect_find(ch->affected, gsn_unholy_communion);
	if (af->aftype == AFT_TIMER)
		return;

	if (str_cmp(ch->Class()->name.c_str(), "anti-paladin"))
		return;

	said = palloc_string(lowstring(argument));

	for (i = 0; i < MAX_GREATER + MAX_LESSER; i++)
	{
		if (strstr(said, demon_table[i].name))
		{
			if (demon_table[i].type == LESSER_DEMON && ch->level >= 25)
			{
				demon = demon_table[i].number;
				type = LESSER_DEMON;
				break;
			}
			else if (demon_table[i].type == GREATER_DEMON && ch->level > 34)
			{
				demon = demon_table[i].number;
				type = GREATER_DEMON;
				break;
			}
			else
			{
				continue;
			}
		}
	}

	free_pstring(said);

	if (type == -1)
		return;

	if ((!is_outside(ch) && !IS_SET(ch->in_room->room_flags, ROOM_DARK))
		|| (is_outside(ch) && sun != SolarPosition::Dark))
	{
		send_to_char("It occurs to you that a well-lit place is perhaps not ideal for this.\n\r", ch);
		return;
	}

	for (OwningListWalk<DESCRIPTOR_DATA> walk(descriptor_list); !walk.Done(); walk.Step())
	{
		DESCRIPTOR_DATA *d = walk.Current();

		CHAR_DATA *wch = Deref(d->character);

		if (wch == nullptr)
			continue;

		if (d->connected == CON_PLAYING 
			&& !is_immortal(wch)
			&& !is_npc(wch)
			&& wch->in_room->area == ch->in_room->area
			&& wch != ch)
		{
			send_to_char("A voice hisses in your mind: 'Ssssolitude, mortal.  There are othersss near...'\n\r", ch);
			return;
		}
	}

	if (type == LESSER_DEMON)
	{
		for (i = 0; i < MAX_LESSER; i++)
		{
			if (ch->pcdata->lesserdata[i] == FAVOR_FAILED)
				failed++;
			/*
				if (ch->pcdata->lesserdata[i] == FAVOR_IN_PROGRESS)
				{
					send_to_char("You have unresolved dealings with a lesser demon already!\n\r",ch);
					return;
				}
			*/
			if (ch->pcdata->lesserdata[i] >= FAVOR_GRANTED)
			{
				send_to_char("You have already received the favor of a lesser demon.\n\rFurther summons will not be answered.\n\r", ch);
				return;
			}
		}

		if (failed >= 3 || ch->pcdata->lesserdata[demon] == FAVOR_FAILED)
		{
			send_to_char("A voice whispers in your mind: 'You are not worth our time, mortal....'\n\r", ch);
			return;
		}

		ch->pcdata->lesserdata[demon] = FAVOR_IN_PROGRESS;
	}

	failed = 0;
	if (type == GREATER_DEMON)
	{
		for (i = 0; i < MAX_GREATER; i++)
		{
			if (ch->pcdata->greaterdata[i] == FAVOR_FAILED)
				failed++;

			if (failed >= 3 || ch->pcdata->greaterdata[demon] == FAVOR_FAILED)
			{
				send_to_char("A voice whispers in your mind: 'You are not worth our time, mortal....'\n\r", ch);
				return;
			}
			/*
				if (ch->pcdata->greaterdata[i] == FAVOR_IN_PROGRESS)
				{
					send_to_char("You have unresolved dealings with a greater demon already!\n\r",ch);
					return;
				}
			*/
			if (ch->pcdata->greaterdata[i] >= FAVOR_GRANTED)
			{
				send_to_char("You have already received the favor of a greater demon.\n\rFurther summons will not be answered.\n\r", ch);
				return;
			}
		}

		ch->pcdata->greaterdata[demon] = FAVOR_IN_PROGRESS;
	}

	WAIT_STATE(ch, 5 * PULSE_VIOLENCE);

	act("As the name of the $t demon escapes your lips, the shadows writhe violently.", ch, (type == LESSER_DEMON) ? "lesser" : "greater", nullptr, TO_CHAR);

	RS.Queue.AddToQueue(2, "check_unholy_communion", "act_queue", act_queue, "A sonorous throbbing fills your surroundings, and then all is deathly silent.", ch, nullptr, nullptr, TO_ALL);

	affect_remove(ch, af);

	RS.Queue.AddToQueue(3, "check_unholy_communion", "demon_appear", demon_appear, ch, demon, type);
}

void demon_appear(CHAR_DATA *ch, int demon, int type)
{
	std::string buffer;
	AFFECT_DATA af;
	int vnum = -1;
	CHAR_DATA *mob;

	if (type == LESSER_DEMON)
	{
		switch (demon)
		{
			case LESSER_BARBAS:
				vnum = MOB_VNUM_BARBAS;
				act("Frothing at the mouth, a livid lesser demon materializes before you!", ch, nullptr, nullptr, TO_ALL);
				break;
			case LESSER_AAMON:
				vnum = MOB_VNUM_AAMON;
				act("With a peal of laughter like the sound of a dying goat, a lesser demon appears!", ch, nullptr, nullptr, TO_ALL);
				break;
			case LESSER_MALAPHAR:
				vnum = MOB_VNUM_MALAPHAR;
				act("A well-dressed man with a wicked twinkle in his eye steps from the shadows!", ch, nullptr, nullptr, TO_ALL);
				break;
			case LESSER_FURCAS:
				vnum = MOB_VNUM_FURCAS;
				act("A shivering lesser demon materializes before you, keeping to the shadows.", ch, nullptr, nullptr, TO_ALL);
				break;
			case LESSER_IPOS:
				act("With a soft 'pop' and a flash of subdued reddish light, a horned demon appears!", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_IPOS;
				break;
			default:
				RS.Logger.Warn("demon_appear: invalid lesser");
				return;
		}
	}

	if (type == GREATER_DEMON)
	{
		switch (demon)
		{
			case GREATER_OZE:
				act("With a great sucking sound and a fine mist of blood, a fearsome demon appears!", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_OZE;
				break;
			case GREATER_GAMYGYN:
				act("A deceptively mellifluous chorus heralds the arrival of a massive darkened form!", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_GAMYGYN;
				break;
			case GREATER_OROBAS:
				act("In a flurry of blurred hands, feet, heads and hair, a gruesome demon appears!", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_OROBAS;
				break;
			case GREATER_GERYON:
				act("A swirl of mist rises and falls, revealing a terrible demon in its place!", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_GERYON;
				break;
			case GREATER_CIMERIES:
				act("A huge demon materializes in mid-air and crashes unceremoniously to the ground.", ch, nullptr, nullptr, TO_ALL);
				vnum = MOB_VNUM_CIMERIES;
				break;
			default:
				RS.Logger.Warn("demon_appear: invalid greater");
				return;
		}
	}

	if (vnum == -1)
		return;

	mob = create_mobile(get_mob_index(vnum));
	char_to_room(mob, ch->in_room);

	if (type == LESSER_DEMON)
	{
		init_affect(&af);
		af.where = TO_AFFECTS;
		af.aftype = AFT_INVIS;
		af.type = gsn_lesser_demon;
		af.owner = ch->self;
		af.level = 60;
		af.tick_fun = lesser_demon_tick;

		switch (demon)
		{
			case LESSER_BARBAS:
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "roars with anger and beats his meaty fists against his chest!");
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "Still growling, $N peers toward you with a sneering rictus of despite.", ch, nullptr, mob, TO_CHAR);
				RS.Queue.AddToQueue(6, "demon_appear", "do_say_queue", do_say_queue, mob, "Summon me,  you fool?  Summon ME!?"); 
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "I'll bet me reputation an' a slice o' me power that I'm about ta beat you senseless!");
				RS.Queue.AddToQueue(10, "demon_appear", "do_murder", do_murder, mob, ch->name);
				RS.Queue.AddToQueue(10, "demon_appear", "act_queue", act_queue, "With a feral leap and a scream, $N is suddenly upon you!", ch, nullptr, mob, TO_CHAR);
				af.duration = -1;
				affect_to_char(mob, &af);
				break;
			case LESSER_AAMON:
				WAIT_STATE(ch, 5 * PULSE_VIOLENCE);
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "twitches violently as he stares around,  bewildered.");
				RS.Queue.AddToQueue(4, "demon_appear", "do_whisper_queue", do_whisper_queue, mob, "And where am I now,  precisely?");
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "Jerking suddenly as if to watch in all directions at once, the demon spins.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "You've summoned me!  And now you will answer my riddle,  yes!");
				RS.Queue.AddToQueue(10, "demon_appear", "do_emote_queue", do_emote_queue, mob, "clears his throat and glances around pensively.");
				RS.Queue.AddToQueue(12, "demon_appear", "do_say_queue", do_say_queue, mob, "Most often by hoes and by gardeners I'm chased, ");
				RS.Queue.AddToQueue(13, "demon_appear", "do_say_queue", do_say_queue, mob, "They cut off my head and then smash it to paste;");
				RS.Queue.AddToQueue(14, "demon_appear", "do_say_queue", do_say_queue, mob, "Against them, however,  my body is braced, ");
				RS.Queue.AddToQueue(15, "demon_appear", "do_say_queue", do_say_queue, mob, "For always I'm growing due south of the waist.");
				RS.Queue.AddToQueue(16, "demon_appear", "do_say_queue", do_say_queue, mob, "Now then... what am I?");
				af.duration = 8;
				af.modifier = 0;
				affect_to_char(mob, &af);
				break;
			case LESSER_MALAPHAR:
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "'s eyes light up as he realizes where he is.");
				RS.Queue.AddToQueue(4, "demon_appear", "do_say_queue", do_say_queue, mob, "My friend!  My friend,  my patron,  my emptor!");
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "Malaphar sidles up to you, and with a conspiratorial wink, waves his hand.", ch, nullptr, nullptr, TO_CHAR);
				RS.Queue.AddToQueue(8, "demon_appear", "do_whisper_queue", do_whisper_queue, mob, "I have something... something in which you would most undoubtedly be interested.");
				RS.Queue.AddToQueue(10, "demon_appear", "do_say_queue", do_say_queue, mob, "Sale or trade only,  I'm afraid,  no credit.  And don't waste my time offering me paltry trifles.");
				af.duration = 7;
				affect_to_char(mob, &af);
				break;
			case LESSER_FURCAS:
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "appears shocked,  and he winces away from you automatically.");
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "Pawing his way around you, viewing you from all angles, Furcas blinks.", ch, nullptr, nullptr, TO_CHAR);
				RS.Queue.AddToQueue(6, "demon_appear", "do_whisper_queue", do_whisper_queue, mob, "...can it find us?  We think it cannot.  We hope it tries its hardest.");
				RS.Queue.AddToQueue(8, "demon_appear", "act_queue", act_queue, "Suddenly, you blink and Furcas has vanished, leaving a cold sniff in the air!", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(9, "demon_appear", "furcas_vanish", furcas_vanish, ch, mob);

				af.duration = 24;
				affect_to_char(mob, &af);
				break;
			case LESSER_IPOS:
				RS.Queue.AddToQueue(2, "demon_appear", "act_queue", act_queue, "$n, still steaming, looks around him with a small smile on his face.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "His gaze settles upon you, and his smile broadens to a genuine grin.", ch, nullptr, nullptr, TO_CHAR);
				RS.Queue.AddToQueue(6, "demon_appear", "do_say_queue", do_say_queue, mob, "Greetings my rageful,  irascible friend!  The time for your fury has come to an end."); 
				RS.Queue.AddToQueue(7, "demon_appear", "do_say_queue", do_say_queue, mob, "For a moment at least,  for you see,  I am weary of warriors bleak and dark paladins dreary.");
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "Instead,  it's my wish as I put pen to paper,  that you'll indulge me with a frolicsome caper.");
				RS.Queue.AddToQueue(9, "demon_appear", "do_say_queue", do_say_queue, mob, "Be mindful,  my ears are accustomed to rhymes; I hope you are willing to speak me four lines....");
				RS.Queue.AddToQueue(10, "demon_appear", "do_emote_queue", do_emote_queue, mob, "thrusts forward,  anticipating your poem with an evil gleam in his eye.");
				af.modifier = 0;
				af.duration = 8;
				affect_to_char(mob, &af);
				break;
			default:
				RS.Logger.Warn("demon_appear: invalid lesser");
				return;
		}
	}

	if (type == GREATER_DEMON)
	{
		init_affect(&af);
		af.where = TO_AFFECTS;
		af.aftype = AFT_INVIS;
		af.type = gsn_greater_demon;
		af.owner = ch->self;
		af.level = 60;
		af.tick_fun = greater_demon_tick;
		switch (demon)
		{
			case GREATER_OZE:
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "nearly collapses as he doubles over in sudden agony,  howling pitifully.");
				RS.Queue.AddToQueue(3, "demon_appear", "do_say_queue", do_say_queue, mob, "What have you done...?  What have you DONE?");
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "Blubbering like a child, $n slowly composes $mself and rises to $s \"feet.\"", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "$e points a hideously deformed arm toward you, dripping blood and bits of sinew.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "I charge you,  mortal,  with returning me to the abyss.  I have been plucked from a place... a place from whence I should not have been plucked.");
				RS.Queue.AddToQueue(10, "demon_appear", "do_emote_queue", do_emote_queue, mob, "shudders slightly before continuing.");
				RS.Queue.AddToQueue(11, "demon_appear", "do_say_queue", do_say_queue, mob, "I require your blood, meddler,  in order that I might survive long enough to return....  Speak the words,  whelp.  Yes or no?");
				af.duration = 6;
				affect_to_char(mob, &af);
				break;
			case GREATER_GAMYGYN:
				RS.Queue.AddToQueue(2, "demon_appear", "act_queue", act_queue, "The undulating, shimmering form before you rings with unearthly sound.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "Swooping toward your face, $n seems to peer directly into your eyes.", mob, nullptr, nullptr, TO_ROOM);

				buffer = fmt::format("{} I see you,  mortal.", ch->name);
				RS.Queue.AddToQueue(6, "demon_appear", "do_tell_queue", do_tell_queue, mob, buffer); 
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "A sudden voice echoes unsettlingly in your mind:", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(7, "demon_appear", "act_queue", act_queue, "You wince involuntarily, pictures of transactions gone wrong in your mind's eye.", mob, nullptr, ch, TO_VICT);

				buffer = fmt::format("{} I will not devour you; you may yet entertain me.  Rewards shall be yours if you provide me with the dead flesh of one of your aberrant lightwalking kin.  Do you submit yourself to my desire?", ch->name);
				RS.Queue.AddToQueue(9, "demon_appear", "do_tell_queue", do_tell_queue, mob, buffer);
				af.duration = 5;
				affect_to_char(mob, &af);
				break;
			case GREATER_OROBAS:
				RS.Queue.AddToQueue(2, "demon_appear", "act_queue", act_queue, "Orobas' many faces stare around the area, nonplussed by your summoning.", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(4, "demon_appear", "do_say_queue", do_say_queue, mob, "I see.");
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "A great howling sound boils into existence as Orobas' limbs flail wildly!", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "I am displeased to be here.");
				RS.Queue.AddToQueue(9, "demon_appear", "do_say_queue", do_say_queue, mob, "You will do my bidding,  mortal,  or I shall inform the abyss of your grievous error at once.");
				RS.Queue.AddToQueue(10, "demon_appear", "act_queue", act_queue, "The choir of blurred and screaming heads reaches a new pitch of fervor.", mob, nullptr, nullptr, TO_ALL);
				RS.Queue.AddToQueue(12, "demon_appear", "do_whisper_queue", do_whisper_queue, mob, "Speak now,  or forever mourn your decision.  Do you submit?");
				af.duration = 5;
				affect_to_char(mob, &af);
				break;
			case GREATER_GERYON:
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "smiles pleasantly,  extending a cool,  dry hand to shake your own.");
				RS.Queue.AddToQueue(4, "demon_appear", "do_say_queue", do_say_queue, mob, "It's wonderful to be back here,  I must say.  It's been far too long.  Who was the last fellow?  Ah,  yes....");
				RS.Queue.AddToQueue(5, "demon_appear", "do_emote_queue", do_emote_queue, mob, "seems to finger something in his pocket,  his eyes alight with pleasure.");
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "An uncomfortable sensation crawls over you as you eye this well-dressed demon.", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(8, "demon_appear", "do_say_queue", do_say_queue, mob, "But enough of my reminiscing!  I imagine you have something you wanted to discuss,  yes?  Power,  no doubt!");
				RS.Queue.AddToQueue(10, "demon_appear", "do_emote_queue", do_emote_queue, mob, "'s smile expands to a wider grin,  and his eyes flicker red for a moment.");
				RS.Queue.AddToQueue(11, "demon_appear", "act_queue", act_queue, "...though it may have been a trick of the light.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(12, "demon_appear", "do_say_queue", do_say_queue, mob, "So,  to business.  What shall it be,  then?  An eye or a finger?");
				af.duration = 5;
				affect_to_char(mob, &af);
				break;
			case GREATER_CIMERIES:
				WAIT_STATE(ch, 5 * PULSE_VIOLENCE);
				RS.Queue.AddToQueue(2, "demon_appear", "do_emote_queue", do_emote_queue, mob, "rises to his feet,  and in a sudden panic attempts to flee by air.");
				RS.Queue.AddToQueue(3, "demon_appear", "act_queue", act_queue, "The greater demon's pathetic wings, completely impotent, flap helplessly.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(4, "demon_appear", "act_queue", act_queue, "You stave off a pang of guilt at having summoned this massive beast to flounder.", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(6, "demon_appear", "act_queue", act_queue, "Your misplaced guilt quickly turns to fear as Cimeries rounds on you savagely!", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(7, "demon_appear", "act_queue", act_queue, "Before you can react, Cimeries has clamped your head between two massive claws!", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(9, "demon_appear", "act_queue", act_queue, "You gasp in pain, blood running down your face, as his talons pierce your nose and ear!", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(10, "demon_appear", "act_queue", act_queue, "$n speaks in a low grunting language, and you cannot understand a word.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(11, "demon_appear", "act_queue", act_queue, "$n tugs harshly on your ear and nose in turn, eliciting another gasp of pain.", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(13, "demon_appear", "act_queue", act_queue, "Suddenly, his cruel choice for you becomes clear: ear or nose?", mob, nullptr, ch, TO_VICT);
				RS.Queue.AddToQueue(15, "demon_appear", "act_queue", act_queue, "A shiver runs down your spine while you contemplate your fate.", mob, nullptr, ch, TO_VICT);
				af.duration = 4;
				affect_to_char(mob, &af);
				break;
			default:
				RS.Logger.Warn("demon_appear: invalid greater");
				return;
		}
	}
}

// A pact's owner can be a mob, and pcdata is null for every NPC, so there is no
// favor record to write to. The owner is resolved here rather than once at the
// top of the callers because do_tell and act reach write_to_buffer, which can
// close the socket and take the character with it.
void set_pact_favor(AFFECT_DATA *af, bool greater, int demon, int favor)
{
	CHAR_DATA *owner = Deref(af->owner);

	if (owner == nullptr || is_npc(owner))
		return;

	if (greater)
		owner->pcdata->greaterdata[demon] = favor;
	else
		owner->pcdata->lesserdata[demon] = favor;
}

void lesser_demon_tick(CHAR_DATA *mob, AFFECT_DATA *af)
{
	char buf[MSL];

	if (!is_npc(mob) || !Deref(af->owner))
		return;

	switch (mob->pIndexData->vnum)
	{
		case MOB_VNUM_BARBAS:
			break;
		case MOB_VNUM_FURCAS:
			if (Deref(af->owner) && af->duration == 12)
			{
				sprintf(buf, "%s Does it want a hint?  Does it?  We might not be in the same area as we were before, we might not... but always somewhere near, yes....", Deref(af->owner)->name);
				do_tell(mob, buf);
				break;
			}

			if (Deref(af->owner) && af->duration == 1)
			{
				sprintf(buf, "%s We give up... it cannnot find us... a pity, yes.  Goodbye, it.", Deref(af->owner)->name);
				do_tell(mob, buf);

				act("$n vanishes in a crimson flash!", mob, nullptr, nullptr, TO_ROOM);

				set_pact_favor(af, false, LESSER_FURCAS, FAVOR_FAILED);
				extract_char(mob, true);
			}

			break;
		case MOB_VNUM_AAMON:
			if (af->duration == 4)
			{
				do_emote(mob, "taps his foot irritably.");
				break;
			}

			if (af->duration == 1)
			{
				do_emote(mob, "laughs giddily and whirls to leave.");
				RS.Queue.AddToQueue(1, "lesser_demon_tick", "do_say_queue", do_say_queue, mob, "I'll be leaving now,  and leaving you to your thoughts.  You'll never know the answer to my riddle.");
				RS.Queue.AddToQueue(2, "lesser_demon_tick", "act_queue", act_queue, "With a puff of hazy purple smoke and a sound like a cough, $n disappears.", mob, nullptr, nullptr, TO_ROOM);
				RS.Queue.AddToQueue(3, "lesser_demon_tick", "delay_extract", delay_extract, mob);
			}
			break;
		case MOB_VNUM_MALAPHAR:
			if (af->duration % 2 == 0)
			{
				do_emote(mob, "taps his foot impatiently.");
				break;
			}

			if (af->duration == 1)
			{
				do_say(mob, "My friend, I have better things to do with my time.  A pity.");
				act("$n vanishes in a crimson flash!", mob, nullptr, nullptr, TO_ROOM);

				set_pact_favor(af, false, LESSER_MALAPHAR, FAVOR_FAILED);
				extract_char(mob, true);
			}
			break;
		case MOB_VNUM_IPOS:
			if (af->duration == 1)
			{
				do_say(mob, "I've better things to do with my time, than wait for you to mumble a rhyme!");
				act("$n vanishes in a crimson flash!", mob, nullptr, nullptr, TO_ROOM);

				set_pact_favor(af, false, LESSER_IPOS, FAVOR_FAILED);
				extract_char(mob, true);
			}
			break;
		default:
			return;
	}
}

void greater_demon_tick(CHAR_DATA *mob, AFFECT_DATA *af)
{
	char buf[MSL];

	if (!is_npc(mob) || !Deref(af->owner))
		return;

	switch (mob->pIndexData->vnum)
	{
		case MOB_VNUM_OZE:
			if (af->duration == 5)
			{
				do_emote(mob, "gives a convulsive shiver and seems to slide toward the ground.");
				break;
			}

			if (af->duration == 3)
			{
				act("Crying out suddenly, Oze begins to liquefy, giving off a hideous odor.", mob, nullptr, nullptr, TO_ROOM);
				break;
			}

			if (af->duration == 1)
			{
				sprintf(buf, "The abyss will not forget this treachery, %s.", Deref(af->owner)->name);
				do_whisper(mob, buf);

				act("The puddle of gore before you which was once a greater demon seeps downward.", mob, nullptr, nullptr, TO_ROOM);
				set_pact_favor(af, true, GREATER_OZE, FAVOR_FAILED);

				extract_char(mob, true);
				break;
			}

			break;
		case MOB_VNUM_GAMYGYN:
			if (af->duration == 1)
			{
				sprintf(buf, "%s You fool.  You utter fool.  You know not what power you have squandered.", Deref(af->owner)->name);
				do_tell(mob, buf);

				act("Flashing a great dark light, $n vanishes from sight.", mob, nullptr, nullptr, TO_ROOM);
				extract_char(mob, true);
				break;
			}

			break;
		case MOB_VNUM_OROBAS:
			if (af->duration == 1)
			{
				sprintf(buf, "%s, you fool.  You utter fool.  You know not what power you have squandered!", Deref(af->owner)->name);
				do_say(mob, buf);

				act("With a fierce snarl, and many assorted whispers, Orobas streaks into the sky.", mob, nullptr, nullptr, TO_ROOM);
				extract_char(mob, true);
				break;

			}
			break;
		case MOB_VNUM_GERYON:
			if (af->duration == 4)
			{
				do_say(mob, "It must be one or the other, friend.  An eye, or a finger.");
				do_emote(mob, "smiles irritably.");
				break;
			}

			if (af->duration == 3)
			{
				act("Exploding suddenly, $n's face darkens and his eyes seethe an angry red!", mob, nullptr, nullptr, TO_ALL);

				do_yell(mob, "WHY, BY THE FIVE DEVILS, MUST I BE SADDLED WITH SUCH INCOMPETENCE?!");
				do_emote(mob, "draws his howling visage close to your own, a mask of impenetrable hate.");

				act("Very suddenly, the greater demon composes himself and smiles firmly once more.", mob, nullptr, nullptr, TO_ALL);
				break;
			}

			if (af->duration == 2)
			{
				do_emote(mob, "'s eyes flash with anger.");
				do_say(mob, "EYE or FINGER, mortal, it's really very simple!");
				break;
			}

			if (af->duration == 1)
			{
				do_say(mob, "Very well, fool.  The lords of the abyss will hear of this.");

				act("Turning coldly and melting into a cool mist, $n wafts away on a breeze.", mob, nullptr, nullptr, TO_ALL);

				set_pact_favor(af, true, GREATER_GERYON, FAVOR_FAILED);

				extract_char(mob, true);
				break;
			}
			break;
		case MOB_VNUM_CIMERIES:
			if (af->duration == 3)
			{
				do_emote(mob, ", growing impatient, plucks at your ear and nose once more.");
				break;
			}

			if (af->duration == 2)
			{
				act("As blood trickles down your neck, your mind races to decide:  ear or nose?", mob, nullptr, Deref(af->owner),
					TO_VICT);
				break;

			}
			if (af->duration == 1)
			{
				act("In disgust, $n rips his claws free and moves his massive frame back.", mob, nullptr, nullptr, TO_ROOM);
				act("Slowly, the monstrous demon fades into shadows and dissipates.", mob, nullptr, nullptr, TO_ROOM);

				set_pact_favor(af, true, GREATER_CIMERIES, FAVOR_FAILED);
				extract_char(mob, true);
			}
			break;
		default:
			return;
	}
}

void furcas_vanish(CHAR_DATA *ch, CHAR_DATA *mob)
{
	ROOM_INDEX_DATA *pRoomIndex;
	long nocrash;

	for (nocrash = 1; nocrash < 1000000; nocrash++)
	{
		pRoomIndex = get_random_room(mob);

		if (nocrash > 100000)
			RS.Logger.Warn("Furcas bug!");

		if (!is_explore(pRoomIndex)
			&& !pRoomIndex->cabal
			&& pRoomIndex->area->area_type != ARE_UNOPENED
			&& pRoomIndex->area->area_type != ARE_SHRINE
			&& !IS_SET(pRoomIndex->room_flags, ROOM_NO_SUMMON_FROM)
			&& !IS_SET(pRoomIndex->room_flags, ROOM_NO_SUMMON_TO)
			&& !IS_SET(pRoomIndex->room_flags, ROOM_NO_GATE)
			&& (is_adjacent_area(ch->in_room->area, pRoomIndex->area) || (ch->in_room->area == pRoomIndex->area)))
		{
			break;
		}
	}

	char_from_room(mob);
	char_to_room(mob, pRoomIndex);
}

void spell_insanity(int sn, int level, CHAR_DATA *ch, [[maybe_unused]] SpellTarget vo, [[maybe_unused]] CastMode mode)
{
	AFFECT_DATA af;

	act("You feel a rush of dark power take over your body!", ch, nullptr, nullptr, TO_CHAR);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.level = level;
	af.type = sn;
	af.aftype = AFT_SPELL;
	af.duration = 3;
	af.modifier = level / 2;
	af.location = APPLY_DAMROLL;
	af.pulse_fun = insanity_pulse;
	af.end_fun = insanity_end;
	af.owner = ch->self;
	affect_to_char(ch, &af);

	af.pulse_fun = nullptr;
	af.end_fun = nullptr;
	af.location = APPLY_HITROLL;
	affect_to_char(ch, &af);
}

void insanity_pulse(CHAR_DATA *ch, [[maybe_unused]] AFFECT_DATA *af)
{
	CHAR_DATA *victim;
	int room;
	room = number_range(0, 5);

	if (number_percent() < 5)
		return;

	if (Deref(ch->fighting) != nullptr)
	{
		insanity_fight(ch);
		return;
	}
	else if (!is_immortal(ch))
	{
		WAIT_STATE(ch, 4 * PULSE_PER_SECOND);
	}

	for (victim = ch->in_room->people; victim != nullptr; victim = victim->next_in_room)
	{
		if (Deref(ch->fighting) != nullptr)
			return;

		if ((victim == ch) || (is_safe_new(ch, victim, false)) || (number_percent() > 95))
		{
			insanity_two(ch, room);
			break;
		}

		switch (number_range(1, 5))
		{
			case 1:
				act("With a wild look in $s eyes, $n charges into battle!", ch, nullptr, nullptr, TO_ROOM);
				act("A touch of froth escapes your lips as you charge into $N.", ch, nullptr, victim, TO_CHAR);
				do_bash(ch, victim->name);
				break;
			case 2:
				act("With a wild look in $s eyes, $n charges into battle!", ch, nullptr, nullptr, TO_ROOM);
				act("A touch of froth escapes your lips as you charge into $N.", ch, nullptr, victim, TO_CHAR);
				do_murder(ch, victim->name);
				break;
			case 3:
				act("$n flashes a quick grin, $s eyes gleaming with a dark madness.", ch, nullptr, nullptr, TO_ROOM);
				act("Coalesced energy erupts from $n's body, covering the area in flames.", ch, nullptr, nullptr, TO_ROOM);
				act("You utter arcane words as a ball of fire erupts from your body.", ch, nullptr, nullptr, TO_CHAR);
				spell_fireball(skill_lookup("fireball"), ch->level, ch, SpellTarget(), CastMode::Spell);
				break;
			case 4:
				insanity_two(ch, room);
				break;
			case 5:
				act("With a wild look in $s eyes, $n charges into battle!", ch, nullptr, nullptr, TO_ROOM);
				act("A touch of froth escapes your lips as you charge into $N.", ch, nullptr, victim, TO_CHAR);
				do_cleave(ch, victim->name);
				break;
		}
	}
}

void insanity_two(CHAR_DATA *ch, int room)
{
	ROOM_INDEX_DATA *in_room = ch->in_room;

	if (!in_room)
		return;

	// Each case below draws another direction when its own has no exit, by
	// calling this function again. In a room with no exit at all every draw
	// fails, and it called itself until the stack ran out. With nowhere to
	// run there is nothing to do.
	bool anyExit = false;

	for (auto pexit : in_room->exit)
	{
		if (pexit != nullptr)
			anyExit = true;
	}

	if (!anyExit)
		return;

	switch (room)
	{
		case Directions::North:
			if (in_room->exit[Directions::North] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_north(ch, "");
			}

			break;
		case Directions::East:
			if (in_room->exit[room] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_east(ch, "");
			}

			break;
		case Directions::South:
			if (in_room->exit[room] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_south(ch, "");
			}

			break;
		case Directions::West:
			if (in_room->exit[room] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_west(ch, "");
			}

			break;
		case Directions::Up:
			if (in_room->exit[room] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_up(ch, "");
			}

			break;
		case Directions::Down:
			if (in_room->exit[room] == nullptr)
			{
				room = number_range(0, 5);
				insanity_two(ch, room);
				return;
			}
			else
			{
				do_down(ch, "");
			}

			break;
	}
}

void insanity_end(CHAR_DATA *ch, [[maybe_unused]] AFFECT_DATA *af)
{
	send_to_char("Your sanity returns as the dark magic relinquishes control over your body.\n\r", ch);
	return;
}

void insanity_fight(CHAR_DATA *ch)
{
	CHAR_DATA *victim = Deref(ch->fighting);

	if (victim == nullptr)
		return;

	if (number_percent() < 50)
		return;

	switch (number_range(1, 5))
	{
		case 1:
			if (get_eq_char(ch, WEAR_WIELD) == nullptr)
				break;

			act("$n brutally drives $s weapon into your chest!", ch, nullptr, victim, TO_VICT);
			act("You brutally drive your weapon into $N's chest!", ch, nullptr, victim, TO_CHAR);
			act("$n brutally drives $s weapon into $N's chest!", ch, nullptr, victim, TO_NOTVICT);

			one_hit_new(ch, victim, TYPE_UNDEFINED, HIT_NOSPECIALS, HIT_UNBLOCKABLE, HIT_NOADD, 125, "crushing assault");

			if (number_percent() > 25)
			{
				act("Your head hits the ground as $n sweeps your legs from under you.", ch, nullptr, victim, TO_VICT);
				act("As $N recovers from your attack, you swiftly knock $S legs out from under $M.", ch, nullptr, victim, TO_CHAR);
				act("As $N sways under the force of $n's attack, $n knocks $S legs out from under $M.", ch, nullptr, victim, TO_NOTVICT);

				LAG_CHAR(victim, (int)(1.5 * PULSE_VIOLENCE));
			}

			WAIT_STATE(ch, PULSE_VIOLENCE);
			break;
		case 2:
			do_bash(ch, victim->name);
			break;
		case 3:
			act("$n grunts and growls unintelligible words.", ch, nullptr, nullptr, TO_ROOM);
			act("You grunt and growl unintelligible words.", ch, nullptr, nullptr, TO_CHAR);
			break;
		case 4:
			do_trip(ch, victim->name);
			break;
		case 5:
			act("$n screams arcane words of power in a fit of rage.", ch, nullptr, nullptr, TO_ROOM);
			act("As your insanity overtakes you, you scream arcane words in rage.", ch, nullptr, nullptr, TO_CHAR);

			switch (number_range(0, 3))
			{
				case 0:
					spell_curse(skill_lookup("curse"), ch->level, ch, victim, CastMode::Spell);
					break;
				case 1:
					spell_blindness(skill_lookup("blindness"), ch->level, ch, victim, CastMode::Spell);
					break;
				case 2:
					spell_energy_drain(skill_lookup("energy drain"), ch->level, ch, victim, CastMode::Spell);
					break;
				case 3:
					spell_iceball(skill_lookup("iceball"), ch->level, ch, SpellTarget(), CastMode::Spell);
					break;
			}

			act("As $n finishes $s incantation, $e charges you!", ch, nullptr, victim, TO_VICT);
			act("As $n finishes $s incantation, $e charges $N!", ch, nullptr, victim, TO_NOTVICT);
			act("Finishing your spell, you charge $N!", ch, nullptr, victim, TO_CHAR);

			do_bash(ch, victim->name);
			break;
	}
}

void gamygyn_tick(CHAR_DATA *ch, AFFECT_DATA *af)
{
	char buf[MSL];
	ROOM_INDEX_DATA *room = ch->in_room;
	OBJ_DATA *corpse;

	if (af->duration % 24 == 0)
	{
		sprintf(buf, "%sA dark soul writhes within you, discomfited, and you remember your bargain.%s\n\r",
			get_char_color(ch, "blue"),
			END_COLOR(ch));
		send_to_char(buf, ch);
	}

	if (af->duration == 1)
	{
		WAIT_STATE(ch, PULSE_VIOLENCE * 2);

		act("You feel a sudden wrenching pain from within, and collapse in agony.", ch, nullptr, nullptr, TO_CHAR);
		act("$n's face twists in sudden agony as $e collapses to the ground, writhing.", ch, nullptr, nullptr, TO_ROOM);
		act("Pure horror sweeps over you as you recall your bargain with the fiend Gamygyn!", ch, nullptr, nullptr, TO_CHAR);
		act("A razor-clawed hand bursts from your belly as the world fades to black....", ch, nullptr, nullptr, TO_CHAR);
		act("Blood fountains from $n's body as a clawed hand emerges from $s belly!", ch, nullptr, nullptr, TO_ROOM);
		act("A dripping demon emerges from the mangled remains and vanishes into the earth.", ch, nullptr, nullptr, TO_ROOM);

		raw_kill(ch, ch);

		for (corpse = room->contents; corpse; corpse = corpse->next_content)
		{
			if (corpse->item_type == ITEM_CORPSE_PC)
				break;
		}

		if (corpse && corpse->item_type == ITEM_CORPSE_PC)
			extract_obj(corpse);

		sprintf(buf, "%sMortal....  I was made a promise of flesh.  I claim thine....%s\n\r",
			get_char_color(ch, "red"),
			END_COLOR(ch));
		send_to_char(buf, ch);

		ch->pcdata->greaterdata[GREATER_GAMYGYN] = FAVOR_FAILED;
	}
}

void orobas_tick(CHAR_DATA *ch, AFFECT_DATA *af)
{
	char buf[MSL];
	ROOM_INDEX_DATA *room = ch->in_room;
	OBJ_DATA *corpse;

	if (af->duration % 24 == 0)
	{
		sprintf(buf, "%sA dark soul writhes within you, discomfited, and you remember your bargain.%s\n\r",
			get_char_color(ch, "red"),
			END_COLOR(ch));
		send_to_char(buf, ch);
	}

	if (af->duration == 1)
	{
		act("You feel a sudden wrenching pain from within, and collapse in agony.", ch, nullptr, nullptr, TO_CHAR);
		act("$n's face twists in sudden agony as $e collapses to the ground, writhing.", ch, nullptr, nullptr, TO_ROOM);
		act("Pure horror sweeps over you as you recall your bargain with the fiend Orobas!", ch, nullptr, nullptr, TO_CHAR);
		act("A razor-clawed hand bursts from your belly as the world fades to black....", ch, nullptr, nullptr, TO_CHAR);
		act("Blood fountains from $n's body as a clawed hand emerges from $s belly!", ch, nullptr, nullptr, TO_ROOM);
		act("A dripping demon emerges from the mangled remains and vanishes into the earth.", ch, nullptr, nullptr, TO_ROOM);

		raw_kill(ch, ch);

		for (corpse = room->contents; corpse; corpse = corpse->next_content)
		{
			if (corpse->item_type == ITEM_CORPSE_PC)
				break;
		}

		if (corpse && corpse->item_type == ITEM_CORPSE_PC)
			extract_obj(corpse);

		sprintf(buf, "%sMortal....  I was made a promise of flesh.  I claim thine....%s\n\r",
			get_char_color(ch, "red"),
			END_COLOR(ch));

		send_to_char(buf, ch);
		ch->pcdata->greaterdata[GREATER_OROBAS] = FAVOR_FAILED;
	}
}

void do_breath_mephisto(CHAR_DATA *ch, char *argument)
{
	CHAR_DATA *victim;

	if (get_skill(ch, skill_lookup("breath of mephisto")) < 5)
	{
		send_to_char("Huh?\n\r", ch);
		return;
	}

	WAIT_STATE(ch, PULSE_VIOLENCE * 2);

	if (is_affected(ch, skill_lookup("breath of mephisto")))
	{
		send_to_char("You cannot yet unleash another frigid blast.\n\r", ch);
		return;
	}

	if (argument[0] == '\0')
	{
		if (Deref(ch->fighting))
		{
			victim = Deref(ch->fighting);
		}
		else
		{
			send_to_char("Breathe on whom?\n\r", ch);
			return;
		}
	}
	else
	{
		victim = get_char_room(ch, argument);
	}

	if (!victim)
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if (number_percent() > (get_skill(ch, skill_lookup("breath of mephisto"))))
	{
		send_to_char("You fail to build up the intense cold within you.\n\r", ch);
		check_improve(ch, skill_lookup("breath of mephisto"), false, 2);
		return;
	}

	act("You begin building up the intense cold within you.", ch, nullptr, nullptr, TO_CHAR);
	act("$n's skin shifts to a shade of blue.", ch, nullptr, nullptr, TO_ROOM);

	RS.Queue.AddToQueue(3, "do_breath_mephisto", "mephisto_two", mephisto_two, ch, victim, argument);
}

void mephisto_two(CHAR_DATA *ch, CHAR_DATA *victim, char *argument)
{
	AFFECT_DATA af;

	if (!(Deref(ch->fighting)) && !(get_char_room(ch, argument)))
	{
		act("You let the intense cold dissipate, your target having escaped.", ch, nullptr, nullptr, TO_CHAR);
		return;
	}

	act("$n opens $s mouth and a plume of deathly cold issues forth!", ch, nullptr, nullptr, TO_ROOM);
	act("You open your mouth and unleash your icy fury!", ch, nullptr, nullptr, TO_CHAR);

	damage_new(ch, victim, ch->level * 3, TYPE_UNDEFINED, DAM_COLD, true, HIT_UNBLOCKABLE, HIT_NOADD, HIT_NOMULT, "icy breath");

	act("$n freezes in $s tracks under the icy onslaught.", victim, nullptr, ch, TO_ROOM);
	act("The intense cold shocks you into temporary immobility!", ch, nullptr, victim, TO_VICT);

	WAIT_STATE(ch, PULSE_VIOLENCE * 2);
	LAG_CHAR(victim, PULSE_VIOLENCE * 4);

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.aftype = AFT_TIMER;
	af.type = skill_lookup("breath of mephisto");
	af.owner = ch->self;
	af.duration = 4;
	af.modifier = 0;
	af.location = APPLY_NONE;
	affect_to_char(ch, &af);
}

void do_touch(CHAR_DATA *ch, char *argument)
{
	CHAR_DATA *victim;
	AFFECT_DATA af;
	int chance = 75;

	if (argument[0] == '\0')
	{
		if (Deref(ch->fighting))
		{
			victim = Deref(ch->fighting);
		}
		else
		{
			send_to_char("Touch who?\n\r", ch);
			return;
		}
	}
	else if ((victim = get_char_room(ch, argument)) == nullptr)
	{
		send_to_char("They aren't here.\n\r", ch);
		return;
	}

	if ((victim == ch))
	{
		send_to_char("You'll go blind.\n\r", ch);
		return;
	}

	if (get_eq_char(ch, WEAR_WIELD) != nullptr
		&& (get_eq_char(ch, WEAR_DUAL_WIELD) != nullptr && get_eq_char(ch, WEAR_SHIELD) != nullptr))
	{
		send_to_char("You must have a free hand to touch your opponent.\n\r", ch);
		return;
	}

	if (is_safe_new(ch, victim, true))
		return;

	if (Deref(ch->fighting))
		chance -= 20;

	if (victim->position == POS_SLEEPING)
		chance += 100;

	if (victim->position < POS_STANDING)
		chance += 10;

	if (number_percent() < chance)
	{
		WAIT_STATE(ch, PULSE_VIOLENCE * 2);

		act("You reach out and lay your hand on $N as $E bursts into flames!", ch, nullptr, victim, TO_CHAR);
		act("$n places his hand on you as you feel fire engulf your body!", ch, nullptr, victim, TO_VICT);
		act("$n places his hand on $N as $N bursts into flames!", ch, nullptr, victim, TO_NOTVICT);

		damage_new(ch, victim, ch->level * 2, TYPE_UNDEFINED, DAM_FIRE, true, HIT_UNBLOCKABLE, HIT_NOADD, HIT_NOMULT, "burning touch");

		if (is_affected(victim, skill_lookup("burning touch")))
			return;

		init_affect(&af);
		af.where = TO_AFFECTS;
		af.location = APPLY_NONE;
		af.modifier = 0;
		af.owner = ch->self;
		af.type = skill_lookup("burning touch");
		af.aftype = AFT_MALADY;
		af.end_fun = nullptr;
		af.pulse_fun = burning_pulse;
		af.duration = ch->level / 12;
		affect_to_char(victim, &af);
	}
	else
	{
		act("You reach out for $N, but $E twists away from you.", ch, nullptr, victim, TO_CHAR);
		act("$n reaches for you, but you twist away from $m.", ch, nullptr, victim, TO_VICT);
		act("$n reaches for $N, but $E twists away from $m.", ch, nullptr, victim, TO_NOTVICT);
		WAIT_STATE(ch, PULSE_VIOLENCE * 2);
	}
}

void check_orobas_gamygyn(CHAR_DATA *ch, CHAR_DATA *victim)
{
	OBJ_DATA *corpse;
	bool found = false;
	char buf[MSL];

	for (corpse = ch->in_room->contents; corpse; corpse = corpse->next_content)
	{
		if (corpse->item_type == ITEM_CORPSE_PC && !str_cmp(corpse->owner, victim->true_name))
		{
			found = true;
			break;
		}
	}

	if (!found)
		return;

	if (is_affected(ch, gsn_orobas_soul) && victim->Class()->name == "anti-paladin")
	{
		act("With a sound of rending flesh, something tears itself from your body!", ch, nullptr, nullptr, TO_CHAR);
		act("With a sound of rending flesh, something tears itself from $n's body!", ch, nullptr, nullptr, TO_ROOM);
		act("You fall to your knees, bellowing in horror and pain!", ch, nullptr, nullptr, TO_CHAR);
		act("$n falls to $s knees, bellowing in horror and pain!", ch, nullptr, nullptr, TO_ROOM);
		act("A flailing multi-armed demon rends hungrily at $N's corpse with its many arms!", ch, nullptr, victim, TO_ALL);
		act("Orobas turns to face you for a moment, and you feel infused with power!", ch, nullptr, nullptr, TO_CHAR);
		act("The monstrosity streaks away in a blur, cradling the corpse in its hands.", ch, nullptr, nullptr, TO_ALL);
		ch->pcdata->greaterdata[GREATER_OROBAS] = FAVOR_GRANTED;
		ch->pcdata->learned[skill_lookup("traitors luck")] = 1;
		extract_obj(corpse);
		return;
	}

	if (is_affected(ch, gsn_gamygyn_soul) && is_good(victim))
	{
		act("With a terrible wail, a figure composed of gloomy light springs from your torso!", ch, nullptr, nullptr, TO_CHAR);
		act("Suddenly, a figure composed of gloomy light springs from from $n's torso!", ch, nullptr, nullptr, TO_ROOM);
		act("Leaping upon the fresh corpse, the fiend howls with delight and devours it.", ch, nullptr, nullptr, TO_ALL);
		extract_obj(corpse);

		sprintf(buf, "Gamygyn tells you '%sYou have met your end of the bargain, mortal, and now I shall meet mine.%s'\n\r",
			get_char_color(ch, "tells"),
			END_COLOR(ch));

		send_to_char(buf, ch);
		send_to_char("You feel an influx of power at Gamygyn's words.\n\r", ch);
		act("Enveloped in a black glow, the demon vanishes from sight.", ch, nullptr, nullptr, TO_ALL);

		ch->pcdata->greaterdata[GREATER_GAMYGYN] = FAVOR_GRANTED;
		ch->pcdata->learned[skill_lookup("bloodlust")] = 1;
	}
}

void burning_pulse(CHAR_DATA *ch, AFFECT_DATA *af)
{
	CHAR_DATA *owner = Deref(af->owner);

	// The owner is gone once the character who lit the burn has been extracted,
	// and everything below needs them. Their level is the only thing scaling
	// the damage, and damage_new reads the source's own level besides, so there
	// is no attacker to attribute a hit to. The burn stops doing anything and
	// runs out its remaining duration quietly, which is what a mark of wrath
	// with a vanished owner does in the track listing. Removing the affect here
	// instead would mean mutating the list this tick is being walked from.
	if (owner == nullptr)
		return;

	if (number_percent() > 50)
		return;

	act("You scream in pain as fire erupts from within your body!", ch, nullptr, nullptr, TO_CHAR);
	act("$n screams in pain as fire erupts from within $s body!", ch, nullptr, nullptr, TO_ROOM);
	damage_new(owner, ch, owner->level / 2, skill_lookup("burning touch"), DAM_FIRE, true, HIT_UNBLOCKABLE, HIT_NOADD, HIT_NOMULT, "the consuming fire*");
}

void do_darksight(CHAR_DATA *ch, [[maybe_unused]] char *argument)
{
	AFFECT_DATA af;
	int number;

	if ((number = get_skill(ch, gsn_darksight)) == 0
		|| ch->level < skill_table[gsn_darksight].skill_level[class_index(ch->Class()->GetIndex())])
	{
		send_to_char("Huh?\n\r", ch);
		return;
	}

	if (is_affected(ch, gsn_darksight))
	{
		send_to_char("You are already peering intently into the shadows.\n\r", ch);
		return;
	}

	if (ch->pcdata->greaterdata[GREATER_GERYON] == GERYON_EYE)
	{
		send_to_char("You cannot do that with only one eye.\n\r", ch);
		return;
	}

	if (ch->mana < 40)
	{
		send_to_char("You don't have enough mana.\n\r", ch);
		return;
	}

	if ((number = number_percent()) > get_skill(ch, gsn_darksight))
	{
		send_to_char("You peer into the shadows but your vision stays the same.\n\r", ch);
		check_improve(ch, gsn_darksight, false, 2);
		ch->mana -= 20;
		return;
	}

	WAIT_STATE(ch, PULSE_VIOLENCE);

	act("Dark power surges through your eyes as you focus upon the shadows.", ch, nullptr, nullptr, TO_CHAR);
	ch->mana -= 40;

	init_affect(&af);
	af.where = TO_AFFECTS;
	af.type = gsn_darksight;
	af.owner = ch->self;
	af.aftype = AFT_SKILL;
	af.duration = 12;
	af.location = APPLY_NONE;
	af.modifier = 0;

	SET_BIT(af.bitvector, AFF_DARK_VISION);

	af.end_fun = darksight_end;
	affect_to_char(ch, &af);

	check_improve(ch, gsn_darksight, true, 1);
}

void darksight_end(CHAR_DATA *ch, [[maybe_unused]] AFFECT_DATA *af)
{
	AFFECT_DATA af2;

	init_affect(&af2);
	af2.where = TO_AFFECTS;
	af2.type = gsn_darksight;
	af2.owner = ch->self;
	af2.aftype = AFT_TIMER;
	af2.duration = 36;
	af2.modifier = 0;
	af2.location = APPLY_NONE;
	affect_to_char(ch, &af2);
}

/* Dark Insight -- Completely ripped from assess */

char *get_insight_line(long where[])
{
	char buf[MSL], last[MSL], *beep;
	int i;

	buf[0] = '\0';
	last[0] = '\0';

	for (i = 0; imm_flags[i].name != nullptr; i++)
	{
		if (IS_SET(where, imm_flags[i].bit))
		{
			if (str_cmp(last, ""))
			{
				strcat(buf, last);
				strcat(buf, ", ");
			}

			sprintf(last, "%s", imm_flags[i].name);
		}
	}

	if (str_cmp(buf, "") && str_cmp(last, ""))
	{
		strcat(buf, "and ");
		strcat(buf, last);
	}
	else if (!str_cmp(buf, "") && str_cmp(last, ""))
	{
		strcat(buf, last);
	}
	else
	{
		strcat(buf, "nothing");
	}

	beep = palloc_string(buf);
	return beep;
}

void spell_dark_insight(int /* sn */, int /* level */, CHAR_DATA *ch, SpellTarget vo, CastMode /* mode */)
{
	int found = 0;
	float dammod;
	CHAR_DATA *victim = vo.AsChar();

	act("You call upon the dark powers to reveal $N's weaknesses.", ch, nullptr, victim, TO_CHAR);
	act("$n utters arcane words as $e looks you over.", ch, nullptr, victim, TO_VICT);
	act("$n utters arcane words as $e looks $N over.", ch, nullptr, victim, TO_NOTVICT);

	act("$N appears to be resistant to $t.", ch, (char *)get_insight_line(victim->res_flags), victim, TO_CHAR);
	found++;

	act("$N appears to be immune to $t.", ch, (char *)get_insight_line(victim->imm_flags), victim, TO_CHAR);
	found++;

	act("$N appears to be vulnerable to $t.", ch, (char *)get_insight_line(victim->vuln_flags), victim, TO_CHAR);
	found++;

	dammod = victim->dam_mod;
	if (is_affected(victim, gsn_sanctuary))
		dammod *= .5;

	if (is_affected(victim, gsn_sanguine_ward))
		dammod *= .8;

	if (is_affected(victim, gsn_visceral))
		dammod *= .87;

	if (is_affected(victim, gsn_stoneskin))
		dammod *= .8;

	if (is_affected(victim, gsn_soften))
		dammod *= 1.3;

	if (victim->dam_mod < 20)
		act("$N is virtually impervious to harm!", ch, nullptr, victim, TO_CHAR);
	else if (victim->dam_mod <= 40)
		act("$N has extensive protection from all sorts of harm.", ch, nullptr, victim, TO_CHAR);
	else if (victim->dam_mod <= 60)
		act("$N is well protected from all sorts of harm.", ch, nullptr, victim, TO_CHAR);
	else if (victim->dam_mod <= 80)
		act("$N is somewhat protected from all sorts of harm.", ch, nullptr, victim, TO_CHAR);
	else if (victim->dam_mod <= 99)
		act("$N's susceptibility to damage is slightly reduced.", ch, nullptr, victim, TO_CHAR);
	else if (victim->dam_mod <= 100)
		act("$N does not appear to have any special protections.", ch, nullptr, victim, TO_CHAR);
	else
		act("$N is highly susceptible to all damage.", ch, nullptr, victim, TO_CHAR);

	found++;

	if (found == 0)
		send_to_char("Your insight cannot find a flaw to exploit.\n\r", ch);
}
