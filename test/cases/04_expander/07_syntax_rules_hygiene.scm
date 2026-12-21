(define-syntax with-temp
  (syntax-rules ()
    ((with-temp expr)
     (let ((tmp 100))
       expr))))

(define-syntax add-one
  (syntax-rules ()
    ((add-one x) (+ x 1))))

(define-syntax safe-and
  (syntax-rules ()
    ((safe-and e ...)
     (let ((tmp 42))
       (and e ...)))))

(let ((tmp 9))
  (with-temp tmp))

(let ((+ (lambda (a b) 999)))
  (add-one 4))

(let ((tmp 8))
  (safe-and #t tmp))
