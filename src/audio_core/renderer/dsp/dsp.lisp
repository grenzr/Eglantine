;;;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;;;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'audio)

(define-host-var *ard-temp* "samples" :tls t)
(define-host-var *ard-buf* "output" :tls t)
(define-host-var *ax-wave* "wave" :tls t)
(define-host-var *ax-coefficients* "coefficients" :tls t)
(define-host-var *aw-size* "wave_size" :tls t)
(define-host-var *ac-fraction* "fraction" :tls t)
(define-host-var *ac-adpcm-header* "adpcm_header" :tls t)
(define-host-var *ac-yn0* "adpcm_yn0" :tls t)
(define-host-var *ac-yn1* "adpcm_yn1" :tls t)

(dolist (name '(*ard-temp* *ard-buf* *ax-wave* *ax-coefficients* *ax-origin* *aw-addr* *aw-size* *av-data*
                *av-data-size* *ac-fraction* *ac-adpcm-header* *ac-yn0* *ac-yn1*))
  (pushnew name *ctil-tls-globals*))

(define-engine-entry audio ax-resample "resample" (ratio samples quality)
    (declare (type (signed-byte 64) ratio)
             (type (unsigned-byte 32) samples quality))
  (ard-resample 0 ratio 0 samples quality)
  0)

(define-engine-entry audio ax-adpcm "adpcm" (start end offset want)
    (declare (type (signed-byte 32) start end)
             (type (unsigned-byte 32) offset want))
  (setf (aref *aw-addr* 0) 1
        (aref *av-data* 0) 2
        (aref *av-data-size* 0) 32
        (aref *ax-origin* 0) (+ 1 (* 8 (floor (wrap 32 (+ start offset)) 14))))
  (ard-adpcm 0 0 0 start end offset want 0))
