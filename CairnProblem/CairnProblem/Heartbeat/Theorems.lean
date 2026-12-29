import CairnProblem.Heartbeat.Definitions

namespace CairnProblem.Heartbeat

/-!
# Heartbeat

The two histories are the same ask, so `may_drop` returns the same `Bool`.
-/

theorem damage_in_the_window_matches_a_torn_write :
    observe .damagedInsideOneHeartbeat = observe .tornWrite := by
  simp [observe, ask]

end CairnProblem.Heartbeat
