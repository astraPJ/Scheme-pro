(define-syntax my-and
  (syntax-rules ()
    ((my-and) #t)
    ((my-and e) e)
    ((my-and e1 e2 ...) (if e1 (my-and e2 ...) #f))))

(my-and)
(my-and 7)
(my-and #t 2 9)
(my-and #t #f (/ 1 0))

(define-syntax too-late
  (syntax-rules ()
    ((too-late x) x)))

(my-and 1 2)
