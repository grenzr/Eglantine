;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(in-package :isa.nvsass)

(ir-include
  "<array>"
  "<bit>"
  "shader_recompiler/frontend/ir/modifiers.h")

(defir-enum SurfType u64
  _1D
  BUFFER_1D
  ARRAY_1D
  _2D
  ARRAY_2D
  _3D)

(defir-enum SurfSize u64
  U8
  S8
  U16
  S16
  B32
  B64
  B128)

(defir-enum SurfClamp u64
  IGN
  Default
  TRAP)

(defir-enum SurfLoadCache u64
  CA
  CG
  CI
  CV)

(defir-enum SurfStoreCache u64
  WB
  CG
  CS
  WT)

(defir-helper SurfFormat ((sz SurfSize))
  :ret ImageFormat
  (case sz
    (SurfSize::U8 ImageFormat::R8_UINT)
    (SurfSize::S8 ImageFormat::R8_SINT)
    (SurfSize::U16 ImageFormat::R16_UINT)
    (SurfSize::S16 ImageFormat::R16_SINT)
    (SurfSize::B32 ImageFormat::R32_UINT)
    (SurfSize::B64 ImageFormat::R32G32_UINT)
    (SurfSize::B128 ImageFormat::R32G32B32A32_UINT)
    (t (throw-unimpl "Invalid size {}" sz))))

(defir-helper SurfSizeInRegs ((sz SurfSize))
  :ret int
  (case sz
    ((SurfSize::U8 SurfSize::S8 SurfSize::U16 SurfSize::S16 SurfSize::B32) 1)
    (SurfSize::B64 2)
    (SurfSize::B128 4)
    (t (throw-unimpl "Invalid size {}" sz))))

(defir-helper GetSurfTexType ((stype SurfType))
  :ret TextureType
  (case stype
    (SurfType::_1D TextureType::Color1D)
    (SurfType::BUFFER_1D TextureType::Buffer)
    (SurfType::ARRAY_1D TextureType::ColorArray1D)
    (SurfType::_2D TextureType::Color2D)
    (SurfType::ARRAY_2D TextureType::ColorArray2D)
    (SurfType::_3D TextureType::Color3D)
    (t (throw-unimpl "Invalid type {}" stype))))

(defir-helper MakeSurfCoords ((v visitor) (reg ir-reg) (stype SurfType))
  :ret ir-val
  (case stype
    ((SurfType::_1D SurfType::BUFFER_1D) (read-x-reg reg))
    (SurfType::ARRAY_1D
     (ir-composite-construct (read-x-reg reg)
                             (ir-bit-field-extract (read-x-reg (+ reg 1)) (ir-imm32 0) (ir-imm32 16))))
    (SurfType::_2D (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1))))
    (SurfType::ARRAY_2D
     (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1))
                             (ir-bit-field-extract (read-x-reg (+ reg 2)) (ir-imm32 0) (ir-imm32 16))))
    (SurfType::_3D
     (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2))))
    (t (throw-unimpl "Invalid type {}" stype))))

(defir-helper MakeSurfCoordsAtCol ((v visitor) (reg ir-reg) (col (const-ref ir-u32)) (stype SurfType))
  :ret ir-val
  (case stype
    ((SurfType::_1D SurfType::BUFFER_1D) col)
    (SurfType::ARRAY_1D
     (ir-composite-construct col
                             (ir-bit-field-extract (read-x-reg (+ reg 1)) (ir-imm32 0) (ir-imm32 16))))
    (SurfType::_2D (ir-composite-construct col (read-x-reg (+ reg 1))))
    (SurfType::ARRAY_2D
     (ir-composite-construct col (read-x-reg (+ reg 1))
                             (ir-bit-field-extract (read-x-reg (+ reg 2)) (ir-imm32 0) (ir-imm32 16))))
    (SurfType::_3D
     (ir-composite-construct col (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2))))
    (t (throw-unimpl "Invalid type {}" stype))))

(defir-helper SurfSwizzleMask ((swz u64))
  :ret u32
  (require (and (nz? swz) (< swz 16ULL)) "Invalid swizzle {}" swz)
  (u32 swz))

(defir-helper MakeSurfColor ((v visitor) (reg ir-reg) (num-regs int))
  :ret ir-val
  (var ((colors (arr ir-u32 4)))
    (for-range (i 0U (u32 num-regs))
      (set! (nth colors i) (read-x-reg (+ reg (int i)))))
    (for-range (i (u32 num-regs) 4U)
      (set! (nth colors i) (ir-imm32 0)))
    (ir-composite-construct (nth colors 0) (nth colors 1) (nth colors 2) (nth colors 3))))

(defir-helper SurfTexelBytes ((fmt TexturePixelFormat))
  :ret u32
  (case fmt
    ((TexturePixelFormat::R8_UNORM TexturePixelFormat::R8_SNORM
      TexturePixelFormat::R8_SINT TexturePixelFormat::R8_UINT) 1U)
    ((TexturePixelFormat::R16_FLOAT TexturePixelFormat::R16_UNORM TexturePixelFormat::R16_SNORM
      TexturePixelFormat::R16_UINT TexturePixelFormat::R16_SINT
      TexturePixelFormat::R8G8_UNORM TexturePixelFormat::R8G8_SNORM
      TexturePixelFormat::R8G8_SINT TexturePixelFormat::R8G8_UINT) 2U)
    ((TexturePixelFormat::A8B8G8R8_UNORM TexturePixelFormat::A8B8G8R8_SNORM
      TexturePixelFormat::A8B8G8R8_SINT TexturePixelFormat::A8B8G8R8_UINT
      TexturePixelFormat::A2B10G10R10_UNORM TexturePixelFormat::A2B10G10R10_UINT
      TexturePixelFormat::B10G11R11_FLOAT
      TexturePixelFormat::R32_FLOAT TexturePixelFormat::R32_UINT TexturePixelFormat::R32_SINT
      TexturePixelFormat::R16G16_UNORM TexturePixelFormat::R16G16_FLOAT
      TexturePixelFormat::R16G16_UINT TexturePixelFormat::R16G16_SINT
      TexturePixelFormat::R16G16_SNORM) 4U)
    ((TexturePixelFormat::R16G16B16A16_FLOAT TexturePixelFormat::R16G16B16A16_UNORM
      TexturePixelFormat::R16G16B16A16_SNORM TexturePixelFormat::R16G16B16A16_SINT
      TexturePixelFormat::R16G16B16A16_UINT
      TexturePixelFormat::R32G32_FLOAT TexturePixelFormat::R32G32_SINT
      TexturePixelFormat::R32G32_UINT) 8U)
    ((TexturePixelFormat::R32G32B32A32_UINT TexturePixelFormat::R32G32B32A32_FLOAT
      TexturePixelFormat::R32G32B32A32_SINT) 16U)
    (t 0U)))

