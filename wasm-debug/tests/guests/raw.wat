;; Frames for Swashm's own steps to end in, or not (joint_test's raw). The
;; test marks statements in the functions named for them, and none in the
;; others, as a library's have none.
(module
  (import "env" "wait" (func $wait))
  (func $leaf  nop nop)                         ;; marked
  (func $other nop nop)                         ;; marked
  (func $lib   nop call $leaf nop call $other nop)
  (func $held  call $wait nop call $other nop)
  (func $top   (export "top")  nop call $lib nop nop)   ;; marked
  (func $top2  (export "top2") nop call $held nop nop)) ;; marked
