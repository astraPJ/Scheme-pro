(define balance 10)
(define make-acc
  (lambda (n)
    (lambda (d)
      (set! n (+ n d))
      n)))
(define acc (make-acc 5))
(acc 2)
(/ 1 0)
(set! balance (+ balance 3))
balance
(car 1)
(acc 4)
(if #t 1 2 3)
unbound-name
((lambda (x) x) 1 2)
(acc 1)
balance
