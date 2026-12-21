(define make-counter
  (lambda (n)
    (lambda ()
      (set! n (+ n 1))
      n)))
(define c1 (make-counter 0))
(define c2 (make-counter 10))
(c1)
(c2)
(c1)
(c2)

(define make-pair-ops
  (lambda (n)
    (cons (lambda (d) (set! n (+ n d)) n)
          (lambda () n))))
(define ops (make-pair-ops 5))
((car ops) 3)
((cdr ops))

(define outer 7)
((lambda (outer)
   (set! outer 99)
   outer)
 1)
outer
((lambda (x) ((lambda (y) (+ x y)) 4)) 3)