(defir-helper SurfStoreBytes ((sz SurfSize))
  :ret u32
  (case sz
    ((SurfSize::U8 SurfSize::S8) 1U)
    ((SurfSize::U16 SurfSize::S16) 2U)
    (SurfSize::B32 4U)
    (SurfSize::B64 8U)
    (SurfSize::B128 16U)
    (t (throw-unimpl "Invalid size {}" sz))))

(defir-sm53 suld (suld)
  :fields ((ba 23 1) (cache 24 2) (size 20 3) (clamp 49 2) (bindless-reg 39 8))
  (let (((clamp-v SurfClamp) (cast SurfClamp clamp))
        ((cache-v SurfLoadCache) (cast SurfLoadCache cache))
        ((sz SurfSize) (cast SurfSize size))
        ((stype SurfType) (cast SurfType dim))
        ((is-typed bool) (nz? raw)))
    (require (= clamp-v SurfClamp::IGN) "Clamp {}" clamp-v)
    (require (or (= cache-v SurfLoadCache::CA) (= cache-v SurfLoadCache::CG)) "Cache {}" cache-v)
    (require (not (and is-typed (nz? ba))) "BA")
    (let* (((fmt ImageFormat) (if is-typed (SurfFormat sz) ImageFormat::Typeless))
           ((tex-type TextureType) (GetSurfTexType stype))
           ((coords ir-val) (MakeSurfCoords v (as-reg ra) stype))
           ((handle ir-u32) (if (nz? bound) (ir-imm32 (u32 (* offset 4ULL))) (read-x bindless-reg))))
      (var ((info ir-tex-info))
        (mcall (field info type) Assign tex-type)
        (mcall (field info image-format) Assign fmt)
        (let (((result ir-val) (ir-image-read handle coords info)))
          (var ((dest-reg ir-reg (as-reg rd)))
            (if is-typed
                (let (((num-regs int) (SurfSizeInRegs sz)))
                  (for-range (i 0U (u32 num-regs))
                    (write-x-reg (+ dest-reg (int i)) (as-u32 (ir-composite-extract result (size i))))))
                (let* (((swz-mask u32) (SurfSwizzleMask mask))
                       ((bits u32) (popcount swz-mask)))
                  (require (call IR::IsAligned dest-reg (if (= bits 3U) 4ULL (size bits)))
                           "Unaligned destination register")
                  (for-range (comp 0U 4U)
                    (when (zero? (band (shr swz-mask comp) 1U))
                      (continue))
                    (write-x-reg dest-reg (as-u32 (ir-composite-extract result (size comp))))
                    (inc! dest-reg))))))))))

