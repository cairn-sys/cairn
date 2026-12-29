import CairnProblem.Basic

namespace CairnProblem.Membership

/-!
# Bit counts

Identities used by the one-server majority argument. `popcount` is the
function in `Basic.lean`.
-/

theorem popcount_zero : popcount 0 = 0 := by
  unfold popcount
  rfl

theorem popcount_eq (n : Nat) : popcount n = n % 2 + popcount (n / 2) := by
  conv =>
    lhs
    rw [popcount.eq_def]
  split
  · rename_i h
    simp only [h, Nat.zero_mod, Nat.zero_div, popcount_zero]
  · rfl

theorem bit_sum (a b : Nat) :
    a % 2 + b % 2 = (a ^^^ b) % 2 + 2 * ((a &&& b) % 2) := by
  have ha : a % 2 = 0 ∨ a % 2 = 1 := by omega
  have hb : b % 2 = 0 ∨ b % 2 = 1 := by omega
  rcases ha with ha | ha <;> rcases hb with hb | hb
  · have hnot : ¬ (a &&& b) % 2 = 1 := by
      simp [ha, hb, Nat.and_mod_two_eq_one]
    have hxor : ¬ (a ^^^ b) % 2 = 1 := by
      simp [ha, hb, Nat.xor_mod_two_eq_one]
    omega
  · have hnot : ¬ (a &&& b) % 2 = 1 := by
      simp [ha, hb, Nat.and_mod_two_eq_one]
    have hxor : (a ^^^ b) % 2 = 1 := by
      simp [ha, hb, Nat.xor_mod_two_eq_one]
    omega
  · have hnot : ¬ (a &&& b) % 2 = 1 := by
      simp [ha, hb, Nat.and_mod_two_eq_one]
    have hxor : (a ^^^ b) % 2 = 1 := by
      simp [ha, hb, Nat.xor_mod_two_eq_one]
    omega
  · have hand : (a &&& b) % 2 = 1 := by
      simp [ha, hb, Nat.and_mod_two_eq_one]
    have hxor : ¬ (a ^^^ b) % 2 = 1 := by
      simp [ha, hb, Nat.xor_mod_two_eq_one]
    omega

theorem popcount_xor_and_aux (n : Nat) : ∀ a b, a + b ≤ n →
    popcount a + popcount b = popcount (a ^^^ b) + 2 * popcount (a &&& b) := by
  induction n with
  | zero =>
    intro a b h
    have ha : a = 0 := by omega
    have hb : b = 0 := by omega
    have hxor : (0 ^^^ 0) = 0 := by decide
    have hand : (0 &&& 0) = 0 := by decide
    simp only [ha, hb, hxor, hand, popcount_zero]
  | succ n ih =>
    intro a b h
    by_cases h0 : a + b = 0
    · have ha : a = 0 := by omega
      have hb : b = 0 := by omega
      have hxor : (0 ^^^ 0) = 0 := by decide
      have hand : (0 &&& 0) = 0 := by decide
      simp only [ha, hb, hxor, hand, popcount_zero]
    · have hdiv : a / 2 + b / 2 ≤ n := by omega
      have ih' := ih (a / 2) (b / 2) hdiv
      have hbits := bit_sum a b
      rw [popcount_eq a, popcount_eq b, popcount_eq (a ^^^ b), popcount_eq (a &&& b)]
      rw [Nat.xor_div_two, Nat.and_div_two]
      omega

theorem popcount_xor_and (a b : Nat) :
    popcount a + popcount b = popcount (a ^^^ b) + 2 * popcount (a &&& b) :=
  popcount_xor_and_aux (a + b) a b (Nat.le_refl _)

