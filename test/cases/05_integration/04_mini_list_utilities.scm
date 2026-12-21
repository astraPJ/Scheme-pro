(define (my-map f xs)
  (if (null? xs)
      '()
      (cons (f (car xs)) (my-map f (cdr xs)))))

(define (my-filter pred xs)
  (cond ((null? xs) '())
        ((pred (car xs)) (cons (car xs) (my-filter pred (cdr xs))))
        (else (my-filter pred (cdr xs)))))

(define (my-append xs ys)
  (if (null? xs)
      ys
      (cons (car xs) (my-append (cdr xs) ys))))

(define (my-reverse xs)
  (letrec ((rev (lambda (rest acc)
                  (if (null? rest)
                      acc
                      (rev (cdr rest) (cons (car rest) acc))))))
    (rev xs '())))

(define (list-sum xs)
  (if (null? xs)
      0
      (+ (car xs) (list-sum (cdr xs)))))

(let ((nums '(1 2 3 4 5 6)))
  (let ((doubled (my-map (lambda (n) (* n 2)) nums))
        (big (my-filter (lambda (n) (> n 3)) nums)))
    (list (my-reverse doubled)
          (my-append big '(99))
          (list-sum (my-append doubled big)))))