(defir-sm53 sust (sust)
  :fields ((ba 23 1) (cache 24 2) (size 20 3) (clamp 49 2) (bindless-reg 39 8))
  (let (((clamp-v SurfClamp) (cast SurfClamp clamp))
        ((cache-v SurfStoreCache) (cast SurfStoreCache cache))
        ((sz SurfSize) (cast SurfSize size))
        ((stype SurfType) (cast SurfType dim))
        ((is-typed bool) (nz? raw)))
    (require (= clamp-v SurfClamp::IGN) "Clamp {}" clamp-v)
    (require (or (= cache-v SurfStoreCache::WB) (= cache-v SurfStoreCache::CG)) "Cache {}" cache-v)
    (when (and is-typed (nz? ba))
      (require (nz? bound) "BA with a bindless surface")
      (let* (((bound-handle u32) (u32 (* offset 4ULL)))
             ((raw-handle u32) (mcall env ReadCbufValue (mcall env TextureBoundBuffer) bound-handle))
             ((texel u32) (SurfTexelBytes (mcall env ReadTexturePixelFormat raw-handle)))
             ((store u32) (SurfStoreBytes sz)))
        (require (and (nz? texel) (<= texel store) (= (% store texel) 0U))
                 "BA store of {} bytes over {}-byte texels" store texel)
        (let* (((handle ir-u32) (ir-imm32 bound-handle))
               ((coord-reg ir-reg) (as-reg ra))
               ((data-reg ir-reg) (as-reg rd))
               ((x ir-u32) (as-u32 (ir-shift-right-logical (read-x-reg coord-reg) (ir-imm32 (ctz texel)))))
               ((zero ir-u32) (ir-imm32 0)))
          (var ((info ir-tex-info))
            (mcall (field info type) Assign (GetSurfTexType stype))
            (for-range (i 0U (/ store texel))
              (let (((col ir-u32) (if (= i 0U) x (as-u32 (ir-i-add x (ir-imm32 i))))))
                (var ((color ir-val))
                  (if (< texel 4U)
                      (let* (((per-reg u32) (/ 4U texel))
                             ((val ir-u32)
                              (ir-bit-field-extract (read-x-reg (+ data-reg (int (/ i per-reg))))
                                                    (ir-imm32 (* (* (% i per-reg) texel) 8U))
                                                    (ir-imm32 (* texel 8U)))))
                        (mcall (field info image-format) Assign
                               (if (= texel 1U) ImageFormat::R8_UINT ImageFormat::R16_UINT))
                        (set! color (ir-composite-construct val zero zero zero)))
                      (let (((regs int) (int (/ texel 4U))))
                        (mcall (field info image-format) Assign
                               (if (= texel 4U)
                                   ImageFormat::R32_UINT
                                   (if (= texel 8U)
                                       ImageFormat::R32G32_UINT
                                       ImageFormat::R32G32B32A32_UINT)))
                        (set! color (MakeSurfColor v (+ data-reg (* (int i) regs)) regs))))
                  (ir-image-write handle (MakeSurfCoordsAtCol v coord-reg col stype) color info)))))))
      (return))
    (let* (((fmt ImageFormat) (if is-typed (SurfFormat sz) ImageFormat::Typeless))
           ((tex-type TextureType) (GetSurfTexType stype))
           ((coords ir-val) (MakeSurfCoords v (as-reg ra) stype))
           ((handle ir-u32) (if (nz? bound) (ir-imm32 (u32 (* offset 4ULL))) (read-x bindless-reg))))
      (var ((info ir-tex-info))
        (mcall (field info type) Assign tex-type)
        (mcall (field info image-format) Assign fmt)
        (var ((color ir-val))
          (if is-typed
              (set! color (MakeSurfColor v (as-reg rd) (SurfSizeInRegs sz)))
              (let (((swz-mask u32) (SurfSwizzleMask mask)))
                (if (= swz-mask #xfU)
                    (set! color (MakeSurfColor v (as-reg rd) 4))
                    (let (((texel ir-val) (ir-image-read handle coords info)))
                      (var ((comps (arr ir-u32 4))
                            (data-reg ir-reg (as-reg rd)))
                        (for-range (comp 0U 4U)
                          (set! (nth comps comp)
                                (if (nz? (band (shr swz-mask comp) 1U))
                                    (read-x-reg (post-inc! data-reg))
                                    (as-u32 (ir-composite-extract texel (size comp))))))
                        (set! color (ir-composite-construct (nth comps 0) (nth comps 1)
                                                            (nth comps 2) (nth comps 3))))))))
          (ir-image-write handle coords color info))))))

(defir-enum SuAtomSize u64
  U32
  S32
  U64
  S64
  F32FTZRN
  F16x2FTZRN
  SD32
  SD64)

(defir-enum SuAtomOp u64
  ADD
  MIN
  MAX
  INC
  DEC
  AND
  OR
  XOR
  EXCH)

(defir-helper ApplySurfAtomOp ((ir ir-emitter) (handle (const-ref ir-u32)) (coords (const-ref ir-val))
                               (op-b (const-ref ir-val)) (info ir-tex-info) (op SuAtomOp)
                               (is-signed bool))
  :ret ir-val
  (case op
    (SuAtomOp::ADD (ir-image-atomic-i-add handle coords op-b info))
    (SuAtomOp::MIN (ir-image-atomic-i-min handle coords op-b is-signed info))
    (SuAtomOp::MAX (ir-image-atomic-i-max handle coords op-b is-signed info))
    (SuAtomOp::INC (ir-image-atomic-inc handle coords op-b info))
    (SuAtomOp::DEC (ir-image-atomic-dec handle coords op-b info))
    (SuAtomOp::AND (ir-image-atomic-and handle coords op-b info))
    (SuAtomOp::OR (ir-image-atomic-or handle coords op-b info))
    (SuAtomOp::XOR (ir-image-atomic-xor handle coords op-b info))
    (SuAtomOp::EXCH (ir-image-atomic-exchange handle coords op-b info))
    (t (throw-unimpl "Atomic Operation {}" op))))

(defir-helper EmitSurfAtomOp ((v visitor) (dest-reg ir-reg) (op-reg ir-reg) (coord-reg ir-reg)
                              (bindless-reg ir-reg) (op SuAtomOp) (clamp SurfClamp) (sz SuAtomSize)
                              (stype SurfType) (bound-off u64) (is-bindless bool) (write-res bool))
  (require (= clamp SurfClamp::IGN) "Clamp {}" clamp)
  (require (or (= sz SuAtomSize::U32) (= sz SuAtomSize::S32) (= sz SuAtomSize::SD32)) "Size {}" sz)
  (let* (((is-signed bool) (= sz SuAtomSize::S32))
         ((tex-type TextureType) (GetSurfTexType stype))
         ((coords ir-val) (MakeSurfCoords v coord-reg stype))
         ((handle ir-u32) (if is-bindless (read-x-reg bindless-reg) (ir-imm32 (u32 (* bound-off 4ULL))))))
    (var ((info ir-tex-info))
      (mcall (field info type) Assign tex-type)
      (mcall (field info image-format) Assign ImageFormat::R32_UINT)
      (let* (((op-b ir-val) (read-x-reg op-reg))
             ((color ir-val) (ApplySurfAtomOp ir handle coords op-b info op is-signed)))
        (when write-res
          (write-x-reg dest-reg (as-u32 color)))))))

(defir-sm53 suatom (suatom)
  :fields ((clamp 49 2) (bindless-reg 39 8))
  (EmitSurfAtomOp v (as-reg rd) (as-reg rb) (as-reg ra) (as-reg bindless-reg)
                  (cast SuAtomOp op) (cast SurfClamp clamp) (cast SuAtomSize dtype)
                  (cast SurfType dim) offset (nz? bindless) true))

(defir-sm53 sured (sured)
  :fields ((clamp 49 2) (bindless-reg 39 8))
  (EmitSurfAtomOp v IR::Reg::RZ (as-reg rd) (as-reg ra) (as-reg bindless-reg)
                  (cast SuAtomOp op) (cast SurfClamp clamp) (cast SuAtomSize dtype)
                  (cast SurfType dim) offset (zero? bound) false))

(defir-enum TxqMode u64
  (Dimension 1)
  (TextureType 2)
  (SamplePos 5))

(defir-sm53 txq (txq txq-b)
  :forms ((txq   :has-cbuf true  :cbuf-off (u32 (* offset 4ULL)))
          (txq-b :has-cbuf false :cbuf-off 0U))
  :fields ((mode 22 3))
  :types ((cbuf-off u32))
  (var ((src-reg ir-reg (as-reg ra))
        (handle ir-u32))
    (if has-cbuf
        (set! handle (ir-imm32 cbuf-off))
        (set! handle (read-x-reg (post-inc! src-reg))))
    (let (((mode-v TxqMode) (cast TxqMode mode)))
      (var ((query ir-val))
        (case mode-v
          (TxqMode::Dimension
           (let* (((needs-mips bool) (nz? (band (shr mask 3ULL) 1ULL)))
                  ((skip-mips ir-u1) (ir-imm1 (not needs-mips)))
                  ((lod ir-u32) (read-x-reg src-reg)))
             (set! query (ir-image-query-dimension handle lod skip-mips))))
          ((TxqMode::TextureType TxqMode::SamplePos)
           (throw-unimpl "Mode {}" mode-v))
          (t (throw-unimpl "Mode {}" mode-v)))
        (var ((dest-reg ir-reg (as-reg rd)))
          (for-range (elem 0U 4U)
            (when (zero? (band (shr mask elem) 1ULL))
              (continue))
            (write-x-reg dest-reg (as-u32 (ir-composite-extract query (size elem))))
            (inc! dest-reg)))))))

(defir-enum TexType u64
  _1D
  ARRAY_1D
  _2D
  ARRAY_2D
  _3D
  ARRAY_3D
  CUBE
  ARRAY_CUBE)

(defir-helper GetTexType ((ttype TexType))
  :ret Shader::TextureType
  (case ttype
    (TexType::_1D Shader::TextureType::Color1D)
    (TexType::ARRAY_1D Shader::TextureType::ColorArray1D)
    (TexType::_2D Shader::TextureType::Color2D)
    (TexType::ARRAY_2D Shader::TextureType::ColorArray2D)
    (TexType::_3D Shader::TextureType::Color3D)
    (TexType::ARRAY_3D (throw-unimpl "3D array texture type"))
    (TexType::CUBE Shader::TextureType::ColorCube)
    (TexType::ARRAY_CUBE Shader::TextureType::ColorArrayCube)
    (t (throw-unimpl "Invalid texture type {}" ttype))))

(defir-helper MakeTmmlCoords ((v visitor) (reg ir-reg) (ttype TexType))
  :ret ir-val
  (case ttype
    (TexType::_1D (read-f-reg reg))
    (TexType::ARRAY_1D (read-f-reg (+ reg 1)))
    (TexType::_2D (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1))))
    (TexType::ARRAY_2D (ir-composite-construct (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))))
    (TexType::_3D (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))))
    (TexType::ARRAY_3D (throw-unimpl "3D array texture type"))
    (TexType::CUBE (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))))
    (TexType::ARRAY_CUBE (ir-composite-construct (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2)) (read-f-reg (+ reg 3))))
    (t (throw-unimpl "Invalid texture type {}" ttype))))

