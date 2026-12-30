;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'aes)

(declaim (type (simple-array (unsigned-byte 8) (20)) *aes-engine-cmac-key* *aes-engine-cmac-tag*))
(defparameter *aes-engine-cmac-key* (make-array 20 :element-type '(unsigned-byte 8) :initial-element 0))
(defparameter *aes-engine-cmac-tag* (make-array 20 :element-type '(unsigned-byte 8) :initial-element 0))

(defun aes-engine-wipe ()
  (dotimes (i 32) (setf (aref lib::*aes-key* i) 0))
  (dotimes (i 240) (setf (aref lib::*aes-rk* i) 0 (aref lib::*aes-drk* i) 0))
  (dotimes (i 60) (setf (aref lib::*aes-rk32* i) 0))
  (dotimes (i 16) (setf (aref lib::*aes-state* i) 0))
  (setq lib::*aes-key-bits* 0 lib::*aes-drk-valid* 0)
  nil)

(define-engine-entry aes aes-engine-schedule "schedule" (words)
  (declare (type u32 words))
  (dotimes (i (* 4 words)) (setf (aref lib::*aes-key* i) (mem-read 8 i)))
  (lib::aes-expand-key words)
  (lib::aes-ensure-drk)
  (dotimes (i 240)
    (mem-write 8 (+ 32 i) (aref lib::*aes-rk* i))
    (mem-write 8 (+ 272 i) (aref lib::*aes-drk* i)))
  (aes-engine-wipe)
  0)

(define-engine-entry aes aes-engine-cmac "cmac" (ea n)
  (declare (type u32 ea n))
  (dotimes (i 16) (setf (aref *aes-engine-cmac-key* i) (mem-read 8 i)))
  (lib::aes-cmac *aes-engine-cmac-key* ea n *aes-engine-cmac-tag*)
  (dotimes (i 16)
    (mem-write 8 (+ 32 i) (aref *aes-engine-cmac-tag* i))
    (setf (aref *aes-engine-cmac-key* i) 0 (aref lib::*cmac-k* i) 0 (aref lib::*cmac-x* i) 0))
  (aes-engine-wipe)
  0)
