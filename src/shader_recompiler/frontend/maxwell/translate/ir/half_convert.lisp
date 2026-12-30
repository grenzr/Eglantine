;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :isa.nvsass)

(ir-include
  "<algorithm>"
  "<limits>"
  "shader_recompiler/frontend/maxwell/translate/impl/common_encoding.h"
  "shader_recompiler/frontend/maxwell/translate/impl/common_funcs.h"
  "shader_recompiler/frontend/maxwell/translate/impl/half_floating_point_helper.h")

(defir-helper UnpackHalfImm ((insn u64))
  :ret u32
  (let (((low u64) (bits 20 9))
        ((neg-low u64) (bits 29 1))
        ((high u64) (bits 30 9))
        ((neg-high u64) (bits 56 1)))
    (bor (u32 (shl low 6))
         (u32 (shl (if (nz? neg-low) 1 0) 15))
         (u32 (shl high 22))
         (u32 (shl (if (nz? neg-high) 1 0) 31)))))

(defir-sm53 hadd2 (hadd2-r hadd2-c hadd2-i hadd2-32i)
  :forms ((hadd2-r   :src-b (reg20)
                     :merge (bits 49 2) :ftz (bits 39 1) :sat (bits 32 1)
                     :abs-a (bits 44 1) :neg-a (bits 43 1) :swizzle-a (bits 47 2)
                     :abs-b (bits 30 1) :neg-b (bits 31 1) :swizzle-b (bits 28 2))
          (hadd2-c   :src-b (cbuf)
                     :merge (bits 49 2) :ftz (bits 39 1) :sat (bits 52 1)
                     :abs-a (bits 44 1) :neg-a (bits 43 1) :swizzle-a (bits 47 2)
                     :abs-b (bits 54 1) :neg-b (bits 56 1) :swizzle-b 1ULL)
          (hadd2-i   :src-b (ir-imm32 (UnpackHalfImm insn))
                     :merge (bits 49 2) :ftz (bits 39 1) :sat (bits 52 1)
                     :abs-a (bits 44 1) :neg-a (bits 43 1) :swizzle-a (bits 47 2)
                     :abs-b 0ULL :neg-b 0ULL :swizzle-b 0ULL)
          (hadd2-32i :src-b (ir-imm32 (u32 imm32))
                     :merge 0ULL :ftz (bits 55 1) :sat (bits 52 1)
                     :abs-a 0ULL :neg-a (bits 56 1) :swizzle-a (bits 53 2)
                     :abs-b 0ULL :neg-b 0ULL :swizzle-b 0ULL))
  (unpack (lhs-a rhs-a) (call Extract ir (read-x ra) (cast Swizzle swizzle-a))
    (unpack (lhs-b rhs-b) (call Extract ir src-b (cast Swizzle swizzle-b))
      (let (((promotion bool) (/= (mcall lhs-a Type) (mcall lhs-b Type))))
        (when promotion
          (when (= (mcall lhs-a Type) IR::Type::F16)
            (set! lhs-a (ir-fp-convert 32 lhs-a))
            (set! rhs-a (ir-fp-convert 32 rhs-a)))
          (when (= (mcall lhs-b Type) IR::Type::F16)
            (set! lhs-b (ir-fp-convert 32 lhs-b))
            (set! rhs-b (ir-fp-convert 32 rhs-b))))
        (set! lhs-a (ir-fp-abs-neg lhs-a (nz? abs-a) (nz? neg-a)))
        (set! rhs-a (ir-fp-abs-neg rhs-a (nz? abs-a) (nz? neg-a)))
        (set! lhs-b (ir-fp-abs-neg lhs-b (nz? abs-b) (nz? neg-b)))
        (set! rhs-b (ir-fp-abs-neg rhs-b (nz? abs-b) (nz? neg-b)))
        (let (((control ir-fp-control)
               (fp-control :no-contraction true
                           :rounding IR::FpRounding::DontCare
                           :fmz (if (nz? ftz) IR::FmzMode::FTZ IR::FmzMode::None))))
          (var ((lhs ir-f16f32f64 (ir-fp-add lhs-a lhs-b control))
                (rhs ir-f16f32f64 (ir-fp-add rhs-a rhs-b control)))
            (when (nz? sat)
              (set! lhs (ir-fp-saturate lhs))
              (set! rhs (ir-fp-saturate rhs)))
            (when promotion
              (set! lhs (ir-fp-convert 16 lhs))
              (set! rhs (ir-fp-convert 16 rhs)))
            (write-x rd (call MergeResult v (as-reg rd) (as-f16 lhs) (as-f16 rhs) (cast Merge merge)))))))))

