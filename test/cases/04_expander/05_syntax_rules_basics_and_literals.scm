(define-syntax identity
  (syntax-rules ()
    ((identity x) x)))

(define-syntax swap-or-keep
  (syntax-rules (keep)
    ((swap-or-keep keep a b) (list a b))
    ((swap-or-keep _ a b) (list b a))))

(define-syntax only-one
  (syntax-rules ()
    ((only-one x) x)))

(identity (+ 20 22))
(swap-or-keep keep 1 2)
(swap-or-keep other 1 2)
(only-one 9)
(only-one 1 2)
'ok
