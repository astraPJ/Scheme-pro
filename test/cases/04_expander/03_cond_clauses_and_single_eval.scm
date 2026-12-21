(cond)
(cond (#f 1))
(cond ((= 1 2) 10) ((= 2 2) 20) (else 30))
(cond (#f 1) (else 4 5))
(cond (else 7))

(define hits 0)
(cond ((begin (set! hits (+ hits 1)) 99)))
hits

(define arrow-hits 0)
(cond ((begin (set! arrow-hits (+ arrow-hits 1)) 5)
       => (lambda (v) (* v 3)))
      (else 0))
arrow-hits

(cond (#f => (lambda (v) (/ 1 0)))
      (else 42))

(cond 1)
(cond (else 1) (#t 2))
(cond (else))
(cond (#t =>))
'ok
