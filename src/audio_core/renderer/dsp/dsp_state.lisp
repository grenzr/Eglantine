;;;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;;;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(defparameter *ard-temp* (make-array #x4000 :element-type 's16 :initial-element 0))
(defparameter *ard-buf* (make-array #x1000 :element-type 'single-float :initial-element 0.0))
(defparameter *ax-wave* (make-array #x4000 :element-type 'u8 :initial-element 0))
(defparameter *ax-coefficients* (make-array 16 :element-type 's16 :initial-element 0))
(defparameter *ax-origin* (make-array 1 :element-type 'u64 :initial-element 0))
(defparameter *aw-addr* (make-array 1 :element-type 'u64 :initial-element 0))
(defparameter *aw-size* (make-array 1 :element-type 'u64 :initial-element 0))
(defparameter *av-data* (make-array 1 :element-type 'u64 :initial-element 0))
(defparameter *av-data-size* (make-array 1 :element-type 'u64 :initial-element 0))
(defparameter *ac-fraction* (make-array 1 :element-type 's64 :initial-element 0))
(defparameter *ac-adpcm-header* (make-array 1 :element-type 'u16 :initial-element 0))
(defparameter *ac-yn0* (make-array 1 :element-type 's16 :initial-element 0))
(defparameter *ac-yn1* (make-array 1 :element-type 's16 :initial-element 0))

(declaim (type (simple-array s16 (#x4000)) *ard-temp*)
         (type (simple-array single-float (#x1000)) *ard-buf*)
         (type (simple-array u8 (#x4000)) *ax-wave*)
         (type (simple-array s16 (16)) *ax-coefficients*)
         (type (simple-array u64 (1)) *ax-origin* *aw-addr* *aw-size* *av-data* *av-data-size*)
         (type (simple-array s64 (1)) *ac-fraction*)
         (type (simple-array u16 (1)) *ac-adpcm-header*)
         (type (simple-array s16 (1)) *ac-yn0* *ac-yn1*))

(defun wr8 (address)
  (declare (type u64 address))
  (aref *ax-wave* (logand (wrap 64 (- address (aref *ax-origin* 0))) #x3FFF)))

(defmacro ard-r16 (address)
  `(logand (aref *ax-coefficients* (logand (ash (- ,address 2) -1) 15)) #xFFFF))