(defir-sm53 tmml (tmml tmml-b)
  :forms ((tmml   :is-bindless false :cbuf-off (u32 (* offset 4ULL)))
          (tmml-b :is-bindless true  :cbuf-off 0U))
  :fields ((tex-type 28 3))
  :types ((cbuf-off u32))
  (require (zero? (band mask #xcULL)) "TMML BA results are not implemented")
  (let* (((ttype TexType) (cast TexType tex-type))
         ((coords ir-val) (MakeTmmlCoords v (as-reg ra) ttype)))
    (var ((meta-reg ir-reg (as-reg rb))
          (handle ir-u32))
      (if is-bindless
          (set! handle (read-x-reg (post-inc! meta-reg)))
          (set! handle (ir-imm32 cbuf-off)))
      (var ((info ir-tex-info))
        (mcall (field info type) Assign (GetTexType ttype))
        (let (((sample ir-val) (ir-image-query-lod handle coords info)))
          (var ((dest-reg ir-reg (as-reg rd)))
            (for-range (elem 0U 4U)
              (when (zero? (band (shr mask elem) 1ULL))
                (continue))
              (let (((val ir-f32) (as-f32 (ir-composite-extract sample (size elem)))))
                (if (< elem 2U)
                    (let (((casted ir-u32) (as-u32 (ir-convert-f-to-u 32 val))))
                      (write-x-reg dest-reg (ir-shift-left-logical casted (ir-imm32 8))))
                    (write-f-reg dest-reg val)))
              (inc! dest-reg))))))))

(defir-helper MakeIntTexCoords ((v visitor) (reg ir-reg) (ttype TexType))
  :ret ir-val
  (case ttype
    (TexType::_1D (read-x-reg reg))
    (TexType::ARRAY_1D
     (ir-composite-construct (read-x-reg (+ reg 1))
                             (ir-bit-field-extract (read-x-reg reg) (ir-imm32 0) (ir-imm32 16))))
    (TexType::_2D (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1))))
    (TexType::ARRAY_2D
     (ir-composite-construct (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2))
                             (ir-bit-field-extract (read-x-reg reg) (ir-imm32 0) (ir-imm32 16))))
    (TexType::_3D (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2))))
    (TexType::ARRAY_3D (throw-unimpl "3D array texture type"))
    (TexType::CUBE (ir-composite-construct (read-x-reg reg) (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2))))
    (TexType::ARRAY_CUBE
     (ir-composite-construct (read-x-reg (+ reg 1)) (read-x-reg (+ reg 2)) (read-x-reg (+ reg 3))
                             (ir-bit-field-extract (read-x-reg reg) (ir-imm32 0) (ir-imm32 16))))
    (t (throw-unimpl "Invalid texture type {}" ttype))))

(defir-helper MakeFloatTexCoords ((v visitor) (reg ir-reg) (ttype TexType))
  :ret ir-val
  (case ttype
    (TexType::_1D (read-f-reg reg))
    (TexType::ARRAY_1D
     (ir-composite-construct (read-f-reg (+ reg 1)) (as-f32 (ir-convert-u-to-f 32 16 (read-x-reg reg)))))
    (TexType::_2D (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1))))
    (TexType::ARRAY_2D
     (ir-composite-construct (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))
                             (as-f32 (ir-convert-u-to-f 32 16 (read-x-reg reg)))))
    (TexType::_3D (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))))
    (TexType::ARRAY_3D (throw-unimpl "3D array texture type"))
    (TexType::CUBE (ir-composite-construct (read-f-reg reg) (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2))))
    (TexType::ARRAY_CUBE
     (ir-composite-construct (read-f-reg (+ reg 1)) (read-f-reg (+ reg 2)) (read-f-reg (+ reg 3))
                             (as-f32 (ir-convert-u-to-f 32 16 (read-x-reg reg)))))
    (t (throw-unimpl "Invalid texture type {}" ttype))))

(defir-helper MakeTexOffset4 ((v visitor) (reg (ref ir-reg)) (ttype TexType))
  :ret ir-val
  (let (((val ir-u32) (read-x-reg (post-inc! reg))))
    (case ttype
      ((TexType::_1D TexType::ARRAY_1D)
       (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 4) true))
      ((TexType::_2D TexType::ARRAY_2D)
       (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 4) true)
                               (ir-bit-field-extract val (ir-imm32 4) (ir-imm32 4) true)))
      ((TexType::_3D TexType::ARRAY_3D)
       (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 4) true)
                               (ir-bit-field-extract val (ir-imm32 4) (ir-imm32 4) true)
                               (ir-bit-field-extract val (ir-imm32 8) (ir-imm32 4) true)))
      ((TexType::CUBE TexType::ARRAY_CUBE) (throw-unimpl "Illegal offset on CUBE sample"))
      (t (throw-unimpl "Invalid texture type {}" ttype)))))

(defir-sm53 tld (tld tld-b)
  :forms ((tld   :is-bindless false :cbuf-off (u32 (* offset 4ULL)))
          (tld-b :is-bindless true  :cbuf-off 0U))
  :fields ((tex-type 28 3) (sparse-pred 51 3) (clamp 54 1))
  :types ((cbuf-off u32))
  (let* (((ttype TexType) (cast TexType tex-type))
         ((coords ir-val) (MakeIntTexCoords v (as-reg ra) ttype)))
    (var ((meta-reg ir-reg (as-reg rb))
          (handle ir-val)
          (off-v ir-val)
          (lod-v ir-u32)
          (ms-v ir-u32))
      (if is-bindless
          (set! handle (read-x-reg (post-inc! meta-reg)))
          (set! handle (ir-imm32 cbuf-off)))
      (if (nz? lod)
          (set! lod-v (read-x-reg (post-inc! meta-reg)))
          (set! lod-v (ir-imm32 0U)))
      (when (nz? aoffi)
        (set! off-v (MakeTexOffset4 v meta-reg ttype)))
      (when (nz? ms)
        (set! ms-v (read-x-reg (post-inc! meta-reg))))
      (require-zero clamp "TLD.CL - CLAMP is not implemented")
      (var ((info ir-tex-info))
        (mcall (field info type) Assign (GetTexType ttype))
        (let (((sample ir-val) (ir-image-fetch handle coords off-v lod-v ms-v info)))
          (var ((dest-reg ir-reg (as-reg rd)))
            (for-range (elem 0U 4U)
              (when (zero? (band (shr mask elem) 1ULL))
                (continue))
              (write-f-reg dest-reg (as-f32 (ir-composite-extract sample (size elem))))
              (inc! dest-reg)))
          (let (((sp ir-pred) (as-pred sparse-pred)))
            (when (/= sp IR::Pred::PT)
              (ir-set-pred sp (ir-logical-not (ir-get-sparse-from-op sample))))))))))

