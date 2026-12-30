;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'codecs)

(dolist (name '(lib::*decomp-hw-state* lib::*decomp-hw-epoch* lib::*decomp-hw-caps*
                lib::*decomp-hw-caps-probed* lib::*decomp-lz4-hw-entry* lib::*decomp-inf-hw-entry*
                lib::*decomp-xxh64-hw-entry* lib::*decomp-zst-huf4x-hw-entry*
                lib::*decomp-zst-seq-hw-entry*))
  (pushnew name *ctil-tls-globals*))

(define-engine-entry codecs zbic-decompress "zbic" (src n dst max)
  (declare (type u32 src n dst max))
  (lib::zbic-frame src n dst max))

(define-engine-entry codecs lz4-decompress "lz4" (src n dst max)
  (declare (type u32 src n dst max))
  (lib::lz4-decode-flat src n dst max))

(define-engine-entry codecs zstd-decompress "unzstd" (src n dst max)
  (declare (type u32 src n dst max))
  (lib::zstd-frame src n dst max))
