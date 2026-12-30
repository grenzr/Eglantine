;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'texfmt)

(defvar *tx-out* (make-array 144 :element-type '(unsigned-byte 32) :initial-element 0))
(defvar *tx-wide* (make-array 16 :element-type '(unsigned-byte 64) :initial-element 0))
(declaim (type (simple-array (unsigned-byte 32) (144)) *tx-out*)
         (type (simple-array (unsigned-byte 64) (16)) *tx-wide*))

(define-host-var *tx-out* "tx_out" :tls t)
(define-host-var *tx-wide* "tx_wide" :tls t)
(dolist (name (append (mapcar #'first *codec-tables*) '(*bc7-blk-ep*)))
  (pushnew name *ctil-tls-globals*))

(define-engine-entry texfmt tx-astc-block "astc_block"
    (w0 w1 w2 w3 bw bh srgb)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3 bw bh srgb))
  (astc-decode-block w0 w1 w2 w3 bw bh srgb *tx-out* 0 bw)
  0)

(define-engine-entry texfmt tx-bc1-block "bc1_block"
    (w0 w1)
  (declare (type (unsigned-byte 32) w0 w1))
  (bc1-decode-block w0 w1 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc2-block "bc2_block"
    (w0 w1 w2 w3)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3))
  (bc2-decode-block w0 w1 w2 w3 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc3-block "bc3_block"
    (w0 w1 w2 w3)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3))
  (bc3-decode-block w0 w1 w2 w3 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc4-unorm-block "bc4_unorm_block"
    (w0 w1)
  (declare (type (unsigned-byte 32) w0 w1))
  (bc4-unorm-decode-block w0 w1 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc5-unorm-block "bc5_unorm_block"
    (w0 w1 w2 w3)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3))
  (bc5-unorm-decode-block w0 w1 w2 w3 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc4-snorm-block "bc4_snorm_block"
    (w0 w1)
  (declare (type (unsigned-byte 32) w0 w1))
  (bc4-snorm-decode-block w0 w1 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc5-snorm-block "bc5_snorm_block"
    (w0 w1 w2 w3)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3))
  (bc5-snorm-decode-block w0 w1 w2 w3 *tx-out* 0 4)
  0)

(define-engine-entry texfmt tx-bc6h-block "bc6h_block"
    (w0 w1 w2 w3 sf)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3 sf))
  (bc6h-decode-block w0 w1 w2 w3 sf *tx-wide* 0 4)
  0)

(define-engine-entry texfmt tx-bc7-block "bc7_block"
    (w0 w1 w2 w3)
  (declare (type (unsigned-byte 32) w0 w1 w2 w3))
  (bc7-decode-block w0 w1 w2 w3 *tx-out* 0 4)
  0)
