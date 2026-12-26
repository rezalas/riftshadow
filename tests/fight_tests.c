#include <string>

#include "catch.hpp"
#include "../code/fight.h"
#include "../code/entity/char_data.h"
#include "../code/entity/handles.h"
#include "../code/enums.h"
#include "../code/handler.h"
#include "../code/db.h"
#include "../code/recycle.h"
#include "../code/interp.h"
#include "world_fixture.h"

SCENARIO("testing updating victim position", "[update_pos]")
{
	GIVEN("a victim who is incapacitated with 1 or more hit points")
	{
		CHAR_DATA* victim = new CHAR_DATA;
		victim->hit = 12;
		victim->position = POS_STUNNED;

		WHEN("update_pos function is called")
		{
			update_pos(victim);

			THEN("their position is updated to POS_STANDING")
			{
				REQUIRE(victim->position == POS_STANDING);
				delete victim;
			}
		}
	}
}

//
// ch->fighting -- what it means for the reference to go away.
//
// stop_fighting is the only thing that clears the field, and it is easy to
// read it as lifetime bookkeeping because extract_char calls it. It is not.
// Of its ~70 callers exactly one -- extract_char -- is about death. The rest
// leave both characters completely alive: fleeing, `stop`, a wiznet freeze, a
// mob submerging, a spell breaking combat. So the rule it encodes is "the
// fight ended", which is a question about combat state, not about whether the
// other character still exists.
//
// These pin that behavior, because it is the specification against which any
// change to the field's type is judged.
//
// Fighting() is the single point that has to change if the field's type
// changes; every assertion below is written through it and stays as-is.
//

namespace
{
	CHAR_DATA *Fighting(CHAR_DATA *ch)
	{
		return Deref(ch->fighting);
	}

	/// stop_fighting walks char_list, so a character has to be on it to be
	/// reached at all. Characters come from new_char so that they are
	/// registered in the slot map and their liveness is a thing a test can
	/// assert on.
	CHAR_DATA *MakeCombatant()
	{
		CHAR_DATA *ch = new_char();
		ch->hit = 100;
		ch->position = POS_FIGHTING;

		char_list.push_front(std::unique_ptr<CHAR_DATA>(ch));
		ch->globalNode = char_list.begin();

		return ch;
	}

	void ClearCombatants()
	{
		// Erasing the node is what destroys the character now, so clearing the
		// list is the whole teardown.
		char_list.clear();
	}
}

SCENARIO("stop_fighting with fBoth ends the fight on both sides", "[stop_fighting]")
{
	GIVEN("two characters fighting each other")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *victim = MakeCombatant();

		ch->fighting = victim->self;
		victim->fighting = ch->self;

		WHEN("one of them stops fighting with fBoth set")
		{
			stop_fighting(ch, true);

			THEN("neither is fighting any more")
			{
				REQUIRE(Fighting(ch) == nullptr);
				REQUIRE(Fighting(victim) == nullptr);
			}

			THEN("both are still perfectly live characters")
			{
				// This is the whole reason the clear cannot be replaced by a
				// liveness check: nobody died, the fight just ended.
				REQUIRE(Deref(ch->self) == ch);
				REQUIRE(Deref(victim->self) == victim);
			}
		}

		ClearCombatants();
	}
}

SCENARIO("stop_fighting without fBoth clears only the character named", "[stop_fighting]")
{
	GIVEN("two characters fighting each other")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *victim = MakeCombatant();

		ch->fighting = victim->self;
		victim->fighting = ch->self;

		WHEN("one of them stops fighting with fBoth clear")
		{
			stop_fighting(ch, false);

			THEN("the other keeps swinging at it")
			{
				// The asymmetry is load-bearing: this is how a character
				// disengages while remaining a target.
				REQUIRE(Fighting(ch) == nullptr);
				REQUIRE(Fighting(victim) == ch);
			}
		}

		ClearCombatants();
	}
}

