;; Pads as clang doesn't write them itself: with an if, which wasm-opt makes,
;; with a block whose type is the first of all, with C++'s personality function
;; inline, and one that nobody can foretell
(module
  (type $caught (func (result i32 exnref)))
  (type $tidies (func (param i32)))
  (memory (export "memory") 1)
  (memory $other 1)
  (tag $one (export "one") (param i32))
  (tag $nine (export "nine") (param i32 i32 i32 i32 i32 i32 i32 i32 i32))
  (table 1 funcref)
  (elem (i32.const 0) $tidy)
  (func $thrower (param $k i32)
    (if (i32.eq (local.get $k) (i32.const 1))
      (then (throw $one (i32.const 65532))))  ;; as if an address, at memory's end
    (if (i32.eq (local.get $k) (i32.const 2))
      (then (throw $one (i32.const 4))))
    (if (i32.eq (local.get $k) (i32.const 3))
      (then (throw $one (i32.const 1280))))   ;; C++'s "throw 7;", below
    (throw $nine (i32.const 1) (i32.const 2) (i32.const 3) (i32.const 4) (i32.const 5)
                 (i32.const 6) (i32.const 7) (i32.const 8) (i32.const 9)))
  (func $arms (param $k i32)                  ;; it passes it on, in its else
    (local $e exnref)
    (block $h (type $caught)
      (try_table (catch_ref $one $h) (call $thrower (local.get $k)))
      (return))
    (local.set $e)
    (if (i32.eq (i32.const 5))
      (then (i32.store (i32.const 0) (i32.const 1)))
      (else (throw_ref (local.get $e)))))
  (func $tidy (param i32))
  (func $through (param $k i32)               ;; the reference stays on the stack
    (block $h (result exnref)
      (try_table (catch_all_ref $h) (call $arms (local.get $k)))
      (return))
    (call_indirect (type $tidies) (i32.const 5) (i32.const 0))
    (drop (v128.load8_lane 3 (i32.const 0) (v128.const i32x4 0 0 0 0)))
    (drop (i32.load $other offset=65 (i32.const 0)))
    (throw_ref))
  (func $swallow (param $k i32)
    (block $h
      (try_table (catch_all $h) (call $through (local.get $k)))))
  ;; An int as C++ throws it, a pad's table of its one clause, catch (int), and
  ;; the three words between a pad and the personality function: the pad's
  ;; index, its table, and the selector
  (data (i32.const 1024) "i\00")
  (data (i32.const 1040) "N10__cxxabiv123__fundamental_type_infoE\00")
  (data (i32.const 1092) "\10\04\00\00")    ;; its type_info's name
  (data (i32.const 1104) "\40\04\00\00")    ;; before its vtable, its type_info
  (data (i32.const 1112) "\54\04\00\00\00\04\00\00")  ;; int's: vtable, name
  (data (i32.const 1120) "\ff\00\0d\01\02\00\01\01\00\00\00\00\58\04\00\00")
  (data (i32.const 1232) "\58\04\00\00")    ;; the exception's type
  (data (i32.const 1280) "\00++CGNLC")       ;; it's C++'s
  (data (i32.const 1312) "\07\00\00\00")    ;; and what was thrown
  (func $__cxa_begin_catch (param $ue i32) (result i32)  ;; the name has its test see it land
    (i32.add (local.get $ue) (i32.const 32)))
  (func $inline
    (local $e exnref) (local $ue i32) (local $at i32)
    (block $h (type $caught)
      (try_table (catch_ref $one $h) (call $thrower (i32.const 3)))
      (return))
    (local.set $e)
    (local.set $ue)
    (i32.store (i32.const 1348) (i32.const 1120))
    (i32.store (i32.const 1344) (i32.const 0))
    (i32.store (i32.const 1352) (i32.const 0))  ;; from here on it's the function,
    (loop $scan                                 ;; which comes to the type third
      (local.set $at (i32.add (local.get $at) (i32.const 4)))
      (br_if $scan (i32.ne (i32.load offset=1120 (local.get $at)) (i32.const 1112))))
    (if (i32.ne (i32.load offset=1120 (local.get $at)) (i32.const 1112))
      (then (unreachable)))                     ;; as after one round it would be
    (i32.store (i32.const 1352) (i32.const 1))
    (if (i32.ne (i32.load (i32.const 1352)) (i32.const 1))
      (then (throw_ref (local.get $e))))
    (drop (call $__cxa_begin_catch (local.get $ue))))
  (func $coin (result i32) (i32.load (i32.const 0)))
  (func $maybe (param $k i32)                 ;; whether it does, a call says
    (local $e exnref)
    (block $h (type $caught)
      (try_table (catch_ref $one $h) (call $thrower (local.get $k)))
      (return))
    (local.set $e)
    (drop)
    (if (call $coin) (then (throw_ref (local.get $e)))))
  (func (export "_start")
    (call $swallow (i32.const 1))
    (call $swallow (i32.const 0))
    (call $inline)
    (call $maybe (i32.const 1))
    (call $maybe (i32.const 1))
    (i32.store (i32.const 0) (i32.const 1))   ;; now it doesn't, and nothing else does
    (call $maybe (i32.const 2))))
