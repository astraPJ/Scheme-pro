(define base 10)
base
(set! base (+ base 5))
base
(define (step x) (set! base (+ base x)) (* base 2))
(step 3)
base
(define (fact n)
  (if (= n 0)
      1
      (* n (fact (- n 1)))))
(fact 6)
(define (fib n)
  (if (<= n 1)
      n
      (+ (fib (- n 1)) (fib (- n 2)))))
(fib 7)
