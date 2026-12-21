(define-syntax pair-sum
  (syntax-rules ()
    ((pair-sum a b) (+ a b))))

(define state 5)
(define (bump n)
  (set! state (+ state n))
  state)

(bump 3)
(pair-sum state 2)
(pair-sum 1)
(if #t 1 2 3)
missing-symbol
(car 1)
(/ 1 0)
(bump 4)
(pair-sum state 10)
