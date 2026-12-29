import CairnProblem.Damage.Definitions

namespace CairnProblem.Heartbeat

/-!
# Heartbeat

`replica.h` lines 23–25 and `repair.c` lines 4–6. The code has no field
that says whether the bad bytes were a torn write or later damage.
Both are the same `DropAsk`.
-/

/-- The two histories the header says cannot be told apart. -/
inductive History
  | tornWrite
  | damagedInsideOneHeartbeat
  deriving DecidableEq

/-- Both histories are handed to `may_drop` as this same ask. -/
def ask : History → Damage.DropAsk
  | .tornWrite => {}
  | .damagedInsideOneHeartbeat => {}

/-- What the replica does next is `may_drop` of that ask. -/
def observe (history : History) : Bool :=
  Damage.mayDrop (ask history)

end CairnProblem.Heartbeat
