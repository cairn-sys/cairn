namespace CairnProblem.Order

/-!
# Order

`log.c` `apply`, lines 180–184, stores a new request at `++position`.
Positions therefore come out as 1, 2, 3, and so on.
-/

/-- Positions `1 .. n` in order. -/
def positions : Nat → List Nat
  | 0 => []
  | n + 1 => positions n ++ [n + 1]

/-- Positions are `1, 2, 3, ...` with no gap and no repeat. -/
def exactlyOnce (applied : List Nat) : Prop :=
  applied = positions applied.length

end CairnProblem.Order