theorem popcount_or_disjoint_aux (n : Nat) : ∀ x y, x + y ≤ n → x &&& y = 0 →
    popcount (x ||| y) = popcount x + popcount y := by
  induction n with
  | zero =>
    intro x y h _
    have hx : x = 0 := by omega
    have hy : y = 0 := by omega
    have hor : (0 ||| 0) = 0 := by decide
    simp only [hx, hy, hor, popcount_zero]
  | succ n ih =>
    intro x y h hdis
    by_cases h0 : x + y = 0
    · have hx : x = 0 := by omega
      have hy : y = 0 := by omega
      have hor : (0 ||| 0) = 0 := by decide
      simp only [hx, hy, hor, popcount_zero]
    · have hdiv : x / 2 + y / 2 ≤ n := by omega
      have hdis' : x / 2 &&& y / 2 = 0 := by
        have := congrArg (fun n => n / 2) hdis
        simpa [Nat.and_div_two] using this
      have ih' := ih (x / 2) (y / 2) hdiv hdis'
      have hbit : (x ||| y) % 2 = x % 2 + y % 2 := by
        have hx : x % 2 = 0 ∨ x % 2 = 1 := by omega
        have hy : y % 2 = 0 ∨ y % 2 = 1 := by omega
        have hzero : (x &&& y) % 2 = 0 := by simp [hdis]
        rcases hx with hx | hx <;> rcases hy with hy | hy
        · have hor : (x ||| y) % 2 = 0 := by simp [Nat.or_mod_two, hx, hy]
          omega
        · have hor : (x ||| y) % 2 = 1 := by simp [Nat.or_mod_two, hx, hy]
          omega
        · have hor : (x ||| y) % 2 = 1 := by simp [Nat.or_mod_two, hx, hy]
          omega
        · have hand : (x &&& y) % 2 = 1 := by simp [Nat.and_mod_two_eq_one, hx, hy]
          omega
      rw [popcount_eq (x ||| y), popcount_eq x, popcount_eq y, Nat.or_div_two, ih', hbit]
      omega

theorem popcount_or_disjoint (x y : Nat) (h : x &&& y = 0) :
    popcount (x ||| y) = popcount x + popcount y :=
  popcount_or_disjoint_aux (x + y) x y (Nat.le_refl _) h

theorem popcount_le_of_subset_aux (n : Nat) : ∀ x u, x + u ≤ n → x &&& u = x →
    popcount x ≤ popcount u := by
  induction n with
  | zero =>
    intro x u h _
    have hx : x = 0 := by omega
    simp only [hx, popcount_zero]
    omega
  | succ n ih =>
    intro x u h hsub
    by_cases h0 : x + u = 0
    · have hx : x = 0 := by omega
      simp only [hx, popcount_zero]
      omega
    · have hdiv : x / 2 + u / 2 ≤ n := by omega
      have hsub' : x / 2 &&& u / 2 = x / 2 := by
        have := congrArg (fun n => n / 2) hsub
        simpa [Nat.and_div_two] using this
      have ih' := ih (x / 2) (u / 2) hdiv hsub'
      have hbit : x % 2 ≤ u % 2 := by
        have hx : x % 2 = 0 ∨ x % 2 = 1 := by omega
        have hu : u % 2 = 0 ∨ u % 2 = 1 := by omega
        rcases hx with hx | hx <;> rcases hu with hu | hu
        · omega
        · omega
        · have hbad : (x &&& u) % 2 = 0 := by
            have hnot : ¬ (x &&& u) % 2 = 1 := by
              simp [hx, hu, Nat.and_mod_two_eq_one]
            omega
          have hkeep : (x &&& u) % 2 = x % 2 := by rw [hsub]
          omega
        · omega
      rw [popcount_eq x, popcount_eq u]
      omega

theorem popcount_le_of_subset (x u : Nat) (h : x &&& u = x) :
    popcount x ≤ popcount u :=
  popcount_le_of_subset_aux (x + u) x u (Nat.le_refl _) h

theorem or_absorb (a b : Nat) : a ||| (a &&& b) = a := by
  apply Nat.eq_of_testBit_eq
  intro i
  cases ha : a.testBit i <;> cases hb : b.testBit i <;>
    simp [Nat.testBit_or, Nat.testBit_and, ha, hb]

theorem and_or_self (a b : Nat) : a &&& (a ||| b) = a := by
  rw [Nat.and_or_distrib_left, Nat.and_self, or_absorb]

theorem xor_and_disjoint (a b : Nat) : (a ^^^ b) &&& (a &&& b) = 0 := by
  apply Nat.eq_of_testBit_eq
  intro i
  cases ha : a.testBit i <;> cases hb : b.testBit i <;>
    simp [Nat.testBit_and, Nat.testBit_xor, Nat.zero_testBit, ha, hb]

theorem or_xor_and (a b : Nat) : (a ^^^ b) ||| (a &&& b) = a ||| b := by
  apply Nat.eq_of_testBit_eq
  intro i
  cases ha : a.testBit i <;> cases hb : b.testBit i <;>
    simp [Nat.testBit_or, Nat.testBit_xor, Nat.testBit_and, ha, hb]

theorem union_of_one_bit (a b : Nat) (h : popcount (a ^^^ b) = 1) :
    2 * popcount (a ||| b) = popcount a + popcount b + 1 := by
  have hsum := popcount_xor_and a b
  have hsplit := popcount_or_disjoint (a ^^^ b) (a &&& b) (xor_and_disjoint a b)
  rw [or_xor_and] at hsplit
  omega

end CairnProblem.Membership