(defir-sm53 hmul2 (hmul2-r hmul2-c hmul2-i hmul2-32i)
  :forms ((hmul2-r   :src-b (reg20)
                     :merge (bits 49 2) :sat (bits 32 1)
                     :abs-a (bits 44 1) :neg-a 0ULL :swizzle-a (bits 47 2)
                     :abs-b (bits 30 1) :neg-b (bits 31 1) :swizzle-b (bits 28 2)
                     :precision (bits 39 2))
          (hmul2-c   :src-b (cbuf)
                     :merge (bits 49 2) :sat (bits 52 1)
                     :abs-a (bits 44 1) :neg-a (bits 43 1) :swizzle-a (bits 47 2)
                     :abs-b (bits 54 1) :neg-b 0ULL :swizzle-b 1ULL
                     :precision (bits 39 2))
          (hmul2-i   :src-b (ir-imm32 (UnpackHalfImm insn))
                     :merge (bits 49 2) :sat (bits 52 1)
                     :abs-a (bits 44 1) :neg-a (bits 43 1) :swizzle-a (bits 47 2)
                     :abs-b 0ULL :neg-b 0ULL :swizzle-b 0ULL
                     :precision (bits 39 2))
          (hmul2-32i :src-b (ir-imm32 (u32 imm32))
                     :merge 0ULL :sat (bits 52 1)
                     :abs-a 0ULL :neg-a 0ULL :swizzle-a (bits 53 2)
                     :abs-b 0ULL :neg-b 0ULL :swizzle-b 0ULL
                     :precision (bits 55 2)))
  (unpack (lhs-a rhs-a) (call Extract ir (read-x ra) (cast Swizzle swizzle-a))
    (unpack (lhs-b rhs-b) (call Extract ir src-b (cast Swizzle swizzle-b))
      (let (((promotion bool) (/= (mcall lhs-a Type) (mcall lhs-b Type)))
            ((prec HalfPrecision) (cast HalfPrecision precision)))
        (when promotion
          (when (= (mcall lhs-a Type) IR::Type::F16)
            (set! lhs-a (ir-fp-convert 32 lhs-a))
            (set! rhs-a (ir-fp-convert 32 rhs-a)))
          (when (= (mcall lhs-b Type) IR::Type::F16)
            (set! lhs-b (ir-fp-convert 32 lhs-b))
            (set! rhs-b (ir-fp-convert 32 rhs-b))))
        (set! lhs-a (ir-fp-abs-neg lhs-a (nz? abs-a) (nz? neg-a)))
        (set! rhs-a (ir-fp-abs-neg rhs-a (nz? abs-a) (nz? neg-a)))
        (set! lhs-b (ir-fp-abs-neg lhs-b (nz? abs-b) (nz? neg-b)))
        (set! rhs-b (ir-fp-abs-neg rhs-b (nz? abs-b) (nz? neg-b)))
        (let (((control ir-fp-control)
               (fp-control :no-contraction true
                           :rounding IR::FpRounding::DontCare
                           :fmz (call HalfPrecision2FmzMode prec))))
          (var ((lhs ir-f16f32f64 (ir-fp-mul lhs-a lhs-b control))
                (rhs ir-f16f32f64 (ir-fp-mul rhs-a rhs-b control)))
            (when (and (= prec HalfPrecision::FMZ) (zero? sat))
              (let* (((zero ir-f32) (ir-imm32 0.0f))
                     ((lhs-za ir-u1) (ir-fp-equal lhs-a zero))
                     ((lhs-zb ir-u1) (ir-fp-equal lhs-b zero))
                     ((lhs-any ir-u1) (ir-logical-or lhs-za lhs-zb)))
                (set! lhs (as-f16f32f64 (ir-select lhs-any zero lhs)))
                (let* (((rhs-za ir-u1) (ir-fp-equal rhs-a zero))
                       ((rhs-zb ir-u1) (ir-fp-equal rhs-b zero))
                       ((rhs-any ir-u1) (ir-logical-or rhs-za rhs-zb)))
                  (set! rhs (as-f16f32f64 (ir-select rhs-any zero rhs))))))
            (when (nz? sat)
              (set! lhs (ir-fp-saturate lhs))
              (set! rhs (ir-fp-saturate rhs)))
            (when promotion
              (set! lhs (ir-fp-convert 16 lhs))
              (set! rhs (ir-fp-convert 16 rhs)))
            (write-x rd (call MergeResult v (as-reg rd) (as-f16 lhs) (as-f16 rhs) (cast Merge merge)))))))))

