(and)
(or)
(and 1 2 3)
(and #t '(a b))
(and #t 0 #f)
(and #f (/ 1 0))
(or #f 0 3)
(or #f '(x y) (/ 1 0))
(or #f #f)

(define side 0)
(and #f (set! side 1))
side
(or 1 (set! side 2))
side
(and (begin (set! side (+ side 3)) #t)
     (begin (set! side (+ side 4)) side))
((and #t (lambda (x) (* x 3))) 4)
((or #f (lambda (x) (+ x 2))) 5)