SCENARIO("stop_fighting leaves a fight it is not part of alone", "[stop_fighting]")
{
	GIVEN("two separate fights in progress")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *victim = MakeCombatant();
		CHAR_DATA *bystander = MakeCombatant();
		CHAR_DATA *itsTarget = MakeCombatant();

		ch->fighting = victim->self;
		victim->fighting = ch->self;
		bystander->fighting = itsTarget->self;
		itsTarget->fighting = bystander->self;

		WHEN("the first fight is stopped")
		{
			stop_fighting(ch, true);

			THEN("the unrelated fight is untouched")
			{
				REQUIRE(Fighting(bystander) == itsTarget);
				REQUIRE(Fighting(itsTarget) == bystander);
			}
		}

		ClearCombatants();
	}
}

SCENARIO("stop_fighting puts everyone it clears back on their feet", "[stop_fighting]")
{
	GIVEN("two characters fighting each other")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *victim = MakeCombatant();

		ch->fighting = victim->self;
		victim->fighting = ch->self;

		WHEN("the fight is stopped on both sides")
		{
			stop_fighting(ch, true);

			THEN("both are standing rather than still in a fighting stance")
			{
				REQUIRE(ch->position == POS_STANDING);
				REQUIRE(victim->position == POS_STANDING);
			}
		}

		ClearCombatants();
	}
}

SCENARIO("stop_fighting strips entwine from everyone it clears", "[stop_fighting]")
{
	GIVEN("two characters fighting each other, both entwined")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *victim = MakeCombatant();

		ch->fighting = victim->self;
		victim->fighting = ch->self;

		for (CHAR_DATA *each : {ch, victim})
		{
			AFFECT_DATA af;
			init_affect(&af);
			af.type = gsn_entwine;
			af.where = TO_AFFECTS;
			af.duration = 5;
			affect_to_char(each, &af);
		}

		REQUIRE(is_affected(ch, gsn_entwine) == true);
		REQUIRE(is_affected(victim, gsn_entwine) == true);

		WHEN("the fight is stopped on both sides")
		{
			stop_fighting(ch, true);

			THEN("neither is entwined any more")
			{
				// Being held in place is a property of the fight, so it goes
				// when the fight does -- for the attacker as well as the
				// character stop_fighting was called on.
				REQUIRE(is_affected(ch, gsn_entwine) == false);
				REQUIRE(is_affected(victim, gsn_entwine) == false);
			}
		}

		ClearCombatants();
	}
}

SCENARIO("stop_fighting reaches only characters on char_list", "[stop_fighting]")
{
	GIVEN("an attacker that is not on the global character list")
	{
		CHAR_DATA *ch = MakeCombatant();
		CHAR_DATA *offList = new_char();
		offList->hit = 100;
		offList->fighting = ch->self;

		WHEN("the character it is attacking stops fighting with fBoth set")
		{
			stop_fighting(ch, true);

			THEN("the off-list attacker still refers to it")
			{
				// Documents the mechanism's reach rather than a reachable game
				// state: the sweep is over char_list, so anything not on that
				// list keeps its reference. That is exactly the gap a handle
				// closes, and it is why the field's type matters.
				REQUIRE(Fighting(offList) == ch);
			}
		}

		free_char(offList);
		ClearCombatants();
	}
}

SCENARIO("a reference to a freed opponent reads as nothing", "[stop_fighting]")
{
	GIVEN("an attacker whose target the sweep cannot reach")
	{
		CHAR_DATA *attacker = MakeCombatant();
		CHAR_DATA *target = new_char();

		attacker->fighting = target->self;

		REQUIRE(Fighting(attacker) == target);

		WHEN("the target is freed without any scrub running")
		{
			// The counterpart to the test above: that one shows the sweep's
			// reach ends at char_list, this one shows what now covers the gap.
			// A raw pointer here was a reference into a character struct that
			// the free list can hand straight back out to the next new_char.
			free_char(target);

			THEN("the reference reads as nothing rather than as recycled memory")
			{
				REQUIRE(Fighting(attacker) == nullptr);
			}
		}

		ClearCombatants();
	}
}
static bool CommandExists(const char *name)
{
	for (auto cmd = 0; !cmd_table[cmd].name.empty(); cmd++)
	{
		if (cmd_table[cmd].name == name)
			return true;
	}

	return false;
}

