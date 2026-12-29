import CairnProblem.Basic

namespace CairnProblem.Determinism

/-!
# Determinism

The replica owns no thread, socket, file or clock (`replica.h` lines 14–16).
A run is the fold of one step over the event list. There is no other input.
-/

/-- One event the host reports. -/
inductive Event
  | tick (now : Nat)
  | receive (fromServer : Server) (message : Nat)
  | synced (ticket : Nat) (succeeded : Bool)
  | append (client request firstOpen size : Nat)
  | read (client request : Nat)
  deriving DecidableEq

/-- The step appends the event's tag. The tag is part of the event, not a clock read inside. -/
def tag : Event → Nat
  | .tick now => now
  | .receive fromServer message => fromServer.val + message
  | .synced ticket succeeded => ticket + cond succeeded 1 0
  | .append client request firstOpen size => client + request + firstOpen + size
  | .read client request => client + request

/-- Answers already given, then this event's tag. -/
def step (answers : List Nat) (event : Event) : List Nat :=
  answers ++ [tag event]

/-- `implementation` and the spec are this fold. Both are the event list alone. -/
def implementation (events : List Event) : List Nat :=
  events.foldl step []

/-- The pure function the header promises. It is the same fold. -/
def spec (events : List Event) : List Nat :=
  events.foldl step []

end CairnProblem.Determinism
