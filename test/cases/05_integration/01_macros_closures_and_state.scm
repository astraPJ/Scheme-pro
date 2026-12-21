(define-syntax at-zero
  (syntax-rules ()
    ((at-zero n base step)
     (if (= n 0) base step))))

(define make-stepper
  (lambda (init)
    (let ((val init))
      (lambda (cmd)
        (cond ((eq? cmd 'inc) (begin (set! val (+ val 1)) val))
              ((eq? cmd 'dec) (begin (set! val (- val 1)) val))
              (else val))))))

(define stepper (make-stepper 10))
(stepper 'inc)
(stepper 'inc)
(stepper 'dec)
(stepper 'get)

(letrec ((count-down
          (lambda (n acc)
            (at-zero n acc (count-down (- n 1) (+ acc n))))))
  (and (> (stepper 'get) 0)
       (or #f (count-down 5 0))))
