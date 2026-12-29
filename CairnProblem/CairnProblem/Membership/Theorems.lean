import CairnProblem.Membership.Definitions
import CairnProblem.Membership.Lemmas.Bits

namespace CairnProblem.Membership

/-!
# Membership

The one-server test is the safety fact: majorities of the two sets meet.
The other theorems are the guards in `leader.c`. A timeout clears a change
that has not been written. It leaves a written change in place. None of
these is a proof that every execution of the C program meets the header.
-/

theorem one_server_apart_majorities_meet
    (old new votesOld votesNew : Nat)
    (hDiff : popcount (old ^^^ new) = 1)
    (hOld : strictMajority (popcount (votesIn votesOld old)) (popcount old))
    (hNew : strictMajority (popcount (votesIn votesNew new)) (popcount new)) :
    setsMeet (votesIn votesOld old) (votesIn votesNew new) := by
  unfold setsMeet
  intro hdis
  have hUnion := union_of_one_bit old new hDiff
  have hxSub : votesIn votesOld old &&& (old ||| new) = votesIn votesOld old := by
    rw [votesIn, Nat.and_assoc, and_or_self]
  have hySub : votesIn votesNew new &&& (old ||| new) = votesIn votesNew new := by
    rw [votesIn, Nat.and_assoc, Nat.or_comm (x := old), and_or_self]
  have hBoth :
      (votesIn votesOld old ||| votesIn votesNew new) &&& (old ||| new) =
        votesIn votesOld old ||| votesIn votesNew new := by
    rw [Nat.and_or_distrib_right, hxSub, hySub]
  have hle :
      popcount (votesIn votesOld old ||| votesIn votesNew new) ≤
        popcount (old ||| new) :=
    popcount_le_of_subset _ _ hBoth
  have hadd :
      popcount (votesIn votesOld old ||| votesIn votesNew new) =
        popcount (votesIn votesOld old) + popcount (votesIn votesNew new) :=
    popcount_or_disjoint _ _ hdis
  have hOld' : popcount old < 2 * popcount (votesIn votesOld old) := hOld
  have hNew' : popcount new < 2 * popcount (votesIn votesNew new) := hNew
  omega

theorem an_empty_proposal_is_refused (r : ChangeRequest) (h : r.proposed = 0) :
    acceptsShape r = false := by
  simp [acceptsShape, h]

theorem a_wider_change_is_refused (r : ChangeRequest)
    (h : popcount (r.proposed ^^^ r.members) ≠ 1) :
    acceptsShape r = false := by
  simp [acceptsShape, h]

theorem a_handoff_refuses_the_change (r : ChangeRequest) (h : r.handing = true) :
    acceptsShape r = false := by
  simp [acceptsShape, h]

theorem a_second_change_is_refused (r : ChangeRequest) (h : r.changing = true) :
    acceptsShape r = false := by
  simp [acceptsShape, h]

theorem the_entry_is_written_only_after_the_log_is_committed
    (changesTo commit last : Nat) (hasRoom : Bool)
    (h : logsMembership changesTo commit last hasRoom = true) :
    changesTo ≠ 0 ∧ commit = last ∧ hasRoom = true := by
  simp [logsMembership, Bool.and_eq_true] at h
  obtain ⟨⟨hTo, hCommit⟩, hRoom⟩ := h
  exact ⟨hTo, hCommit, hRoom⟩

theorem a_written_change_clears_the_pending_value
    (changesTo commit last : Nat) (hasRoom : Bool)
    (h : logsMembership changesTo commit last hasRoom = true) :
    changesAfterLog changesTo commit last hasRoom = 0 := by
  simp [changesAfterLog, h]

theorem a_timeout_clears_a_pending_change (now deadline changesTo : Nat)
    (h : deadline ≤ now) :
    changesAfterTick now deadline changesTo = 0 := by
  simp [changesAfterTick, h]

theorem a_timeout_does_not_log (now deadline changesTo commit last : Nat)
    (hasRoom : Bool) (h : deadline ≤ now) :
    logsMembership (changesAfterTick now deadline changesTo) commit last hasRoom = false := by
  simp [changesAfterTick, logsMembership, h]

theorem a_timeout_drops_a_held_change (proposed now deadline : Nat)
    (h : deadline ≤ now) :
    step (.held proposed) (.tick now deadline) = .idle := by
  simp [step, h]

theorem a_held_change_is_logged_only_when_committed
    (proposed commit last : Nat) (hasRoom : Bool)
    (h : logsMembership proposed commit last hasRoom = true) :
    step (.held proposed) (.commitCheck commit last hasRoom) = .logged proposed := by
  simp [step, h]

theorem a_held_change_waits_while_the_log_is_behind
    (proposed commit last : Nat) (hasRoom : Bool) (h : commit ≠ last) :
    step (.held proposed) (.commitCheck commit last hasRoom) = .held proposed := by
  simp [step, logsMembership, h]

theorem a_logged_change_survives_the_timeout
    (proposed now deadline : Nat) :
    step (.logged proposed) (.tick now deadline) = .logged proposed := by
  simp [step]

theorem a_pending_change_declines_commands
    (possible leader handing : Bool) (changesTo : Nat) (h : changesTo ≠ 0) :
    declinesAppend possible leader handing changesTo = true := by
  simp [declinesAppend, h]

theorem a_handoff_declines_commands (possible leader : Bool) (changesTo : Nat) :
    declinesAppend possible leader true changesTo = true := by
  simp [declinesAppend]

theorem a_commit_moves_only_in_the_current_term
    (index commit termAtIndex term durable membersIndex : Nat)
    (h : commitsIndex index commit termAtIndex term durable membersIndex = true) :
    termAtIndex = term ∧ commit < index ∧ membersIndex ≤ durable := by
  simp [commitsIndex, Bool.and_eq_true] at h
  obtain ⟨⟨hPast, hTerm⟩, hDurable⟩ := h
  exact ⟨hTerm, hPast, hDurable⟩

theorem a_read_waits_for_an_entry_of_this_term
    (isLeader : Bool) (client commitTerm term : Nat) (hasRoom : Bool)
    (h : commitTerm ≠ term) :
    servesRead isLeader client commitTerm term hasRoom = false := by
  simp [servesRead, h]

theorem a_pending_change_refuses_transfer
    (stopped leader handing isPeer : Bool) (changesTo server servers : Nat)
    (h : changesTo ≠ 0) :
    acceptsTransfer stopped leader handing isPeer changesTo server servers = false := by
  simp [acceptsTransfer, h]

end CairnProblem.Membership
