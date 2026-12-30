;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :core)

(%engine 'pfs)

(define-engine-entry pfs pfs-entry-bytes-entry "entry_bytes" (p)
  (declare (type u32 p))
  (lib::pfs-entry-bytes p))

(define-engine-entry pfs pfs-table-bytes-entry "table_bytes" (p)
  (declare (type u32 p))
  (wrap 32 (lib::pfs-table-bytes p)))

(define-engine-entry pfs pfs-count-entry "count" (p)
  (declare (type u32 p))
  (lib::pfs-count p))

(define-engine-entry pfs pfs-file-offset-entry "file_offset" (p i)
  (declare (type u32 p i))
  (wrap 64 (lib::pfs-file-offset p i)))

(define-engine-entry pfs pfs-file-size-entry "file_size" (p i)
  (declare (type u32 p i))
  (lib::pfs-file-size p i))

(define-engine-entry pfs pfs-file-name-entry "file_name" (p i)
  (declare (type u32 p i))
  (wrap 32 (lib::pfs-file-name p i)))

(define-engine-entry pfs pfs-name-length-entry "name_length" (p i)
  (declare (type u32 p i))
  (wrap 32 (lib::pfs-name-length p i)))