(defir-table SwzRgLut u32 (1U 2U 4U 8U 3U 9U 10U 12U))
(defir-table SwzRgbaLut u32 (7U 11U 13U 14U 15U))

(defir-helper CheckTexAlignment ((reg ir-reg) (align size))
  (require (call IR::IsAligned reg align) "Unaligned source register {}" reg))

(defir-helper MakeSwzOffset4 ((v visitor) (reg ir-reg))
  :ret ir-val
  (let (((val ir-u32) (read-x-reg reg)))
    (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 4) true)
                            (ir-bit-field-extract val (ir-imm32 4) (ir-imm32 4) true))))

(defir-helper SwzMask ((dest-b ir-reg) (swz-enc size))
  :ret u32
  (if (= dest-b IR::Reg::RZ)
      (progn
        (require (< swz-enc 8ULL) "Illegal RG encoding {}" swz-enc)
        (return (nth SwzRgLut swz-enc)))
      (progn
        (require (< swz-enc 5ULL) "Illegal RGBA encoding {}" swz-enc)
        (return (nth SwzRgbaLut swz-enc)))))

(defir-helper SwzRegStore32 ((dest-a ir-reg) (dest-b ir-reg) (idx u32))
  :ret ir-reg
  (case idx
    (0U dest-a)
    (1U (CheckTexAlignment dest-a 2ULL) (+ dest-a 1))
    (2U dest-b)
    (3U (CheckTexAlignment dest-b 2ULL) (+ dest-b 1))
    (t (throw-logic "Invalid store index {}" idx))))

(defir-helper SwzStore32 ((v visitor) (dest-a ir-reg) (dest-b ir-reg) (swz-mask u32)
                          (sample (const-ref ir-val)) (shadow-aware bool))
  (var ((store-idx u32 0U))
    (for-range (comp 0U 4U)
      (when (zero? (band (shr swz-mask comp) 1U))
        (continue))
      (let* (((dest ir-reg) (SwzRegStore32 dest-a dest-b store-idx))
             ((val ir-f32)
              (if (and shadow-aware (= (mcall sample Type) IR::Type::F32))
                  (if (= comp 3U) (ir-imm32 1.0f) (as-f32 sample))
                  (as-f32 (ir-composite-extract sample (size comp))))))
        (write-f-reg dest val)
        (inc! store-idx)))))

(defir-helper SwzStore16 ((v visitor) (dest-a ir-reg) (dest-b ir-reg) (swz-mask u32)
                          (sample (const-ref ir-val)) (shadow-aware bool))
  (var ((store-idx u32 0U)
        (swizzled (arr ir-f32 4)))
    (for-range (comp 0U 4U)
      (when (zero? (band (shr swz-mask comp) 1U))
        (continue))
      (set! (nth swizzled store-idx)
            (if (and shadow-aware (= (mcall sample Type) IR::Type::F32))
                (if (= comp 3U) (ir-imm32 1.0f) (as-f32 sample))
                (as-f32 (ir-composite-extract sample (size comp)))))
      (inc! store-idx))
    (let (((zero ir-f32) (ir-imm32 0.0f)))
      (case store-idx
        (1U (write-x-reg dest-a (ir-pack-half2x16 (ir-composite-construct (nth swizzled 0) zero))))
        ((2U 3U 4U)
         (write-x-reg dest-a (ir-pack-half2x16 (ir-composite-construct (nth swizzled 0) (nth swizzled 1))))
         (case store-idx
           (2U (break))
           (3U (write-x-reg dest-b (ir-pack-half2x16 (ir-composite-construct (nth swizzled 2) zero))))
           (4U (write-x-reg dest-b (ir-pack-half2x16 (ir-composite-construct (nth swizzled 2) (nth swizzled 3)))))))))))

(defir-sm53 tlds (tlds)
  (let* (((handle ir-u32) (ir-imm32 (u32 (* offset 4ULL))))
         ((reg-a ir-reg) (as-reg ra))
         ((reg-b ir-reg) (as-reg rb)))
    (var ((coords ir-val)
          (lod-v ir-u32 (ir-imm32 0U))
          (offsets ir-val)
          (ms-v ir-u32)
          (tex-type Shader::TextureType))
      (case ttype
        (0ULL
         (set! tex-type Shader::TextureType::Color1D)
         (set! coords (read-x-reg reg-a)))
        (1ULL
         (set! tex-type Shader::TextureType::Color1D)
         (set! coords (read-x-reg reg-a))
         (set! lod-v (read-x-reg reg-b)))
        (2ULL
         (set! tex-type Shader::TextureType::Color2D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg reg-b))))
        (4ULL
         (CheckTexAlignment reg-a 2ULL)
         (set! tex-type Shader::TextureType::Color2D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg (+ reg-a 1))))
         (set! offsets (MakeSwzOffset4 v reg-b)))
        (5ULL
         (CheckTexAlignment reg-a 2ULL)
         (set! tex-type Shader::TextureType::Color2D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg (+ reg-a 1))))
         (set! lod-v (read-x-reg reg-b)))
        (6ULL
         (CheckTexAlignment reg-a 2ULL)
         (set! tex-type Shader::TextureType::Color2D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg (+ reg-a 1))))
         (set! ms-v (read-x-reg reg-b)))
        (7ULL
         (CheckTexAlignment reg-a 2ULL)
         (set! tex-type Shader::TextureType::Color3D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg (+ reg-a 1)) (read-x-reg reg-b))))
        (8ULL
         (CheckTexAlignment reg-b 2ULL)
         (let (((arr ir-u32) (ir-bit-field-extract (read-x-reg reg-a) (ir-imm32 0) (ir-imm32 16))))
           (set! tex-type Shader::TextureType::ColorArray2D)
           (set! coords (ir-composite-construct (read-x-reg reg-b) (read-x-reg (+ reg-b 1)) arr))))
        (12ULL
         (CheckTexAlignment reg-a 2ULL)
         (CheckTexAlignment reg-b 2ULL)
         (set! tex-type Shader::TextureType::Color2D)
         (set! coords (ir-composite-construct (read-x-reg reg-a) (read-x-reg (+ reg-a 1))))
         (set! lod-v (read-x-reg reg-b))
         (set! offsets (MakeSwzOffset4 v (+ reg-b 1))))
        (t (throw-unimpl "Illegal encoding {}" ttype)))
      (var ((info ir-tex-info))
        (when (zero? fp32)
          (mcall (field info relaxed-precision) Assign 1))
        (mcall (field info type) Assign tex-type)
        (let* (((sample ir-val) (ir-image-fetch handle coords offsets lod-v ms-v info))
               ((dest-a ir-reg) (as-reg rd))
               ((dest-b ir-reg) (as-reg rd2))
               ((swz-mask u32) (SwzMask dest-b (size swz))))
          (if (nz? fp32)
              (SwzStore32 v dest-a dest-b swz-mask sample false)
              (SwzStore16 v dest-a dest-b swz-mask sample false)))))))