SCENARIO("the command names exempted by movement and silence affects", "[interp][whitelist]")
{
	// interpret matches what the player typed against cmd_table by prefix, then
	// compares cmd_table[cmd].name against these literals. A literal naming no
	// command exempts nothing, and until the comparisons here were string
	// comparisons rather than pointer comparisons there was no way to notice.
	GIVEN("the command names the whitelists exempt")
	{
		WHEN("each is looked up in the command table")
		{
			THEN("the exemptions players rely on name real commands")
			{
				REQUIRE(CommandExists("astrip"));
				REQUIRE(CommandExists("immtalk"));
				REQUIRE(CommandExists("look"));
				REQUIRE(CommandExists("who"));
				REQUIRE(CommandExists("tell"));
				REQUIRE(CommandExists("reply"));
				REQUIRE(CommandExists("say"));
				REQUIRE(CommandExists("cast"));
				REQUIRE(CommandExists("gtell"));
				REQUIRE(CommandExists("score"));
			}

			THEN("the three that name nothing are still inert")
			{
				// Not commands. "gt" is harmless because typing it prefix-matches
				// "gtell", which is exempted in its own right. "examine" is
				// commented out of the table and "trustall" was never in it. If
				// any of these becomes a command, revisit the lists that name it.
				REQUIRE_FALSE(CommandExists("gt"));
				REQUIRE_FALSE(CommandExists("examine"));
				REQUIRE_FALSE(CommandExists("trustall"));
			}
		}
	}
}

//
// headbutt's knockout and the two immunities that block it.
//
// The knockout puts an AFF_SLEEP on the victim, so IMM_BASH and IMM_SLEEP both
// have to stop it. The test they were behind read
// `IS_SET(imm, IMM_BASH && !IS_SET(imm, IMM_SLEEP))`, and the inner expression
// is a boolean, so what reached IS_SET as a bit position was 0 or 1. Bit 0 is
// IMM_SUMMON, which has nothing to do with being knocked out, and neither
// IMM_BASH (4) nor IMM_SLEEP (26) was ever consulted.
//
// The knockout is a three percent roll, so each case runs the attack until it
// either fires or the attempts run out. The victim who is immune to nothing is
// the control: without it, "the immune victim was never knocked out" would pass
// just as well on a build where nobody is ever knocked out at all.
//

static bool HeadbuttEverKnocksOut(CHAR_DATA *ch, CHAR_DATA *victim, int attempts)
{
	for (int attempt = 0; attempt < attempts; attempt++)
	{
		ch->hit = ch->max_hit;
		victim->hit = victim->max_hit;
		victim->position = POS_FIGHTING;
		ch->position = POS_FIGHTING;
		ch->fighting = victim->self;

		do_headbutt(ch, (char *)"");

		// Both halves of the knockout, because they are guarded separately.
		// affect_to_char refuses an AFF_SLEEP affect from anybody immune to
		// sleep, so the affect alone would report the immunity check that runs
		// after this one. The position is set by this branch and nothing else.
		if (is_affected(victim, gsn_headbutt) || victim->position == POS_SLEEPING)
			return true;
	}

	return false;
}

