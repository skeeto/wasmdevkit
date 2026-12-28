;; One exception after another without end, each of them thrown twice
(module
  (memory (export "memory") 1)
  (tag $empty)
  (func $spin (local $e exnref) (local $n i32)
    (loop $again
      (block $h (result exnref)
        (try_table (catch_all_ref $h)
          (if (i32.eqz (ref.is_null (local.get $e)))
            (then (throw_ref (local.get $e))))
          (throw $empty))
        (unreachable))
      (local.set $e)
      (local.set $n (i32.xor (local.get $n) (i32.const 1)))
      (if (i32.eqz (local.get $n))
        (then (local.set $e (ref.null exn))))
      (br $again)))
  (func (export "_start") (call $spin)))
