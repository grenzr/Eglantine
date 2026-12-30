;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :isa.nvsass)

(ir-include
  "shader_recompiler/program_header.h")

(defir-enum GlobalLoadSize u64
  U8
  S8
  U16
  S16
  B32
  B64
  B128
  U128)

(defir-enum GlobalStoreSize u64
  U8
  S8
  U16
  S16
  B32
  B64
  B128)

(defir-helper GlobalMemAddress ((v visitor) (insn u64))
  :ret ir-u64
  (let* (((addr-reg ir-reg) (as-reg (bits 8 8)))
         ((addr-off s64) (sext (bits 20 24) 24))
         ((rz-off u64) (bits 20 24))
         ((e u64) (bits 45 1))
         ((off u64) (if (= addr-reg IR::Reg::RZ) rz-off (u64 addr-off))))
    (var ((address ir-u64))
      (if (zero? e)
          (set! address (as-u64 (ir-u-convert 64 (read-x-reg addr-reg))))
          (progn
            (require (call IR::IsAligned addr-reg 2) "Unaligned address register")
            (set! address (ir-pack-uint2x32 (ir-composite-construct (read-x-reg addr-reg)
                                                                    (read-x-reg (+ addr-reg 1)))))))
      (as-u64 (ir-i-add address (ir-imm64 off))))))

(defir-sm53 ldg (ldg)
  (let (((address ir-u64) (GlobalMemAddress v insn))
        ((dest-reg ir-reg) (as-reg rd))
        ((sz GlobalLoadSize) (cast GlobalLoadSize size)))
    (case sz
      (GlobalLoadSize::U8 (write-x-reg dest-reg (ir-load-global-u8 address)))
      (GlobalLoadSize::S8 (write-x-reg dest-reg (ir-load-global-s8 address)))
      (GlobalLoadSize::U16 (write-x-reg dest-reg (ir-load-global-u16 address)))
      (GlobalLoadSize::S16 (write-x-reg dest-reg (ir-load-global-s16 address)))
      (GlobalLoadSize::B32 (write-x-reg dest-reg (ir-load-global32 address)))
      (GlobalLoadSize::B64
       (require (call IR::IsAligned dest-reg 2) "Unaligned data registers")
       (let (((vec ir-val) (ir-load-global64 address)))
         (for-range (i 0U 2U)
           (write-x-reg (+ dest-reg (int i)) (as-u32 (ir-composite-extract vec (size i)))))))
      ((GlobalLoadSize::B128 GlobalLoadSize::U128)
       (require (call IR::IsAligned dest-reg 4) "Unaligned data registers")
       (let (((vec ir-val) (ir-load-global128 address)))
         (for-range (i 0U 4U)
           (write-x-reg (+ dest-reg (int i)) (as-u32 (ir-composite-extract vec (size i)))))))
      (t (throw-unimpl "Invalid LDG size {}" sz)))))

(defir-sm53 stg (stg)
  (let (((address ir-u64) (GlobalMemAddress v insn))
        ((data-reg ir-reg) (as-reg rd))
        ((sz GlobalStoreSize) (cast GlobalStoreSize size)))
    (case sz
      (GlobalStoreSize::U8 (ir-write-global-u8 address (read-x-reg data-reg)))
      (GlobalStoreSize::S8 (ir-write-global-s8 address (read-x-reg data-reg)))
      (GlobalStoreSize::U16 (ir-write-global-u16 address (read-x-reg data-reg)))
      (GlobalStoreSize::S16 (ir-write-global-s16 address (read-x-reg data-reg)))
      (GlobalStoreSize::B32 (ir-write-global32 address (read-x-reg data-reg)))
      (GlobalStoreSize::B64
       (require (call IR::IsAligned data-reg 2) "Unaligned data registers")
       (let (((vec ir-val) (ir-composite-construct (read-x-reg data-reg) (read-x-reg (+ data-reg 1)))))
         (ir-write-global64 address vec)))
      (GlobalStoreSize::B128
       (require (call IR::IsAligned data-reg 4) "Unaligned data registers")
       (let (((vec ir-val) (ir-composite-construct (read-x-reg data-reg) (read-x-reg (+ data-reg 1))
                                                   (read-x-reg (+ data-reg 2)) (read-x-reg (+ data-reg 3)))))
         (ir-write-global128 address vec))))))

