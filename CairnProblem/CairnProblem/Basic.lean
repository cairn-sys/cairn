/-!
# Shared words

Counts from `include/cairn/replica.h`. `popcount` and `isMajority` are
`election.c` lines 4–6: twice the overlapping servers, against the members.
-/

namespace CairnProblem

/-- A server number. The C interface allows `0` to `31`. -/
abbrev Server := Fin 32

/-- One stretch of damage after a restart, in bytes. `CAIRN_DAMAGE`. -/
def damageBytes : Nat := 16384

/-- How many requests one client may have open. `CAIRN_OPEN_REQUESTS`. -/
def openRequests : Nat := 16

/-- The newest storage and message version this library knows. `CAIRN_VERSION`. -/
def libraryVersion : Nat := 2

/-- How many bits of `n` are set. -/
def popcount (n : Nat) : Nat :=
  if h : n = 0 then 0 else n % 2 + popcount (n / 2)
termination_by n
decreasing_by
  simp_wf
  exact Nat.div_lt_self (Nat.pos_of_ne_zero h) (by decide)

/-- Strict majority: more than half of `n`. -/
def strictMajority (agree n : Nat) : Prop :=
  2 * agree > n

/-- `election.c` lines 4–6. -/
def isMajority (servers members : Nat) : Bool :=
  decide (popcount members < 2 * popcount (Nat.land servers members))

/-- Fewer than half of `total` are `bad`. -/
def fewerThanHalf (bad total : Nat) : Prop :=
  2 * bad < total

end CairnProblem
