(let ((x 5)) (+ x 1))
(let ((x 2) (y 3))
  (set! x (+ x 1))
  (+ x y))
(define gx 10)
(let ((gx 2) (gy (+ gx 3)))
  (+ gx gy))
gx
(let ((x 10))
  (let ((x 1) (y x))
    y))
(let ((x 1) (x 2)) x)
(let ((x 1)))
'ok