(defir-enum LocalSharedSize u64
  U8
  S8
  U16
  S16
  B32
  B64
  B128)

(defir-helper LocalSharedOffset ((v visitor) (insn u64))
  :ret ir-u32
  (let (((off-reg ir-reg) (as-reg (bits 8 8)))
        ((abs-off u64) (bits 20 24))
        ((rel-off s64) (sext (bits 20 24) 24)))
    (if (= off-reg IR::Reg::RZ)
        (ir-imm32 (u32 abs-off))
        (as-u32 (ir-i-add (read-x-reg off-reg) (ir-imm32 (s32 rel-off)))))))

(defir-helper LocalWordOffset ((v visitor) (insn u64))
  :ret (pair ir-u32 ir-u32)
  (let (((off ir-u32) (LocalSharedOffset v insn)))
    (if (mcall off IsImmediate)
        (return (init (ir-imm32 (/ (mcall off U32) 4U)) off))
        (return (init (as-u32 (ir-shift-right-arithmetic off (ir-imm32 2))) off)))))

(defir-helper GetLocalSharedSize ((sz-raw u64))
  :ret (pair int bool)
  (let (((sz LocalSharedSize) (cast LocalSharedSize sz-raw)))
    (case sz
      (LocalSharedSize::U8 (return (init 8 false)))
      (LocalSharedSize::S8 (return (init 8 true)))
      (LocalSharedSize::U16 (return (init 16 false)))
      (LocalSharedSize::S16 (return (init 16 true)))
      (LocalSharedSize::B32 (return (init 32 false)))
      (LocalSharedSize::B64 (return (init 64 false)))
      (LocalSharedSize::B128 (return (init 128 false)))
      (t (throw-unimpl "Invalid size {}" sz)))))

(defir-helper ByteBitOffset ((ir ir-emitter) (off (const-ref ir-u32)))
  :ret ir-u32
  (ir-bitwise-and (ir-shift-left-logical off (ir-imm32 3)) (ir-imm32 24)))

(defir-helper ShortBitOffset ((ir ir-emitter) (off (const-ref ir-u32)))
  :ret ir-u32
  (ir-bitwise-and (ir-shift-left-logical off (ir-imm32 3)) (ir-imm32 16)))

(defir-helper LoadBoundedLocal ((v visitor) (word-off (const-ref ir-u32)) (off (const-ref ir-u32)))
  :ret ir-u32
  (let* (((local-size ir-u32) (ir-imm32 (mcall env LocalMemorySize)))
         ((in-bounds ir-u1) (ir-i-less-than off local-size false)))
    (as-u32 (ir-select in-bounds (ir-load-local word-off) (ir-imm32 0)))))

(defir-sm53 ldl (ldl)
  (unpack (word-off off) (LocalWordOffset v insn)
    (let (((word-val ir-u32) (LoadBoundedLocal v word-off off))
          ((dest ir-reg) (as-reg rd)))
      (unpack (bit-size is-signed) (GetLocalSharedSize size)
        (case bit-size
          (8
           (let (((bit ir-u32) (ByteBitOffset ir off)))
             (write-x-reg dest (ir-bit-field-extract word-val bit (ir-imm32 8) is-signed))))
          (16
           (let (((bit ir-u32) (ShortBitOffset ir off)))
             (write-x-reg dest (ir-bit-field-extract word-val bit (ir-imm32 16) is-signed))))
          ((32 64 128)
           (require (call IR::IsAligned dest (size (/ bit-size 32)))
                    "Unaligned destination register {}" dest)
           (write-x-reg dest word-val)
           (for-range (i 1U (u32 (/ bit-size 32)))
             (let (((sub-word ir-u32) (as-u32 (ir-i-add word-off (ir-imm32 (int i)))))
                   ((sub-off ir-u32) (as-u32 (ir-i-add off (ir-imm32 (* (int i) 4))))))
               (write-x-reg (+ dest (int i)) (LoadBoundedLocal v sub-word sub-off))))))))))