(defir-enum TexBlod u64
  None
  LZ
  LB
  LL
  INVALIDBLOD4
  INVALIDBLOD5
  LBA
  LLA)

(defir-helper MakeTexLod ((v visitor) (reg (ref ir-reg)) (blod TexBlod))
  :ret ir-f32
  (case blod
    ((TexBlod::None TexBlod::LZ) (ir-imm32 0.0f))
    ((TexBlod::LB TexBlod::LL TexBlod::LBA TexBlod::LLA) (read-f-reg (post-inc! reg)))
    (t (throw-unimpl "Invalid blod {}" blod))))

(defir-helper HasExplicitBlod ((blod TexBlod))
  :ret bool
  (or (= blod TexBlod::LL) (= blod TexBlod::LLA) (= blod TexBlod::LZ)))

(defir-sm53 tex (tex tex-b)
  :forms ((tex   :lc (bits 58 1) :has-cbuf true  :cbuf-off (u32 (* offset 4ULL)))
          (tex-b :has-cbuf false :cbuf-off 0U))
  :fields ((tex-type 28 3) (ndv 35 1) (sparse-pred 51 3))
  :types ((cbuf-off u32))
  (require-zero lc "LC")
  (let* (((ttype TexType) (cast TexType tex-type))
         ((blod TexBlod) (cast TexBlod lod))
         ((coords ir-val) (MakeFloatTexCoords v (as-reg ra) ttype)))
    (var ((meta-reg ir-reg (as-reg rb))
          (handle ir-val)
          (off-v ir-val)
          (dref ir-f32)
          (lod-clamp ir-f32))
      (if has-cbuf
          (set! handle (ir-imm32 cbuf-off))
          (set! handle (read-x-reg (post-inc! meta-reg))))
      (let (((lod-v ir-f32) (MakeTexLod v meta-reg blod)))
        (when (nz? aoffi)
          (set! off-v (MakeTexOffset4 v meta-reg ttype)))
        (when (nz? dc)
          (set! dref (read-f-reg (post-inc! meta-reg))))
        (var ((info ir-tex-info))
          (mcall (field info type) Assign (GetTexType ttype))
          (mcall (field info is-depth) Assign (if (nz? dc) 1 0))
          (mcall (field info has-bias) Assign (if (or (= blod TexBlod::LB) (= blod TexBlod::LBA)) 1 0))
          (mcall (field info has-lod-clamp) Assign (if (nz? lc) 1 0))
          (mcall (field info ndv-is-active) Assign (if (nz? ndv) 1 0))
          (let (((sample ir-val)
                 (if (zero? dc)
                     (if (HasExplicitBlod blod)
                         (ir-image-sample-explicit-lod handle coords lod-v off-v info)
                         (ir-image-sample-implicit-lod handle coords lod-v off-v lod-clamp info))
                     (if (HasExplicitBlod blod)
                         (ir-image-sample-dref-explicit-lod handle coords dref lod-v off-v info)
                         (ir-image-sample-dref-implicit-lod handle coords dref lod-v off-v lod-clamp info)))))
            (var ((dest-reg ir-reg (as-reg rd)))
              (for-range (elem 0U 4U)
                (when (zero? (band (shr mask elem) 1ULL))
                  (continue))
                (let (((val ir-f32)
                       (if (nz? dc)
                           (if (< elem 3U) (as-f32 sample) (ir-imm32 1.0f))
                           (as-f32 (ir-composite-extract sample (size elem))))))
                  (write-f-reg dest-reg val)
                  (inc! dest-reg))))
            (let (((sp ir-pred) (as-pred sparse-pred)))
              (when (/= sp IR::Pred::PT)
                (ir-set-pred sp (ir-logical-not (ir-get-sparse-from-op sample)))))))))))

(defir-helper TexsReadArray ((v visitor) (val (const-ref ir-u32)))
  :ret ir-f32
  (as-f32 (ir-convert-u-to-f 32 16 (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 16)))))

