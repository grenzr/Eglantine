;;;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;;;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'nvdec)

(defparameter *nvdec-pic* (make-array #x300 :element-type 'u8 :initial-element 0))

(define-host-var *nvdec-pic* "pic" :tls t)
(define-host-var *nvdec-hdr-buf* "header" :tls t)

(dolist (name '(*nvdec-pic* *nvdec-hdr-buf* *nvdec-rbsp* *nvdec-zig4* *nvdec-zig8*))
  (pushnew name *ctil-tls-globals*))

(defun wr8 (address)
  (declare (type u64 address))
  (aref *nvdec-pic* address))

(defun wr32 (address)
  (declare (type u64 address))
  (logior (wr8 address) (ash (wr8 (+ address 1)) 8) (ash (wr8 (+ address 2)) 16) (ash (wr8 (+ address 3)) 24)))

(defun nvdec-h264-entry ()
  (nvdec-h264-compose-ps 0))

(define-engine-entry nvdec h264 "h264_parameter_sets" ()
    (declare (ignorable))
  (nvdec-h264-entry))

(define-engine-entry nvdec vp8 "vp8_header" (key version first-part width height)
    (declare (type u32 key version first-part width height))
  (nvdec-vp8-header (/= key 0) version first-part width height *nvdec-hdr-buf*))
