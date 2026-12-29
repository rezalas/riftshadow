#include "catch.hpp"
#include "../code/db.h"
#include "../code/devextra.h"

// Every price a shop, a healer or a bounty quotes is scaled by inflation: how
// much of the world's gold the players hold. The world's gold is a setting
// multiplied by the number of characters above level 30, so on a server with no
// such character yet, or with the setting at zero, it is zero, and the scale was
// computed by dividing by it. Those are whole numbers, so that is not infinity
// but a trap: the first "list" or "buy" on a new server ended the process.

namespace
{
	/// Sets the two totals the scale is computed from, and puts back what was
	/// there when the scenario ends.
	class GoldTotals
	{
	public:
		GoldTotals(long held, long total) : savedHeld(player_gold), savedTotal(total_gold)
		{
			player_gold = held;
			total_gold = total;
		}

		~GoldTotals()
		{
			player_gold = savedHeld;
			total_gold = savedTotal;
		}

		GoldTotals(const GoldTotals &) = delete;
		GoldTotals &operator=(const GoldTotals &) = delete;

	private:
		long savedHeld;
		long savedTotal;
	};
}

SCENARIO("prices on a world with no gold to measure against", "[calculate_inflation]")
{
	GIVEN("players holding gold, and a world total of zero")
	{
		GoldTotals totals(5000, 0);

		THEN("prices are not scaled at all")
		{
			REQUIRE(calculate_inflation() == 1.00f);
		}
	}
}

SCENARIO("prices on a world with gold", "[calculate_inflation]")
{
	// The division is between whole numbers, so the scale is a step and not a
	// slope. That is how it has always behaved, and it is pinned here so that
	// the repair above is seen not to have changed it.
	GIVEN("players holding half of the world's gold")
	{
		GoldTotals totals(500, 1000);

		THEN("prices are not scaled")
		{
			REQUIRE(calculate_inflation() == 1.00f);
		}
	}

	GIVEN("players holding all of the world's gold")
	{
		GoldTotals totals(1000, 1000);

		THEN("prices are four times the base")
		{
			REQUIRE(calculate_inflation() == 4.00f);
		}
	}
}