(defir-sm53 lds (lds)
  (let (((off ir-u32) (LocalSharedOffset v insn))
        ((dest ir-reg) (as-reg rd)))
    (unpack (bit-size is-signed) (GetLocalSharedSize size)
      (let (((val ir-val) (ir-load-shared bit-size is-signed off)))
        (case bit-size
          ((8 16 32)
           (write-x-reg dest (as-u32 val)))
          ((64 128)
           (require (call IR::IsAligned dest (size (/ bit-size 32)))
                    "Unaligned destination register {}" dest)
           (for-range (elem 0U (u32 (/ bit-size 32)))
             (write-x-reg (+ dest (int elem)) (as-u32 (ir-composite-extract val (size elem)))))))))))

(defir-sm53 stl (stl)
  (unpack (word-off off) (LocalWordOffset v insn)
    (when (mcall off IsImmediate)
      (when (>= (mcall off U32) (mcall env LocalMemorySize))
        (log-warn "Storing local memory at {:#x} with a size of {:#x}, dropping"
                  (mcall off U32) (mcall env LocalMemorySize))
        (return)))
    (let (((reg ir-reg) (as-reg rd))
          ((src ir-u32) (read-x rd)))
      (unpack (bit-size is-signed) (GetLocalSharedSize size)
        (case bit-size
          (8
           (let* (((bit ir-u32) (ByteBitOffset ir off))
                  ((val ir-u32) (ir-bit-field-insert (ir-load-local word-off) src bit (ir-imm32 8))))
             (ir-write-local word-off val)))
          (16
           (let* (((bit ir-u32) (ShortBitOffset ir off))
                  ((val ir-u32) (ir-bit-field-insert (ir-load-local word-off) src bit (ir-imm32 16))))
             (ir-write-local word-off val)))
          ((32 64 128)
           (require (call IR::IsAligned reg (size (/ bit-size 32))) "Unaligned source register")
           (ir-write-local word-off src)
           (for-range (i 1U (u32 (/ bit-size 32)))
             (ir-write-local (as-u32 (ir-i-add word-off (ir-imm32 (int i)))) (read-x-reg (+ reg (int i)))))))))))

(defir-sm53 sts (sts)
  (let (((off ir-u32) (LocalSharedOffset v insn))
        ((reg ir-reg) (as-reg rd)))
    (unpack (bit-size is-signed) (GetLocalSharedSize size)
      (case bit-size
        ((8 16 32)
         (ir-write-shared bit-size off (read-x-reg reg)))
        (64
         (require (call IR::IsAligned reg 2) "Unaligned source register {}" reg)
         (ir-write-shared 64 off (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1)))))
        (128
         (require (call IR::IsAligned reg 2) "Unaligned source register {}" reg)
         (let (((vec ir-val) (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1))
                                                     (read-x-reg (+ reg 2)) (read-x-reg (+ reg 3)))))
           (ir-write-shared 128 off vec)))))))

(defir-enum AttrSize u64
  B32
  B64
  B96
  B128)

(defir-enum InterpolationMode u64
  Pass
  Multiply
  Constant
  Sc)

(defir-helper AttrNumElements ((sz AttrSize))
  :ret u32
  (case sz
    (AttrSize::B32 1U)
    (AttrSize::B64 2U)
    (AttrSize::B96 3U)
    (AttrSize::B128 4U)
    (t (throw-invalid "Invalid size {}" sz))))

