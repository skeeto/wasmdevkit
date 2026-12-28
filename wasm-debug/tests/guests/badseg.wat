;; badseg: a module that traps as it is made
(module
  (memory (export "memory") 1)
  (data (i32.const 65535) "too long for it")
  (func (export "_start")))
