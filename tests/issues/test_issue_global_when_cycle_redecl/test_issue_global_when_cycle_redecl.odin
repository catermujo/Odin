// Ambiguous and contradictory global 'when' cycles whose fallback commit emits
// a follow-up error must close ERROR_BLOCK before committing.
package test_issue_global_when_cycle_redecl

when size_of(int) == 8 { uint :: u32 }
when size_of(int) == 8 { uint :: u32 }
when size_of(uint) == 8 { int :: i32 }

when C == 1 { C :: 1 } else { Dup :: 1; Dup :: 2 }
