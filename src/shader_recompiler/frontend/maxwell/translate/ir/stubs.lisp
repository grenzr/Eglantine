;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :isa.nvsass)

(defir-sm53-stub
  atoms-cas b2r bpt bra brk cctl cctll cctlt cont cs2r
  fchk-r fchk-c fchk-i getcrsptr getlmembase ide idp-r idp-i
  imad32i imadsp-r imadsp-rc imadsp-cr imadsp-i
  jcal jmp ld lepc longjmp pexit plongjmp
  prmt-r prmt-rc prmt-cr prmt-i r2b ret rtt
  setcrsptr setlmembase st stp suatom-cas sync txa
  vabsdiff vabsdiff4 vadd vset vshl vshr)

(defir-sm53-nop cal kil nop pbk pcnt pret ssy)

(defir-sm53 ram (ram)
  (log-warn "(STUBBED) RAM Instruction"))

(defir-sm53 sam (sam)
  (log-warn "(STUBBED) SAM Instruction"))