(defir-sm53 texs (texs)
  (let* (((handle ir-u32) (ir-imm32 (u32 (* offset 4ULL))))
         ((zero ir-f32) (ir-imm32 0.0f))
         ((reg-a ir-reg) (as-reg ra))
         ((reg-b ir-reg) (as-reg rb)))
    (var ((info ir-tex-info))
      (when (zero? fp32)
        (mcall (field info relaxed-precision) Assign 1))
      (var ((sample ir-val))
        (case ttype
          (0ULL
           (mcall (field info type) Assign TextureType::Color1D)
           (set! sample (ir-image-sample-explicit-lod handle (read-f-reg reg-a) zero (init) info)))
          (1ULL
           (mcall (field info type) Assign TextureType::Color2D)
           (set! sample (ir-image-sample-implicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg reg-b)) (init) (init) (init) info)))
          (2ULL
           (mcall (field info type) Assign TextureType::Color2D)
           (set! sample (ir-image-sample-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg reg-b)) zero (init) info)))
          (3ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::Color2D)
           (set! sample (ir-image-sample-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1))) (read-f-reg reg-b) (init) info)))
          (4ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::Color2D)
           (mcall (field info is-depth) Assign 1)
           (set! sample (ir-image-sample-dref-implicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1))) (read-f-reg reg-b) (init) (init) (init) info)))
          (5ULL
           (CheckTexAlignment reg-a 2ULL)
           (CheckTexAlignment reg-b 2ULL)
           (mcall (field info type) Assign TextureType::Color2D)
           (mcall (field info is-depth) Assign 1)
           (set! sample (ir-image-sample-dref-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1))) (read-f-reg (+ reg-b 1)) (read-f-reg reg-b) (init) info)))
          (6ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::Color2D)
           (mcall (field info is-depth) Assign 1)
           (set! sample (ir-image-sample-dref-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1))) (read-f-reg reg-b) zero (init) info)))
          (7ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::ColorArray2D)
           (set! sample (ir-image-sample-implicit-lod handle (ir-composite-construct (read-f-reg (+ reg-a 1)) (read-f-reg reg-b) (TexsReadArray v (read-x-reg reg-a))) (init) (init) (init) info)))
          (8ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::ColorArray2D)
           (set! sample (ir-image-sample-explicit-lod handle (ir-composite-construct (read-f-reg (+ reg-a 1)) (read-f-reg reg-b) (TexsReadArray v (read-x-reg reg-a))) zero (init) info)))
          (9ULL
           (CheckTexAlignment reg-a 2ULL)
           (CheckTexAlignment reg-b 2ULL)
           (mcall (field info type) Assign TextureType::ColorArray2D)
           (mcall (field info is-depth) Assign 1)
           (set! sample (ir-image-sample-dref-explicit-lod handle (ir-composite-construct (read-f-reg (+ reg-a 1)) (read-f-reg reg-b) (TexsReadArray v (read-x-reg reg-a))) (read-f-reg (+ reg-b 1)) zero (init) info)))
          (10ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::Color3D)
           (set! sample (ir-image-sample-implicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1)) (read-f-reg reg-b)) (init) (init) (init) info)))
          (11ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::Color3D)
           (set! sample (ir-image-sample-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1)) (read-f-reg reg-b)) zero (init) info)))
          (12ULL
           (CheckTexAlignment reg-a 2ULL)
           (mcall (field info type) Assign TextureType::ColorCube)
           (set! sample (ir-image-sample-implicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1)) (read-f-reg reg-b)) (init) (init) (init) info)))
          (13ULL
           (CheckTexAlignment reg-a 2ULL)
           (CheckTexAlignment reg-b 2ULL)
           (mcall (field info type) Assign TextureType::ColorCube)
           (set! sample (ir-image-sample-explicit-lod handle (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1)) (read-f-reg reg-b)) (read-f-reg (+ reg-b 1)) (init) info)))
          (t (throw-unimpl "Illegal encoding {}" ttype)))
        (let* (((dest-a ir-reg) (as-reg rd))
               ((dest-b ir-reg) (as-reg rd2))
               ((swz-mask u32) (SwzMask dest-b (size swz))))
          (if (nz? fp32)
              (SwzStore32 v dest-a dest-b swz-mask sample true)
              (SwzStore16 v dest-a dest-b swz-mask sample true)))))))

(defir-enum Tld4OffsetType u64
  (None 0)
  AOFFI
  PTP
  Invalid)

(defir-helper MakeGatherOffset6 ((v visitor) (reg (ref ir-reg)) (ttype TexType))
  :ret ir-val
  (let (((val ir-u32) (read-x-reg (post-inc! reg))))
    (case ttype
      ((TexType::_1D TexType::ARRAY_1D)
       (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 6) true))
      ((TexType::_2D TexType::ARRAY_2D)
       (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 6) true)
                               (ir-bit-field-extract val (ir-imm32 8) (ir-imm32 6) true)))
      ((TexType::_3D TexType::ARRAY_3D)
       (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 6) true)
                               (ir-bit-field-extract val (ir-imm32 8) (ir-imm32 6) true)
                               (ir-bit-field-extract val (ir-imm32 16) (ir-imm32 6) true)))
      ((TexType::CUBE TexType::ARRAY_CUBE) (throw-unimpl "Illegal offset on CUBE sample"))
      (t (throw-unimpl "Invalid texture type {}" ttype)))))

(defir-helper MakeGatherPtpVec ((ir ir-emitter) (val (const-ref ir-u32)))
  :ret ir-val
  (let (((bitsize ir-u32) (ir-imm32 6)))
    (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) bitsize true)
                            (ir-bit-field-extract val (ir-imm32 8) bitsize true)
                            (ir-bit-field-extract val (ir-imm32 16) bitsize true)
                            (ir-bit-field-extract val (ir-imm32 24) bitsize true))))

(defir-sm53 tld4 (tld4 tld4-b)
  :forms ((tld4   :is-bindless false :cbuf-off (u32 (* offset 4ULL)))
          (tld4-b :is-bindless true  :cbuf-off 0U))
  :fields ((tex-type 28 3) (sparse-pred 51 3))
  :types ((cbuf-off u32))
  (let* (((ttype TexType) (cast TexType tex-type))
         ((off-type Tld4OffsetType) (cast Tld4OffsetType aoffi))
         ((coords ir-val) (MakeFloatTexCoords v (as-reg ra) ttype)))
    (var ((meta-reg ir-reg (as-reg rb))
          (handle ir-val)
          (off-v ir-val)
          (off2-v ir-val)
          (dref ir-f32))
      (if (not is-bindless)
          (set! handle (ir-imm32 cbuf-off))
          (set! handle (read-x-reg (post-inc! meta-reg))))
      (case off-type
        (Tld4OffsetType::None (break))
        (Tld4OffsetType::AOFFI (set! off-v (MakeGatherOffset6 v meta-reg ttype)))
        (Tld4OffsetType::PTP
         (let (((v1 ir-u32) (read-x-reg (post-inc! meta-reg)))
               ((v2 ir-u32) (read-x-reg (post-inc! meta-reg))))
           (set! off-v (MakeGatherPtpVec ir v1))
           (set! off2-v (MakeGatherPtpVec ir v2))))
        (t (throw-unimpl "Invalid offset type {}" off-type)))
      (when (nz? dc)
        (set! dref (read-f-reg (post-inc! meta-reg))))
      (var ((info ir-tex-info))
        (mcall (field info type) Assign (GetTexType ttype))
        (mcall (field info is-depth) Assign (if (nz? dc) 1 0))
        (mcall (field info gather-component) Assign (u32 comp))
        (let (((sample ir-val)
               (if (zero? dc)
                   (ir-image-gather handle coords off-v off2-v info)
                   (ir-image-gather-dref handle coords off-v off2-v dref info))))
          (var ((dest-reg ir-reg (as-reg rd)))
            (for-range (elem 0U 4U)
              (when (zero? (band (shr mask elem) 1ULL))
                (continue))
              (write-f-reg dest-reg (as-f32 (ir-composite-extract sample (size elem))))
              (inc! dest-reg)))
          (let (((sp ir-pred) (as-pred sparse-pred)))
            (when (/= sp IR::Pred::PT)
              (ir-set-pred sp (ir-logical-not (ir-get-sparse-from-op sample))))))))))