(defir-sm53 hfma2 (hfma2-r hfma2-rc hfma2-cr hfma2-i hfma2-32i)
  :forms ((hfma2-r   :src-b (reg20) :src-c (reg39)
                     :merge (bits 49 2) :swizzle-a (bits 47 2)
                     :neg-b (bits 31 1) :neg-c (bits 30 1)
                     :swizzle-b (bits 28 2) :swizzle-c (bits 35 2)
                     :sat (bits 32 1) :precision (bits 37 2))
          (hfma2-rc  :src-b (reg39) :src-c (cbuf)
                     :merge (bits 49 2) :swizzle-a (bits 47 2)
                     :neg-b (bits 56 1) :neg-c (bits 51 1)
                     :swizzle-b (bits 53 2) :swizzle-c 1ULL
                     :sat (bits 52 1) :precision (bits 57 2))
          (hfma2-cr  :src-b (cbuf) :src-c (reg39)
                     :merge (bits 49 2) :swizzle-a (bits 47 2)
                     :neg-b (bits 56 1) :neg-c (bits 51 1)
                     :swizzle-b 1ULL :swizzle-c (bits 53 2)
                     :sat (bits 52 1) :precision (bits 57 2))
          (hfma2-i   :src-b (ir-imm32 (UnpackHalfImm insn)) :src-c (reg39)
                     :merge (bits 49 2) :swizzle-a (bits 47 2)
                     :neg-b 0ULL :neg-c (bits 51 1)
                     :swizzle-b 0ULL :swizzle-c (bits 53 2)
                     :sat (bits 52 1) :precision (bits 57 2))
          (hfma2-32i :src-b (ir-imm32 (u32 imm32)) :src-c (read-x rd)
                     :merge 0ULL :swizzle-a (bits 53 2)
                     :neg-b 0ULL :neg-c (bits 52 1)
                     :swizzle-b 0ULL :swizzle-c 0ULL
                     :sat 0ULL :precision (bits 55 2)))
  (unpack (lhs-a rhs-a) (call Extract ir (read-x ra) (cast Swizzle swizzle-a))
    (unpack (lhs-b rhs-b) (call Extract ir src-b (cast Swizzle swizzle-b))
      (unpack (lhs-c rhs-c) (call Extract ir src-c (cast Swizzle swizzle-c))
        (let (((promotion bool) (or (/= (mcall lhs-a Type) (mcall lhs-b Type))
                                    (/= (mcall lhs-a Type) (mcall lhs-c Type))))
              ((prec HalfPrecision) (cast HalfPrecision precision)))
          (when promotion
            (when (= (mcall lhs-a Type) IR::Type::F16)
              (set! lhs-a (ir-fp-convert 32 lhs-a))
              (set! rhs-a (ir-fp-convert 32 rhs-a)))
            (when (= (mcall lhs-b Type) IR::Type::F16)
              (set! lhs-b (ir-fp-convert 32 lhs-b))
              (set! rhs-b (ir-fp-convert 32 rhs-b)))
            (when (= (mcall lhs-c Type) IR::Type::F16)
              (set! lhs-c (ir-fp-convert 32 lhs-c))
              (set! rhs-c (ir-fp-convert 32 rhs-c))))
          (set! lhs-b (ir-fp-abs-neg lhs-b false (nz? neg-b)))
          (set! rhs-b (ir-fp-abs-neg rhs-b false (nz? neg-b)))
          (set! lhs-c (ir-fp-abs-neg lhs-c false (nz? neg-c)))
          (set! rhs-c (ir-fp-abs-neg rhs-c false (nz? neg-c)))
          (let (((control ir-fp-control)
                 (fp-control :no-contraction true
                             :rounding IR::FpRounding::DontCare
                             :fmz (call HalfPrecision2FmzMode prec))))
            (var ((lhs ir-f16f32f64 (ir-fp-fma lhs-a lhs-b lhs-c control))
                  (rhs ir-f16f32f64 (ir-fp-fma rhs-a rhs-b rhs-c control)))
              (when (and (= prec HalfPrecision::FMZ) (zero? sat))
                (let* (((zero ir-f32) (ir-imm32 0.0f))
                       ((lhs-za ir-u1) (ir-fp-equal lhs-a zero))
                       ((lhs-zb ir-u1) (ir-fp-equal lhs-b zero))
                       ((lhs-any ir-u1) (ir-logical-or lhs-za lhs-zb)))
                  (set! lhs (as-f16f32f64 (ir-select lhs-any lhs-c lhs)))
                  (let* (((rhs-za ir-u1) (ir-fp-equal rhs-a zero))
                         ((rhs-zb ir-u1) (ir-fp-equal rhs-b zero))
                         ((rhs-any ir-u1) (ir-logical-or rhs-za rhs-zb)))
                    (set! rhs (as-f16f32f64 (ir-select rhs-any rhs-c rhs))))))
              (when (nz? sat)
                (set! lhs (ir-fp-saturate lhs))
                (set! rhs (ir-fp-saturate rhs)))
              (when promotion
                (set! lhs (ir-fp-convert 16 lhs))
                (set! rhs (ir-fp-convert 16 rhs)))
              (write-x rd (call MergeResult v (as-reg rd) (as-f16 lhs) (as-f16 rhs) (cast Merge merge))))))))))

