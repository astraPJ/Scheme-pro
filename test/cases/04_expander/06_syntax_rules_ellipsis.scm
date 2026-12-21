(define-syntax make-list
  (syntax-rules ()
    ((make-list item ...) (list item ...))))

(define-syntax pair-up
  (syntax-rules ()
    ((pair-up (a b) ...) (list (cons a b) ...))))

(define-syntax rows
  (syntax-rules ()
    ((rows ((x ...) ...)) (list (list x ...) ...))))

(define-syntax head-tail
  (syntax-rules ()
    ((head-tail (x . y)) (quote (x . y)))))

(define-syntax when
  (syntax-rules ()
    ((when test body ...) (if test (begin body ...) #f))))

(make-list)
(make-list 1)
(make-list 1 2 3)
(pair-up (1 2) (3 4))
(rows ((1 2) (3 4 5)))
(head-tail (a . b))
(when #t 1 2 (+ 3 4))
(when #f (/ 1 0))