(defir-sm53 tld4s (tld4s)
  (let* (((handle ir-u32) (ir-imm32 (u32 (* offset 4ULL))))
         ((reg-a ir-reg) (as-reg ra))
         ((reg-b ir-reg) (as-reg rb))
         ((dest-a ir-reg) (as-reg rd))
         ((dest-b ir-reg) (as-reg rd2)))
    (var ((info ir-tex-info))
      (when (nz? f16)
        (mcall (field info relaxed-precision) Assign 1))
      (mcall (field info gather-component) Assign (u32 comp))
      (mcall (field info type) Assign Shader::TextureType::Color2D)
      (mcall (field info is-depth) Assign (if (nz? dc) 1 0))
      (var ((sample ir-val))
        (cond
          ((nz? aoffi)
           (CheckTexAlignment reg-a 2ULL)
           (let* (((coords ir-val) (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1))))
                  ((val ir-u32) (read-x-reg reg-b))
                  ((off-v ir-val)
                   (ir-composite-construct (ir-bit-field-extract val (ir-imm32 0) (ir-imm32 6) true)
                                           (ir-bit-field-extract val (ir-imm32 8) (ir-imm32 6) true))))
             (if (nz? dc)
                 (progn
                   (CheckTexAlignment reg-b 2ULL)
                   (set! sample (ir-image-gather-dref handle coords off-v (init) (read-f-reg (+ reg-b 1)) info)))
                 (set! sample (ir-image-gather handle coords off-v (init) info)))))
          ((nz? dc)
           (CheckTexAlignment reg-a 2ULL)
           (let (((coords ir-val) (ir-composite-construct (read-f-reg reg-a) (read-f-reg (+ reg-a 1)))))
             (set! sample (ir-image-gather-dref handle coords (init) (init) (read-f-reg reg-b) info))))
          (t
           (let (((coords ir-val) (ir-composite-construct (read-f-reg reg-a) (read-f-reg reg-b))))
             (set! sample (ir-image-gather handle coords (init) (init) info)))))
        (if (zero? f16)
            (for-range (elem 0U 4U)
              (let (((dest ir-reg) (SwzRegStore32 dest-a dest-b elem)))
                (write-f-reg dest (as-f32 (ir-composite-extract sample (size elem))))))
            (var ((swz (arr ir-f32 4)))
              (for-range (elem 0U 4U)
                (set! (nth swz elem) (as-f32 (ir-composite-extract sample (size elem)))))
              (write-x-reg dest-a (ir-pack-half2x16 (ir-composite-construct (nth swz 0) (nth swz 1))))
              (write-x-reg dest-b (ir-pack-half2x16 (ir-composite-construct (nth swz 2) (nth swz 3))))))))))

(defir-sm53 txd (txd txd-b)
  :forms ((txd   :is-bindless false :cbuf-off (u32 (* offset 4ULL)))
          (txd-b :is-bindless true  :cbuf-off 0U))
  :fields ((tex-type 28 3) (lc 50 1) (sparse-pred 51 3))
  :types ((cbuf-off u32))
  (let (((has-lc bool) (nz? lc))
        ((ttype TexType) (cast TexType tex-type)))
    (require (not has-lc) "TXD.LC - CLAMP is not implemented")
    (var ((coords ir-val)
          (num-derivs u32 0U)
          (base-reg ir-reg (as-reg ra))
          (last-reg ir-reg)
          (handle ir-val))
      (if is-bindless
          (set! handle (read-x-reg (post-inc! base-reg)))
          (set! handle (ir-imm32 cbuf-off)))
      (case ttype
        (TexType::_1D
         (set! coords (read-f-reg base-reg))
         (set! num-derivs 1U)
         (set! last-reg (+ base-reg 1)))
        (TexType::ARRAY_1D
         (set! last-reg (+ base-reg 1))
         (let* (((arr-idx ir-u32) (ir-bit-field-extract (read-x-reg last-reg) (ir-imm32 0) (ir-imm32 (if has-lc 12 16))))
                ((arr-f ir-f32) (as-f32 (ir-convert-u-to-f 32 16 arr-idx))))
           (set! coords (ir-composite-construct (read-f-reg base-reg) arr-f))
           (set! num-derivs 1U)))
        (TexType::_2D
         (set! last-reg (+ base-reg 2))
         (set! coords (ir-composite-construct (read-f-reg base-reg) (read-f-reg (+ base-reg 1))))
         (set! num-derivs 2U))
        (TexType::ARRAY_2D
         (set! last-reg (+ base-reg 2))
         (let* (((arr-idx ir-u32) (ir-bit-field-extract (read-x-reg last-reg) (ir-imm32 0) (ir-imm32 (if has-lc 12 16))))
                ((arr-f ir-f32) (as-f32 (ir-convert-u-to-f 32 16 arr-idx))))
           (set! coords (ir-composite-construct (read-f-reg base-reg) (read-f-reg (+ base-reg 1)) arr-f))
           (set! num-derivs 2U)))
        (t (throw-unimpl "Invalid texture type")))
      (let (((deriv-reg ir-reg) (as-reg rb)))
        (var ((derivs ir-val))
          (case num-derivs
            (1U (set! derivs (ir-composite-construct (read-f-reg deriv-reg) (read-f-reg (+ deriv-reg 1)))))
            (2U (set! derivs (ir-composite-construct (read-f-reg deriv-reg) (read-f-reg (+ deriv-reg 1))
                                                     (read-f-reg (+ deriv-reg 2)) (read-f-reg (+ deriv-reg 3)))))
            (t (throw-unimpl "Invalid texture type")))
          (var ((off-v ir-val)
                (lod-clamp ir-f32))
            (when (nz? aoffi)
              (let (((val ir-u32) (read-x-reg last-reg))
                    ((base u32) (if has-lc 12U 16U)))
                (set! off-v (ir-composite-construct
                              (ir-bit-field-extract val (ir-imm32 base) (ir-imm32 4) true)
                              (ir-bit-field-extract val (ir-imm32 (+ base 4U)) (ir-imm32 4) true)))))
            (when has-lc
              (let* (((conv ir-f32) (ir-imm32 (f32 (shl 1U 8U))))
                     ((fixp ir-f32) (as-f32 (ir-convert-u-to-f 32 16 (ir-bit-field-extract (read-x-reg last-reg) (ir-imm32 20) (ir-imm32 12))))))
                (set! lod-clamp (ir-fp-mul fixp conv))))
            (var ((info ir-tex-info))
              (mcall (field info type) Assign (GetTexType ttype))
              (mcall (field info num-derivatives) Assign num-derivs)
              (mcall (field info has-lod-clamp) Assign (if has-lc 1 0))
              (let (((sample ir-val) (ir-image-gradient handle coords derivs off-v lod-clamp info)))
                (var ((dest-reg ir-reg (as-reg rd)))
                  (for-range (elem 0U 4U)
                    (when (zero? (band (shr mask elem) 1ULL))
                      (continue))
                    (write-f-reg dest-reg (as-f32 (ir-composite-extract sample (size elem))))
                    (inc! dest-reg)))
                (let (((sp ir-pred) (as-pred sparse-pred)))
                  (when (/= sp IR::Pred::PT)
                    (ir-set-pred sp (ir-logical-not (ir-get-sparse-from-op sample)))))))))))))