(defir-sm53 hset2 (hset2-r hset2-c hset2-i)
  :forms ((hset2-r :src-b (reg20) :bf (bits 49 1) :ftz (bits 50 1)
                   :neg-b (bits 31 1) :abs-b (bits 30 1) :cmp (bits 35 4) :swizzle-b (bits 28 2))
          (hset2-c :src-b (cbuf) :bf (bits 53 1) :ftz (bits 54 1)
                   :neg-b (bits 56 1) :abs-b 0ULL :cmp (bits 49 4) :swizzle-b 1ULL)
          (hset2-i :src-b (ir-imm32 (UnpackHalfImm insn)) :bf (bits 53 1) :ftz (bits 54 1)
                   :neg-b 0ULL :abs-b 0ULL :cmp (bits 49 4) :swizzle-b 0ULL))
  :fields ((pred-s 39 3) (pred-s-not 42 1) (neg-a 43 1) (abs-a 44 1) (bop 45 2) (swizzle-a 47 2))
  (unpack (lhs-a rhs-a) (call Extract ir (read-x ra) (cast Swizzle swizzle-a))
    (unpack (lhs-b rhs-b) (call Extract ir src-b (cast Swizzle swizzle-b))
      (when (/= (mcall lhs-a Type) (mcall lhs-b Type))
        (when (= (mcall lhs-a Type) IR::Type::F16)
          (set! lhs-a (ir-fp-convert 32 lhs-a))
          (set! rhs-a (ir-fp-convert 32 rhs-a)))
        (when (= (mcall lhs-b Type) IR::Type::F16)
          (set! lhs-b (ir-fp-convert 32 lhs-b))
          (set! rhs-b (ir-fp-convert 32 rhs-b))))
      (set! lhs-a (ir-fp-abs-neg lhs-a (nz? abs-a) (nz? neg-a)))
      (set! rhs-a (ir-fp-abs-neg rhs-a (nz? abs-a) (nz? neg-a)))
      (set! lhs-b (ir-fp-abs-neg lhs-b (nz? abs-b) (nz? neg-b)))
      (set! rhs-b (ir-fp-abs-neg rhs-b (nz? abs-b) (nz? neg-b)))
      (let (((control ir-fp-control)
             (fp-control :no-contraction false
                         :rounding IR::FpRounding::DontCare
                         :fmz (if (nz? ftz) IR::FmzMode::FTZ IR::FmzMode::None))))
        (var ((p ir-u1 (ir-get-pred (as-pred pred-s))))
          (when (nz? pred-s-not)
            (set! p (ir-logical-not p)))
          (let* (((cmp-op FPCompareOp) (cast FPCompareOp cmp))
                 ((bop-op BooleanOp) (cast BooleanOp bop))
                 ((cmp-lhs ir-u1) (call FloatingPointCompare ir lhs-a lhs-b cmp-op control))
                 ((cmp-rhs ir-u1) (call FloatingPointCompare ir rhs-a rhs-b cmp-op control))
                 ((bop-lhs ir-u1) (call PredicateCombine ir cmp-lhs p bop-op))
                 ((bop-rhs ir-u1) (call PredicateCombine ir cmp-rhs p bop-op))
                 ((true-val u32) (if (nz? bf) #x3c00U #xffffU))
                 ((true-lhs ir-u32) (ir-imm32 true-val))
                 ((true-rhs ir-u32) (ir-imm32 (shl true-val 16U)))
                 ((fail-res ir-u32) (ir-imm32 0))
                 ((res-lhs ir-u32) (as-u32 (ir-select bop-lhs true-lhs fail-res)))
                 ((res-rhs ir-u32) (as-u32 (ir-select bop-rhs true-rhs fail-res))))
            (write-x rd (as-u32 (ir-bitwise-or res-lhs res-rhs)))))))))

(defir-sm53 hsetp2 (hsetp2-r hsetp2-c hsetp2-i)
  :forms ((hsetp2-r :src-b (reg20) :neg-b (bits 31 1) :abs-b (bits 30 1)
                    :swizzle-b (bits 28 2) :cmp (bits 35 4) :h-and (bits 49 1))
          (hsetp2-c :src-b (cbuf) :neg-b (bits 56 1) :abs-b (bits 54 1)
                    :swizzle-b 1ULL :cmp (bits 49 4) :h-and (bits 53 1))
          (hsetp2-i :src-b (ir-imm32 (UnpackHalfImm insn)) :neg-b 0ULL :abs-b 0ULL
                    :swizzle-b 0ULL :cmp (bits 49 4) :h-and (bits 53 1)))
  :fields ((dest-pred-b 0 3) (dest-pred-a 3 3) (ftz 6 1) (pred-s 39 3)
           (pred-s-not 42 1) (neg-a 43 1) (abs-a 44 1) (bop 45 2) (swizzle-a 47 2))
  (unpack (lhs-a rhs-a) (call Extract ir (read-x ra) (cast Swizzle swizzle-a))
    (unpack (lhs-b rhs-b) (call Extract ir src-b (cast Swizzle swizzle-b))
      (when (/= (mcall lhs-a Type) (mcall lhs-b Type))
        (when (= (mcall lhs-a Type) IR::Type::F16)
          (set! lhs-a (ir-fp-convert 32 lhs-a))
          (set! rhs-a (ir-fp-convert 32 rhs-a)))
        (when (= (mcall lhs-b Type) IR::Type::F16)
          (set! lhs-b (ir-fp-convert 32 lhs-b))
          (set! rhs-b (ir-fp-convert 32 rhs-b))))
      (set! lhs-a (ir-fp-abs-neg lhs-a (nz? abs-a) (nz? neg-a)))
      (set! rhs-a (ir-fp-abs-neg rhs-a (nz? abs-a) (nz? neg-a)))
      (set! lhs-b (ir-fp-abs-neg lhs-b (nz? abs-b) (nz? neg-b)))
      (set! rhs-b (ir-fp-abs-neg rhs-b (nz? abs-b) (nz? neg-b)))
      (let (((control ir-fp-control)
             (fp-control :no-contraction false
                         :rounding IR::FpRounding::DontCare
                         :fmz (if (nz? ftz) IR::FmzMode::FTZ IR::FmzMode::None))))
        (var ((p ir-u1 (ir-get-pred (as-pred pred-s))))
          (when (nz? pred-s-not)
            (set! p (ir-logical-not p)))
          (let* (((cmp-op FPCompareOp) (cast FPCompareOp cmp))
                 ((bop-op BooleanOp) (cast BooleanOp bop))
                 ((cmp-lhs ir-u1) (call FloatingPointCompare ir lhs-a lhs-b cmp-op control))
                 ((cmp-rhs ir-u1) (call FloatingPointCompare ir rhs-a rhs-b cmp-op control))
                 ((bop-lhs ir-u1) (call PredicateCombine ir cmp-lhs p bop-op))
                 ((bop-rhs ir-u1) (call PredicateCombine ir cmp-rhs p bop-op)))
            (if (nz? h-and)
                (let (((res ir-u1) (ir-logical-and bop-lhs bop-rhs)))
                  (ir-set-pred (as-pred dest-pred-a) res)
                  (ir-set-pred (as-pred dest-pred-b) (ir-logical-not res)))
                (progn
                  (ir-set-pred (as-pred dest-pred-a) bop-lhs)
                  (ir-set-pred (as-pred dest-pred-b) bop-rhs)))))))))

(defir-enum IntegerWidth u64
  Byte
  Short
  Word)

(defir-helper I2iWidthSize ((ir ir-emitter) (width IntegerWidth))
  :ret ir-u32
  (case width
    (IntegerWidth::Byte (ir-imm32 8))
    (IntegerWidth::Short (ir-imm32 16))
    (IntegerWidth::Word (ir-imm32 32))
    (t (throw-unimpl "Invalid width {}" width))))

(defir-helper ConvertInteger ((ir ir-emitter) (src (const-ref ir-u32)) (dst-width IntegerWidth))
  :ret ir-u32
  (let (((zero ir-u32) (ir-imm32 0))
        ((cnt ir-u32) (I2iWidthSize ir dst-width)))
    (ir-bit-field-extract src zero cnt false)))

(defir-helper SaturateInteger ((ir ir-emitter) (src (const-ref ir-u32)) (dst-width IntegerWidth)
                               (dst-signed bool) (src-signed bool))
  :ret ir-u32
  (var ((min-v ir-u32)
        (max-v ir-u32))
    (let (((zero ir-u32) (ir-imm32 0)))
      (case dst-width
        (IntegerWidth::Byte
         (set! min-v (if (and dst-signed src-signed) (ir-imm32 #xffffff80U) zero))
         (set! max-v (if dst-signed (ir-imm32 #x7f) (ir-imm32 #xff))))
        (IntegerWidth::Short
         (set! min-v (if (and dst-signed src-signed) (ir-imm32 #xffff8000U) zero))
         (set! max-v (if dst-signed (ir-imm32 #x7fff) (ir-imm32 #xffff))))
        (IntegerWidth::Word
         (set! min-v (if (and dst-signed src-signed) (ir-imm32 #x80000000U) zero))
         (set! max-v (if dst-signed (ir-imm32 #x7fffffff) (ir-imm32 #xffffffffU))))
        (t (throw-unimpl "Invalid width {}" dst-width)))
      (let (((val ir-u32) (if (and (not dst-signed) src-signed) (ir-s-max zero src) src)))
        (if (and dst-signed src-signed)
            (ir-s-clamp val min-v max-v)
            (ir-u-clamp val min-v max-v))))))

(defir-sm53 i2i (i2i-r i2i-c i2i-i)
  :forms ((i2i-r :src-a (reg20))
          (i2i-c :src-a (cbuf))
          (i2i-i :src-a (imm20)))
  (let (((src-fmt IntegerWidth) (cast IntegerWidth src-size))
        ((dst-fmt IntegerWidth) (cast IntegerWidth dst-size)))
    (require (not (and (= src-fmt IntegerWidth::Short) (or (= sel 1ULL) (= sel 3ULL))))
             "16-bit source format incompatible with selector {}" sel)
    (require (not (and (= src-fmt IntegerWidth::Word) (nz? sel)))
             "32-bit source format incompatible with selector {}" sel)
    (let* (((selector s32) (s32 sel))
           ((offset ir-u32) (ir-imm32 (* selector 8)))
           ((cnt ir-u32) (I2iWidthSize ir src-fmt))
           ((src-s bool) (nz? src-signed))
           ((dst-s bool) (nz? dst-signed))
           ((is-sat bool) (nz? sat)))
      (var ((src-vals ir-u32 (ir-bit-field-extract src-a offset cnt src-s)))
        (when (nz? abs-b)
          (set! src-vals (ir-i-abs src-vals)))
        (when (nz? neg-b)
          (set! src-vals (ir-i-neg src-vals)))
        (let (((result ir-u32)
               (if is-sat
                   (SaturateInteger ir src-vals dst-fmt dst-s src-s)
                   (ConvertInteger ir src-vals dst-fmt))))
          (write-x rd result)
          (when (nz? cc)
            (set-z-flag (ir-get-zero-from-op result))
            (set-s-flag (ir-get-sign-from-op result))
            (reset-c-flag)
            (reset-o-flag)))))))

(defir-enum FloatFormat u64
  (F16 1)
  (F32 2)
  (F64 3))

(defir-enum IntFormat u64
  (U8 0)
  (U16 1)
  (U32 2)
  (U64 3))

(defir-helper FloatBitSize ((fmt FloatFormat))
  :ret int
  (case fmt
    (FloatFormat::F16 16)
    (FloatFormat::F32 32)
    (FloatFormat::F64 64)
    (t (throw-unimpl "Invalid float format {}" fmt))))

(defir-helper SmallAbs ((v visitor) (value (const-ref ir-u32)) (bitsize int))
  :ret ir-u32
  (let* (((least-value ir-u32) (ir-imm32 (- (shl 1 (- bitsize 1)))))
         ((mask ir-u32) (ir-shift-right-arithmetic value (ir-imm32 (- bitsize 1))))
         ((absolute ir-u32) (ir-bitwise-xor (ir-i-add value mask) mask))
         ((is-least ir-u1) (ir-i-equal value least-value)))
    (as-u32 (ir-select is-least value absolute))))

(defir-sm53 i2f (i2f-r i2f-c i2f-i)
  :forms ((i2f-r :src-in (if (= src-fmt 3ULL)
                             (as-u32u64 (ir-pack-uint2x32 (ir-composite-construct (read-x rb)
                                                                                   (read-x-reg (+ (as-reg rb) 1)))))
                             (as-u32u64 (reg20))))
          (i2f-c :src-in (if (= src-fmt 3ULL) (as-u32u64 (pcbuf)) (as-u32u64 (cbuf))))
          (i2f-i :src-in (if (= src-fmt 3ULL) (as-u32u64 (pimm20)) (as-u32u64 (imm20)))))
  :fields ((cc 47 1))
  :types ((src-in ir-u32u64))
  (require-zero cc "I2F CC")
  (let (((is-signed bool) (nz? signed))
        ((int-fmt IntFormat) (cast IntFormat src-fmt))
        ((flt-fmt FloatFormat) (cast FloatFormat dst-fmt)))
    (var ((src ir-u32u64 src-in)
          (src-bitsize int 0))
      (case int-fmt
        (IntFormat::U8
         (set! src (ir-bit-field-extract (as-u32 src) (ir-imm32 (* (u32 sel) 8U)) (ir-imm32 8) is-signed))
         (when (nz? abs-b)
           (set! src (SmallAbs v (as-u32 src) 8)))
         (set! src-bitsize 8))
        (IntFormat::U16
         (require (not (or (= sel 1ULL) (= sel 3ULL))) "Invalid U16 selector {}" sel)
         (set! src (ir-bit-field-extract (as-u32 src) (ir-imm32 (* (u32 sel) 8U)) (ir-imm32 16) is-signed))
         (when (nz? abs-b)
           (set! src (SmallAbs v (as-u32 src) 16)))
         (set! src-bitsize 16))
        ((IntFormat::U32 IntFormat::U64)
         (require-zero sel "Unexpected selector {}" sel)
         (when (and (nz? abs-b) is-signed)
           (set! src (ir-i-abs src)))
         (set! src-bitsize (if (= int-fmt IntFormat::U64) 64 32))))
      (let* (((conv-src-bitsize int) (if (= int-fmt IntFormat::U64) 64 32))
             ((dst-bitsize int) (FloatBitSize flt-fmt))
             ((control ir-fp-control)
              (fp-control :no-contraction false
                          :rounding (call CastFpRounding (cast FpRounding rnd))
                          :fmz IR::FmzMode::DontCare)))
        (var ((value ir-f16f32f64
                     (ir-convert-i-to-f (size dst-bitsize) (size conv-src-bitsize) is-signed src control)))
          (when (nz? neg-b)
            (if (or (nz? abs-b) (not is-signed))
                (set! value (ir-fp-neg value))
                (var ((is-least ir-u1))
                  (cond
                    ((= src-bitsize 64)
                     (set! is-least (ir-i-equal src (ir-imm64 (call std::numeric_limits<s64>::min)))))
                    ((= src-bitsize 32)
                     (set! is-least (ir-i-equal src (ir-imm32 (call std::numeric_limits<s32>::min)))))
                    (t
                     (let (((least-val ir-u32) (ir-imm32 (- (shl 1 (- src-bitsize 1))))))
                       (set! is-least (ir-i-equal (as-u32 src) least-val)))))
                  (set! value (as-f16f32f64 (ir-select is-least value (ir-fp-neg value)))))))
          (case flt-fmt
            (FloatFormat::F16
             (let (((zero ir-f16) (ir-fp-convert 16 (ir-imm32 0.0f))))
               (write-x rd (ir-pack-float2x16 (ir-composite-construct value zero)))))
            (FloatFormat::F32
             (write-f rd (as-f32 value)))
            (FloatFormat::F64
             (let (((dest-reg ir-reg) (as-reg rd)))
               (require (call IR::IsAligned dest-reg 2) "Unaligned destination {}" dest-reg)
               (let (((vec ir-val) (ir-unpack-double2x32 (as-f64 value))))
                 (for-range (i 0U 2U)
                   (write-x-reg (+ dest-reg (int i)) (as-u32 (ir-composite-extract vec (size i))))))))
            (t (throw-unimpl "Invalid float format {}" flt-fmt))))))))

(defir-enum F2fRoundingOp u64
  (None 0)
  (Pass 3)
  (Round 8)
  (Floor 9)
  (Ceil 10)
  (Trunc 11))

(defir-helper F2fWidthSize ((width FloatFormat))
  :ret u32
  (case width
    (FloatFormat::F16 16U)
    (FloatFormat::F32 32U)
    (FloatFormat::F64 64U)
    (t (throw-unimpl "Invalid width {}" width))))

(defir-helper LoadF2fSrcReg ((v visitor) (insn u64) (src-size FloatFormat) (sel u64))
  :ret ir-f16f32f64
  (case src-size
    (FloatFormat::F16
     (unpack (lhs-a rhs-a) (call Extract ir (reg20) Swizzle::H1_H0)
       (if (nz? sel) rhs-a lhs-a)))
    (FloatFormat::F32 (freg20))
    (FloatFormat::F64 (dreg20))
    (t (throw-unimpl "Invalid dest format {}" src-size))))

(defir-helper LoadF2fSrcCbuf ((v visitor) (insn u64) (src-size FloatFormat) (sel u64))
  :ret ir-f16f32f64
  (case src-size
    (FloatFormat::F16
     (unpack (lhs-a rhs-a) (call Extract ir (cbuf) Swizzle::H1_H0)
       (if (nz? sel) rhs-a lhs-a)))
    (FloatFormat::F32 (fcbuf))
    (FloatFormat::F64 (dcbuf))
    (t (throw-unimpl "Invalid dest format {}" src-size))))

(defir-helper LoadF2fSrcImm ((v visitor) (insn u64) (src-size FloatFormat) (sel u64)
                             (imm-v u64) (imm-neg u64))
  :ret ir-f16f32f64
  (case src-size
    (FloatFormat::F16
     (let* (((imm16 u32) (u32 (band imm-v #x0000ffffULL)))
            ((vec ir-val) (ir-unpack-float2x16 (ir-imm32 (bor imm16 (shl imm16 16U)))))
            ((res ir-f16) (as-f16 (ir-composite-extract vec (if (nz? sel) 0 1)))))
       (require-zero imm-neg "Neg bit on F16")
       res))
    (FloatFormat::F32 (fimm20))
    (FloatFormat::F64 (dimm20))
    (t (throw-unimpl "Invalid dest format {}" src-size))))

(defir-sm53 f2f (f2f-r f2f-c f2f-i)
  :forms ((f2f-r :src-a (LoadF2fSrcReg v insn (cast FloatFormat src-fmt) half))
          (f2f-c :src-a (LoadF2fSrcCbuf v insn (cast FloatFormat src-fmt) half))
          (f2f-i :src-a (LoadF2fSrcImm v insn (cast FloatFormat src-fmt) half imm imm-sign)))
  :fields ((cc 47 1) (rounding-op 39 4))
  :types ((src-a (const-ref ir-f16f32f64)))
  (require-zero cc "F2F CC")
  (let* (((src-size FloatFormat) (cast FloatFormat src-fmt))
         ((dst-size FloatFormat) (cast FloatFormat dst-fmt))
         ((any-fp64 bool) (or (= src-size FloatFormat::F64) (= dst-size FloatFormat::F64))))
    (var ((input ir-f16f32f64 (ir-fp-abs-neg src-a (nz? abs-b) (nz? neg-b)))
          (control ir-fp-control
                   (fp-control :no-contraction false
                               :rounding IR::FpRounding::DontCare
                               :fmz (if (and (nz? ftz) (not any-fp64))
                                        IR::FmzMode::FTZ
                                        IR::FmzMode::None))))
      (if (/= src-size dst-size)
          (progn
            (set! (field control rounding) (call CastFpRounding (cast FpRounding rnd)))
            (set! input (ir-fp-convert (F2fWidthSize dst-size) input control)))
          (case (cast F2fRoundingOp (band rounding-op #x0BULL))
            ((F2fRoundingOp::None F2fRoundingOp::Pass)
             (case src-size
               (FloatFormat::F16 (set! input (ir-fp-add input (ir-fp-convert 16 (ir-imm32 0.0f)) control)))
               (FloatFormat::F32 (set! input (ir-fp-add input (ir-imm32 0.0f) control)))
               (FloatFormat::F64 (set! input (ir-fp-add input (ir-imm64 0.0) control)))))
            (F2fRoundingOp::Round (set! input (ir-fp-round-even input control)))
            (F2fRoundingOp::Floor (set! input (ir-fp-floor input control)))
            (F2fRoundingOp::Ceil (set! input (ir-fp-ceil input control)))
            (F2fRoundingOp::Trunc (set! input (ir-fp-trunc input control)))
            (t (throw-unimpl "Unimplemented rounding mode {}" (cast FpRounding rnd)))))
      (when (and (nz? sat) (not any-fp64))
        (set! input (ir-fp-saturate input)))
      (case dst-size
        (FloatFormat::F16
         (let (((imm-z ir-f16) (ir-fp-convert 16 (ir-imm32 0.0f))))
           (write-x rd (ir-pack-float2x16 (ir-composite-construct input imm-z)))))
        (FloatFormat::F32 (write-f rd (as-f32 input)))
        (FloatFormat::F64 (write-d rd (as-f64 input)))
        (t (throw-unimpl "Invalid dest format {}" dst-size))))))

(defir-enum F2iDestFormat u64
  Invalid
  I16
  I32
  I64)

(defir-enum F2iSrcFormat u64
  Invalid
  F16
  F32
  F64)

(defir-enum F2iRounding u64
  Round
  Floor
  Ceil
  Trunc)

(defir-helper F2iBitSize ((fmt F2iDestFormat))
  :ret size
  (case fmt
    (F2iDestFormat::I16 16ULL)
    (F2iDestFormat::I32 32ULL)
    (F2iDestFormat::I64 64ULL)
    (t (throw-unimpl "Invalid destination format {}" fmt))))

(defir-helper F2iClampBounds ((fmt F2iDestFormat) (is-signed bool))
  :ret (pair f64 f64)
  (if is-signed
      (case fmt
        (F2iDestFormat::I16
         (return (init (f64 (call std::numeric_limits<s16>::max))
                       (f64 (call std::numeric_limits<s16>::min)))))
        (F2iDestFormat::I32
         (return (init (f64 (call std::numeric_limits<s32>::max))
                       (f64 (call std::numeric_limits<s32>::min)))))
        (F2iDestFormat::I64
         (return (init (f64 (call std::numeric_limits<s64>::max))
                       (f64 (call std::numeric_limits<s64>::min)))))
        (t (break)))
      (case fmt
        (F2iDestFormat::I16
         (return (init (f64 (call std::numeric_limits<u16>::max))
                       (f64 (call std::numeric_limits<u16>::min)))))
        (F2iDestFormat::I32
         (return (init (f64 (call std::numeric_limits<u32>::max))
                       (f64 (call std::numeric_limits<u32>::min)))))
        (F2iDestFormat::I64
         (return (init (f64 (call std::numeric_limits<u64>::max))
                       (f64 (call std::numeric_limits<u64>::min)))))
        (t (break))))
  (throw-unimpl "Invalid destination format {}" fmt))

(defir-helper UnpackF2iCbuf ((v visitor) (insn u64))
  :ret ir-f64
  (let (((offset s64) (sext (bits 20 14) 14))
        ((binding u64) (bits 34 5)))
    (require (< binding 18ULL) "Out of bounds constant buffer binding {}" binding)
    (require (and (< offset #x4000) (>= offset 0)) "Out of bounds constant buffer offset {}" (* offset 4))
    (require (= (% offset 2) 0) "Unaligned F64 constant buffer offset {}" (* offset 4))
    (let* (((b-val ir-u32) (ir-imm32 (u32 binding)))
           ((byte-off ir-u32) (ir-imm32 (+ (* (u32 offset) 4U) 4U)))
           ((cbuf-data ir-u32) (ir-get-cbuf b-val byte-off))
           ((vec ir-val) (ir-composite-construct (ir-imm32 0U) cbuf-data)))
      (ir-pack-double2x32 vec))))

(defir-helper LoadF2iSrcReg ((v visitor) (src-fmt F2iSrcFormat) (src-reg ir-reg) (half-v u64))
  :ret ir-f16f32f64
  (case src-fmt
    (F2iSrcFormat::F16
     (as-f16 (ir-composite-extract (ir-unpack-float2x16 (read-x-reg src-reg)) (size half-v))))
    (F2iSrcFormat::F32 (read-f-reg src-reg))
    (F2iSrcFormat::F64
     (ir-pack-double2x32 (ir-composite-construct (read-x-reg src-reg) (read-x-reg (+ src-reg 1)))))
    (t (throw-unimpl "Invalid F2I source format {}" src-fmt))))

(defir-helper LoadF2iSrcCbuf ((v visitor) (insn u64) (src-fmt F2iSrcFormat) (half-v u64))
  :ret ir-f16f32f64
  (case src-fmt
    (F2iSrcFormat::F16
     (as-f16 (ir-composite-extract (ir-unpack-float2x16 (cbuf)) (size half-v))))
    (F2iSrcFormat::F32 (fcbuf))
    (F2iSrcFormat::F64 (UnpackF2iCbuf v insn))
    (t (throw-unimpl "Invalid F2I source format {}" src-fmt))))

(defir-sm53 f2i (f2i-r f2i-c)
  :forms ((f2i-r :src-a (LoadF2iSrcReg v (cast F2iSrcFormat src-fmt) (as-reg rb) half))
          (f2i-c :src-a (LoadF2iSrcCbuf v insn (cast F2iSrcFormat src-fmt) half)))
  :fields ((cc 47 1))
  :types ((src-a (const-ref ir-f16f32f64)))
  (let* (((src-f F2iSrcFormat) (cast F2iSrcFormat src-fmt))
         ((dst-f F2iDestFormat) (cast F2iDestFormat dst-fmt))
         ((denorm-cares bool) (and (/= src-f F2iSrcFormat::F16)
                                   (/= src-f F2iSrcFormat::F64)
                                   (/= dst-f F2iDestFormat::I64)))
         ((fmz-mode ir-fmz-mode)
          (if denorm-cares
              (if (nz? ftz) IR::FmzMode::FTZ IR::FmzMode::None)
              IR::FmzMode::DontCare))
         ((control ir-fp-control)
          (fp-control :no-contraction true
                      :rounding IR::FpRounding::DontCare
                      :fmz fmz-mode))
         ((op-a ir-f16f32f64) (ir-fp-abs-neg src-a (nz? abs-b) (nz? neg-b)))
         ((rnd-mode F2iRounding) (cast F2iRounding rnd))
         ((rounded-val ir-f16f32f64)
          (case rnd-mode
            (F2iRounding::Round (ir-fp-round-even op-a control))
            (F2iRounding::Floor (ir-fp-floor op-a control))
            (F2iRounding::Ceil (ir-fp-ceil op-a control))
            (F2iRounding::Trunc (ir-fp-trunc op-a control))
            (t (throw-unimpl "Invalid F2I rounding {}" rnd-mode))))
         ((is-signed bool) (nz? signed)))
    (unpack (max-bound min-bound) (F2iClampBounds dst-f is-signed)
      (var ((intermediate ir-f16f32f64))
        (case src-f
          (F2iSrcFormat::F16
           (let (((max-val ir-f16) (ir-fp-convert 16 (ir-imm32 (f32 max-bound))))
                 ((min-val ir-f16) (ir-fp-convert 16 (ir-imm32 (f32 min-bound)))))
             (set! intermediate (ir-fp-clamp rounded-val min-val max-val))))
          (F2iSrcFormat::F32
           (let (((max-val ir-f32) (ir-imm32 (f32 max-bound)))
                 ((min-val ir-f32) (ir-imm32 (f32 min-bound))))
             (set! intermediate (ir-fp-clamp rounded-val min-val max-val))))
          (F2iSrcFormat::F64
           (let (((max-val ir-f64) (ir-imm64 max-bound))
                 ((min-val ir-f64) (ir-imm64 min-bound)))
             (set! intermediate (ir-fp-clamp rounded-val min-val max-val))))
          (t (throw-unimpl "Invalid destination format {}" dst-f)))
        (let (((bitsize size) (call std::max<size_t> 32ULL (F2iBitSize dst-f)))
              ((special-nan bool) (/= (= src-f F2iSrcFormat::F64) (= dst-f F2iDestFormat::I64))))
          (var ((result ir-u16u32u64 (ir-convert-f-to-i bitsize is-signed intermediate))
                (handled-special bool false))
            (when special-nan
              (cond
                ((= dst-f F2iDestFormat::I32)
                 (set! handled-special true)
                 (set! result (as-u32 (ir-select (ir-fp-is-nan op-a) (ir-imm32 #x80000000U) result))))
                ((= dst-f F2iDestFormat::I64)
                 (set! handled-special true)
                 (set! result (as-u64 (ir-select (ir-fp-is-nan op-a) (ir-imm64 (u64 #x8000000000000000ULL)) result))))))
            (when (and (not handled-special) is-signed)
              (if (/= bitsize 64ULL)
                  (set! result (as-u32 (ir-select (ir-fp-is-nan op-a) (ir-imm32 0U) result)))
                  (set! result (as-u64 (ir-select (ir-fp-is-nan op-a) (ir-imm64 (u64 0)) result)))))
            (if (= bitsize 64ULL)
                (write-l rd (as-u64 result))
                (write-x rd (as-u32 result)))
            (require-zero cc "F2I CC")))))))

(defir-sm53 f2i-imm (f2i-i)
  (throw-unimpl "{}" Opcode::F2I_imm))