SCENARIO("a headbutt knockout is blocked by the immunities that cover it", "[do_headbutt]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("a fighter headbutting somebody who is immune to nothing")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto ch = world.CreatePlayer("Basher", room);
		auto victim = world.CreatePlayer("Target", room);

		ch->pcdata->learned[gsn_headbutt] = 100;
		ch->max_hit = victim->max_hit = 100000;

		WHEN("the attack is repeated until the knockout comes up")
		{
			THEN("the victim is knocked out")
			{
				REQUIRE(HeadbuttEverKnocksOut(ch, victim, 500));
			}
		}
	}

	GIVEN("a victim immune to bashing")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto ch = world.CreatePlayer("Basher", room);
		auto victim = world.CreatePlayer("Target", room);

		ch->pcdata->learned[gsn_headbutt] = 100;
		ch->max_hit = victim->max_hit = 100000;
		SET_BIT(victim->imm_flags, IMM_BASH);

		WHEN("the attack is repeated far past the point the knockout would land")
		{
			THEN("it never lands")
			{
				REQUIRE_FALSE(HeadbuttEverKnocksOut(ch, victim, 500));
			}
		}
	}

	GIVEN("a victim immune to sleep")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto ch = world.CreatePlayer("Basher", room);
		auto victim = world.CreatePlayer("Target", room);

		ch->pcdata->learned[gsn_headbutt] = 100;
		ch->max_hit = victim->max_hit = 100000;
		SET_BIT(victim->imm_flags, IMM_SLEEP);

		WHEN("the attack is repeated far past the point the knockout would land")
		{
			THEN("it never lands")
			{
				REQUIRE_FALSE(HeadbuttEverKnocksOut(ch, victim, 500));
			}
		}
	}

	GIVEN("a victim immune only to summoning")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto ch = world.CreatePlayer("Basher", room);
		auto victim = world.CreatePlayer("Target", room);

		ch->pcdata->learned[gsn_headbutt] = 100;
		ch->max_hit = victim->max_hit = 100000;
		SET_BIT(victim->imm_flags, IMM_SUMMON);

		WHEN("the attack is repeated until the knockout comes up")
		{
			THEN("summoning immunity does not protect them")
			{
				REQUIRE(HeadbuttEverKnocksOut(ch, victim, 500));
			}
		}
	}
}

// Empathy links a paladin to somebody else: a quarter of what hurts the linked
// character is taken by the paladin instead. Two paladins can link to each
// other, and then each share is handed back across the link in turn. The
// shares shrink to nothing in a few steps, but a share of nothing was handed
// on as well, and that never ended.

SCENARIO("damage to one of two characters who are linked to each other", "[damage_new][empathy]")
{
	TestWorld::WireSkillNumbers();

	GIVEN("two paladins each linked to the other, and somebody to hit one of them")
	{
		TestWorld world;
		auto room = world.CreateRoom();
		auto first = world.CreatePlayer("First", room, CLASS_PALADIN);
		auto second = world.CreatePlayer("Second", room, CLASS_PALADIN);
		auto attacker = world.CreatePlayer("Attacker", room);

		for (CHAR_DATA *each : {first, second, attacker})
			each->hit = each->max_hit = 10000;

		AFFECT_DATA link;

		init_affect(&link);
		link.type = gsn_empathy;
		link.where = TO_AFFECTS;
		link.duration = 12;

		link.owner = second->self;
		affect_to_char(first, &link);

		link.owner = first->self;
		affect_to_char(second, &link);

		WHEN("one of them is hit")
		{
			damage_new(attacker, first, 400, TYPE_HIT, DAM_BASH, true, HIT_UNBLOCKABLE, HIT_NOADD, HIT_NOMULT, "blow");

			THEN("the link carries a few shrinking shares back and forth, and then stops")
			{
				// A fixture character shrugs every blow off, so how much lands
				// is not what is looked at. Each crossing of the link is one
				// line to everyone in the room.
				std::string seen = TestWorld::Output(attacker);
				size_t crossings = 0;

				for (size_t at = seen.find("spiritual link"); at != std::string::npos;
					at = seen.find("spiritual link", at + 1))
				{
					crossings++;
				}

				REQUIRE(crossings >= 2);
				REQUIRE(crossings <= 8);
			}
		}

		WHEN("the one linked to has left the game")
		{
			affect_strip(second, gsn_empathy);
			first->affected.front().owner = {};

			damage_new(attacker, first, 400, TYPE_HIT, DAM_BASH, true, HIT_UNBLOCKABLE, HIT_NOADD, HIT_NOMULT, "blow");

			THEN("the blow is dealt with, and nothing crosses a link with nobody on the end of it")
			{
				REQUIRE(TestWorld::Heard(first, "Attacker"));
				REQUIRE_FALSE(TestWorld::Heard(first, "spiritual link"));
			}
		}

	}
}