(defir-sm53 ald (ald)
  (require (= (% offset 4ULL) 0ULL) "Unaligned absolute offset {}" offset)
  (let (((dest-reg ir-reg) (as-reg rd))
        ((index-reg ir-reg) (as-reg ra))
        ((vertex ir-u32) (read-x rc))
        ((num-elems u32) (AttrNumElements (cast AttrSize size))))
    (when (= index-reg IR::Reg::RZ)
      (for-range (elem 0U num-elems)
        (if (nz? patch)
            (write-f-reg (+ dest-reg (int elem)) (ir-get-patch (as-patch (+ (/ offset 4ULL) elem))))
            (write-f-reg (+ dest-reg (int elem)) (ir-get-attribute (as-attr (+ (/ offset 4ULL) elem)) vertex))))
      (return))
    (require-zero patch "Indirect patch read")
    (let (((index-val ir-u32) (read-x-reg index-reg)))
      (for-range (elem 0U num-elems)
        (let (((final-off ir-u32)
               (if (= elem 0U)
                   index-val
                   (as-u32 (ir-i-add index-val (ir-imm32 (* elem 4U)))))))
          (write-f-reg (+ dest-reg (int elem)) (ir-get-attribute-indexed final-off vertex)))))))

(defir-sm53 ast (ast)
  (let* (((src-reg ir-reg) (as-reg rd))
         ((index-reg ir-reg) (as-reg ra))
         ((off s64) (if (= index-reg IR::Reg::RZ) (s64 offset) (sext (bits 20 11) 11))))
    (require (= (% off 4) 0) "Unaligned attribute offset {}" off)
    (let (((vertex ir-u32) (read-x rc))
          ((num-elems u32) (AttrNumElements (cast AttrSize size))))
      (when (= index-reg IR::Reg::RZ)
        (let (((base-off u64) (/ (u64 off) 4ULL)))
          (for-range (elem 0U num-elems)
            (if (nz? patch)
                (ir-set-patch (as-patch (+ base-off elem)) (read-f-reg (+ src-reg (int elem))))
                (ir-set-attribute (as-attr (+ base-off elem)) (read-f-reg (+ src-reg (int elem))) vertex))))
        (return))
      (require-zero patch "Indexed tessellation patch store")
      (let (((index-val ir-u32) (read-x-reg index-reg)))
        (for-range (elem 0U num-elems)
          (let* (((final-off ir-u32)
                  (if (= elem 0U)
                      index-val
                      (as-u32 (ir-i-add index-val (ir-imm32 (* elem 4U))))))
                 ((attr-off ir-u32)
                  (if (= off 0)
                      final-off
                      (as-u32 (ir-i-add final-off (ir-imm32 (s32 off)))))))
            (ir-set-attribute-indexed attr-off (read-f-reg (+ src-reg (int elem))) vertex)))))))

(defir-sm53 ipa (ipa)
  :fields ((attr-field 30 8))
  (let* (((index-reg ir-reg) (as-reg ra))
         ((is-indexed bool) (and (nz? idx) (/= index-reg IR::Reg::RZ)))
         ((attribute ir-attr) (as-attr attr-field))
         ((interp-mode InterpolationMode) (cast InterpolationMode mode))
         ((is-legacy bool) (call IR::IsLegacyAttribute attribute)))
    (var ((value ir-f32
                 (if is-indexed
                     (ir-get-attribute-indexed (read-x-reg index-reg))
                     (ir-get-attribute attribute))))
      (when (or (call IR::IsGeneric attribute) is-legacy)
        (var ((is-perspective bool (and is-legacy (/= interp-mode InterpolationMode::Sc))))
          (unless is-legacy
            (let* (((sph (const-ref ProgramHeader)) (mcall env SPH))
                   ((attr-idx u32) (call IR::GenericAttributeIndex attribute))
                   (input-map (mcall (field sph ps) GenericInputMap attr-idx)))
              (var ((eff-imap Shader::PixelImap Shader::PixelImap::Unused))
                (for-each (component input-map)
                  (when (/= component Shader::PixelImap::Unused)
                    (set! eff-imap component)
                    (break)))
                (set! is-perspective (or (= eff-imap Shader::PixelImap::Perspective)
                                         (= eff-imap Shader::PixelImap::Unused))))))
          (when is-perspective
            (let (((pos-w ir-f32) (ir-get-attribute IR::Attribute::PositionW)))
              (set! value (ir-fp-mul value pos-w))))))
      (when (= interp-mode InterpolationMode::Multiply)
        (set! value (ir-fp-mul value (read-f rb))))
      (when (nz? sat)
        (require (/= attribute IR::Attribute::FrontFace) "IPA.SAT on FrontFace")
        (set! value (ir-fp-saturate value)))
      (write-f rd value))))

(defir-enum IsbeMode u64
  Default
  Patch
  Prim
  Attr)

(defir-enum IsbeSZ u64
  U8
  U16
  U32
  F32)

(defir-enum IsbeShift u64
  Default
  U16
  B32)

(defir-helper ScaleIsbeIndex ((ir ir-emitter) (index ir-u32) (sh IsbeShift))
  :ret ir-u32
  (case sh
    (IsbeShift::Default index)
    (IsbeShift::U16 (ir-shift-left-logical index (ir-imm32 1)))
    (IsbeShift::B32 (ir-shift-left-logical index (ir-imm32 2)))
    (t (unreachable))))

(defir-helper SkewIsbeBytes ((ir ir-emitter) (sz IsbeSZ))
  :ret ir-u32
  (let (((lane ir-u32) (ir-lane-id)))
    (case sz
      (IsbeSZ::U8 lane)
      (IsbeSZ::U16 (ir-shift-left-logical lane (ir-imm32 1)))
      ((IsbeSZ::U32 IsbeSZ::F32) (ir-shift-left-logical lane (ir-imm32 2)))
      (t (unreachable)))))

(defir-sm53 isberd (isberd)
  :fields ((imm 24 7) (skew 31 1) (o 32 1) (mode 33 2) (sz 36 4) (shift 47 2))
  (log-debug "called with insn={:#x}" insn)
  (var ((index ir-u32))
    (if (= ra #xffULL)
        (set! index (ir-imm32 (u32 imm)))
        (let (((scaled ir-u32) (ScaleIsbeIndex ir (read-x ra) (cast IsbeShift shift))))
          (set! index (as-u32 (ir-i-add scaled (ir-imm32 (u32 imm)))))))
    (when (nz? o)
      (let (((sz-v IsbeSZ) (cast IsbeSZ sz)))
        (when (nz? skew)
          (set! index (as-u32 (ir-i-add index (SkewIsbeBytes ir sz-v)))))
        (let (((index64 ir-u64) (as-u64 (ir-u-convert 64 index))))
          (var ((loaded ir-u32))
            (case sz-v
              (IsbeSZ::U8 (set! loaded (ir-load-global-u8 index64)))
              (IsbeSZ::U16 (set! loaded (ir-load-global-u16 index64)))
              ((IsbeSZ::U32 IsbeSZ::F32) (set! loaded (ir-load-global32 index64)))
              (t (unreachable)))
            (write-x rd loaded))))
      (return))
    (let (((mode-v IsbeMode) (cast IsbeMode mode)))
      (when (/= mode-v IsbeMode::Default)
        (when (nz? skew)
          (set! index (as-u32 (ir-i-add index (SkewIsbeBytes ir IsbeSZ::U32)))))
        (var ((flt-idx ir-f32))
          (case mode-v
            (IsbeMode::Patch (set! flt-idx (ir-get-patch (mcall index Patch))))
            (IsbeMode::Prim (set! flt-idx (ir-get-attribute (mcall index Attribute))))
            (IsbeMode::Attr (set! flt-idx (ir-get-attribute-indexed index)))
            (t (unreachable)))
          (write-x rd (ir-bitcast ir-u32 flt-idx)))
        (return)))
    (when (nz? skew)
      (write-x rd (as-u32 (ir-i-add (read-x ra) (ir-lane-id))))
      (return))
    (write-x rd (read-x ra))))

(defir-enum GlobalAtomOp u64
  ADD
  MIN
  MAX
  INC
  DEC
  AND
  OR
  XOR
  EXCH
  SAFEADD)

(defir-enum GlobalAtomSize u64
  U32
  S32
  U64
  F32
  F16x2
  S64)

(defir-helper ApplyIntegerAtomOp ((ir ir-emitter) (off (const-ref ir-u64)) (op-b (const-ref ir-u32u64))
                                  (op GlobalAtomOp) (sz GlobalAtomSize))
  :ret ir-u32u64
  (let (((is-signed bool) (or (= sz GlobalAtomSize::S64) (= sz GlobalAtomSize::S32))))
    (case op
      (GlobalAtomOp::ADD (ir-global-atomic-i-add off op-b))
      (GlobalAtomOp::MIN (ir-global-atomic-i-min off op-b is-signed))
      (GlobalAtomOp::MAX (ir-global-atomic-i-max off op-b is-signed))
      (GlobalAtomOp::INC (ir-global-atomic-inc off (as-u32 op-b)))
      (GlobalAtomOp::DEC (ir-global-atomic-dec off (as-u32 op-b)))
      (GlobalAtomOp::AND (ir-global-atomic-and off op-b))
      (GlobalAtomOp::OR (ir-global-atomic-or off op-b))
      (GlobalAtomOp::XOR (ir-global-atomic-xor off op-b))
      (GlobalAtomOp::EXCH (ir-global-atomic-exchange off op-b))
      (t (throw-unimpl "Integer Atom Operation {}" op)))))

(defir-helper ApplyFpAtomOp ((ir ir-emitter) (off (const-ref ir-u64)) (op-b (const-ref ir-val))
                             (op GlobalAtomOp) (sz GlobalAtomSize))
  :ret ir-val
  (let (((f16-ctrl ir-fp-control)
         (fp-control :no-contraction false :rounding IR::FpRounding::RN :fmz IR::FmzMode::DontCare))
        ((f32-ctrl ir-fp-control)
         (fp-control :no-contraction false :rounding IR::FpRounding::RN :fmz IR::FmzMode::FTZ)))
    (case op
      (GlobalAtomOp::ADD
       (if (= sz GlobalAtomSize::F32)
           (as-val (ir-global-atomic-f32-add off (as-f32 op-b) f32-ctrl))
           (as-val (ir-global-atomic-f16x2-add off op-b f16-ctrl))))
      (GlobalAtomOp::MIN (ir-global-atomic-f16x2-min off op-b f16-ctrl))
      (GlobalAtomOp::MAX (ir-global-atomic-f16x2-max off op-b f16-ctrl))
      (t (throw-unimpl "FP Atom Operation {}" op)))))

(defir-helper GlobalAtomOffset ((v visitor) (insn u64))
  :ret ir-u64
  (let* (((addr-reg ir-reg) (as-reg (bits 8 8)))
         ((addr-off s64) (sext (bits 28 20) 20))
         ((rz-off u64) (bits 28 20))
         ((e u64) (bits 48 1))
         ((address ir-u64)
          (if (zero? e)
              (as-u64 (ir-u-convert 64 (read-x-reg addr-reg)))
              (read-l-reg addr-reg)))
         ((off u64) (if (= addr-reg IR::Reg::RZ) rz-off (u64 addr-off))))
    (as-u64 (ir-i-add address (ir-imm64 off)))))

(defir-helper AtomOpNotApplicable ((sz GlobalAtomSize) (op GlobalAtomOp))
  :ret bool
  (case sz
    ((GlobalAtomSize::U32 GlobalAtomSize::S32 GlobalAtomSize::U64)
     (or (= op GlobalAtomOp::INC) (= op GlobalAtomOp::DEC)))
    (GlobalAtomSize::S64
     (or (= op GlobalAtomOp::ADD) (= op GlobalAtomOp::INC) (= op GlobalAtomOp::DEC)))
    (GlobalAtomSize::F32 (/= op GlobalAtomOp::ADD))
    (GlobalAtomSize::F16x2
     (not (or (= op GlobalAtomOp::ADD) (= op GlobalAtomOp::MIN) (= op GlobalAtomOp::MAX))))
    (t false)))

(defir-helper LoadGlobalAtomFallback ((ir ir-emitter) (off (const-ref ir-u64)) (sz GlobalAtomSize))
  :ret ir-u32u64
  (case sz
    ((GlobalAtomSize::U32 GlobalAtomSize::S32 GlobalAtomSize::F32 GlobalAtomSize::F16x2)
     (ir-load-global32 off))
    ((GlobalAtomSize::U64 GlobalAtomSize::S64)
     (ir-pack-uint2x32 (ir-load-global64 off)))
    (t (throw-unimpl "Atom Size {}" sz))))

(defir-helper StoreGlobalAtomResult ((v visitor) (dest-reg ir-reg) (result (const-ref ir-val))
                                     (sz GlobalAtomSize))
  (case sz
    ((GlobalAtomSize::U32 GlobalAtomSize::S32 GlobalAtomSize::F16x2)
     (write-x-reg dest-reg (as-u32 result)))
    ((GlobalAtomSize::U64 GlobalAtomSize::S64)
     (write-l-reg dest-reg (as-u64 result)))
    (GlobalAtomSize::F32
     (write-f-reg dest-reg (as-f32 result)))
    (t (break))))

(defir-helper ApplyGlobalAtomOp ((v visitor) (op-reg ir-reg) (off (const-ref ir-u64))
                                 (sz GlobalAtomSize) (op GlobalAtomOp))
  :ret ir-val
  (case sz
    ((GlobalAtomSize::U32 GlobalAtomSize::S32)
     (ApplyIntegerAtomOp ir off (read-x-reg op-reg) op sz))
    ((GlobalAtomSize::U64 GlobalAtomSize::S64)
     (ApplyIntegerAtomOp ir off (read-l-reg op-reg) op sz))
    (GlobalAtomSize::F32
     (ApplyFpAtomOp ir off (read-f-reg op-reg) op sz))
    (GlobalAtomSize::F16x2
     (ApplyFpAtomOp ir off (ir-unpack-float2x16 (read-x-reg op-reg)) op sz))
    (t (throw-unimpl "Atom Size {}" sz))))

(defir-helper EmitGlobalAtomic ((v visitor) (dest-reg ir-reg) (op-reg ir-reg)
                                (off (const-ref ir-u64)) (sz GlobalAtomSize) (op GlobalAtomOp)
                                (write-dest bool))
  (let (((result ir-val)
         (if (AtomOpNotApplicable sz op)
             (as-val (LoadGlobalAtomFallback ir off sz))
             (ApplyGlobalAtomOp v op-reg off sz op))))
    (when write-dest
      (StoreGlobalAtomResult v dest-reg result sz))))

(defir-sm53 atom (atom)
  :fields ((atom-sz 49 3) (atom-op 52 4))
  (let (((off ir-u64) (GlobalAtomOffset v insn)))
    (EmitGlobalAtomic v (as-reg rd) (as-reg rb) off (cast GlobalAtomSize atom-sz)
                      (cast GlobalAtomOp atom-op) true)))

(defir-sm53 atom-cas (atom-cas)
  :fields ((cas-sz 49 3))
  (require-zero cas-sz "ATOM.CAS size {}" cas-sz)
  (let* (((off ir-u64) (GlobalAtomOffset v insn))
         ((cmp-reg ir-reg) (as-reg rb))
         ((val-reg ir-reg) (if (= cmp-reg IR::Reg::R254) IR::Reg::RZ (+ cmp-reg 1))))
    (write-x rd (as-u32 (ir-global-atomic-compare-exchange off (read-x-reg cmp-reg) (read-x-reg val-reg))))))

(defir-sm53 red (red)
  :fields ((red-sz 20 3) (red-op 23 3))
  (let (((off ir-u64) (GlobalAtomOffset v insn)))
    (EmitGlobalAtomic v IR::Reg::RZ (as-reg rd) off (cast GlobalAtomSize red-sz)
                      (cast GlobalAtomOp red-op) true)))

(defir-enum SharedAtomOp u64
  ADD
  MIN
  MAX
  INC
  DEC
  AND
  OR
  XOR
  EXCH)

(defir-enum SharedAtomSize u64
  U32
  S32
  U64)

(defir-helper ApplySharedAtomOp ((ir ir-emitter) (off (const-ref ir-u32)) (op-b (const-ref ir-u32u64))
                                 (op SharedAtomOp) (is-signed bool))
  :ret ir-u32u64
  (case op
    (SharedAtomOp::ADD (ir-shared-atomic-i-add off (as-u32 op-b)))
    (SharedAtomOp::MIN (ir-shared-atomic-i-min off (as-u32 op-b) is-signed))
    (SharedAtomOp::MAX (ir-shared-atomic-i-max off (as-u32 op-b) is-signed))
    (SharedAtomOp::INC (ir-shared-atomic-inc off (as-u32 op-b)))
    (SharedAtomOp::DEC (ir-shared-atomic-dec off (as-u32 op-b)))
    (SharedAtomOp::AND (ir-shared-atomic-and off (as-u32 op-b)))
    (SharedAtomOp::OR (ir-shared-atomic-or off (as-u32 op-b)))
    (SharedAtomOp::XOR (ir-shared-atomic-xor off (as-u32 op-b)))
    (SharedAtomOp::EXCH (ir-shared-atomic-exchange off op-b))
    (t (throw-unimpl "Integer Atoms Operation {}" op))))

(defir-helper SharedAtomOffset ((v visitor) (insn u64))
  :ret ir-u32
  (let (((off-reg ir-reg) (as-reg (bits 8 8)))
        ((abs-off u64) (bits 30 22))
        ((rel-off s64) (sext (bits 30 22) 22)))
    (if (= off-reg IR::Reg::RZ)
        (ir-imm32 (u32 (shl abs-off 2)))
        (as-u32 (ir-i-add (read-x-reg off-reg) (ir-imm32 (s32 (shl rel-off 2))))))))

(defir-sm53 atoms (atoms)
  :fields ((op 52 4))
  (let* (((sz SharedAtomSize) (cast SharedAtomSize size))
         ((atom-op SharedAtomOp) (cast SharedAtomOp op))
         ((size-64 bool) (= sz SharedAtomSize::U64)))
    (require (not (and size-64 (/= atom-op SharedAtomOp::EXCH)))
             "64-bit Atoms Operation {}" atom-op)
    (let* (((is-signed bool) (= sz SharedAtomSize::S32))
           ((off ir-u32) (SharedAtomOffset v insn))
           ((result ir-val)
            (if size-64
                (ApplySharedAtomOp ir off (read-l rb) atom-op is-signed)
                (ApplySharedAtomOp ir off (read-x rb) atom-op is-signed))))
      (case sz
        ((SharedAtomSize::U32 SharedAtomSize::S32) (write-x rd (as-u32 result)))
        (SharedAtomSize::U64 (write-l rd (as-u64 result)))
        (t (break))))))
