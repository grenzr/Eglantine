# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_library(shader_recompiler STATIC
    backend/bindings.h
    backend/spirv/emit_spirv.cpp
    backend/spirv/emit_spirv.h
    backend/spirv/emit_spirv_atomic.cpp
    backend/spirv/emit_spirv_barriers.cpp
    backend/spirv/emit_spirv_bitwise_conversion.cpp
    backend/spirv/emit_spirv_composite.cpp
    backend/spirv/emit_spirv_context_get_set.cpp
    backend/spirv/emit_spirv_control_flow.cpp
    backend/spirv/emit_spirv_convert.cpp
    backend/spirv/emit_spirv_floating_point.cpp
    backend/spirv/emit_spirv_image.cpp
    backend/spirv/emit_spirv_image_atomic.cpp
    backend/spirv/emit_spirv_instructions.h
    backend/spirv/emit_spirv_integer.cpp
    backend/spirv/emit_spirv_logical.cpp
    backend/spirv/emit_spirv_memory.cpp
    backend/spirv/emit_spirv_select.cpp
    backend/spirv/emit_spirv_shared_memory.cpp
    backend/spirv/emit_spirv_mesh.cpp
    backend/spirv/emit_spirv_special.cpp
    backend/spirv/emit_spirv_tensor.cpp
    backend/spirv/emit_spirv_undefined.cpp
    backend/spirv/emit_spirv_warp.cpp
    backend/spirv/spirv_emit_context.cpp
    backend/spirv/spirv_emit_context.h
    environment.h
    exception.h
    frontend/ir/abstract_syntax_list.h
    frontend/ir/attribute.h
    frontend/ir/basic_block.cpp
    frontend/ir/basic_block.h
    frontend/ir/breadth_first_search.h
    frontend/ir/condition.cpp
    frontend/ir/condition.h
    frontend/ir/flow_test.h
    frontend/ir/ir_emitter.cpp
    frontend/ir/ir_emitter.h
    frontend/ir/microinstruction.cpp
    frontend/ir/modifiers.h
    frontend/ir/opcodes.cpp
    frontend/ir/opcodes.h
    frontend/ir/opcodes.inc
    frontend/ir/patch.cpp
    frontend/ir/patch.h
    frontend/ir/post_order.cpp
    frontend/ir/post_order.h
    frontend/ir/pred.h
    frontend/ir/program.cpp
    frontend/ir/program.h
    frontend/ir/reg.h
    frontend/ir/type.cpp
    frontend/ir/type.h
    frontend/ir/value.cpp
    frontend/ir/value.h
    frontend/ampere/control_flow.cpp
    frontend/ampere/control_flow.h
    frontend/ampere/instruction.h
    frontend/ampere/program_capture.h
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir/move_fp_warp.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir/int_logic_pred.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir/fp16_convert.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir/memory_barrier.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir/surface_tex_tensor.cpp
    frontend/ampere/translate/impl/impl.cpp
    frontend/ampere/translate/impl/impl.h
    frontend/ampere/translate/translate.cpp
    frontend/ampere/translate/translate.h
    frontend/ampere/translate_program.cpp
    frontend/ampere/translate_program.h
    frontend/maxwell/control_flow.cpp
    frontend/maxwell/control_flow.h
    frontend/maxwell/decode.cpp
    frontend/maxwell/decode.h
    frontend/maxwell/indirect_branch_table_track.cpp
    frontend/maxwell/indirect_branch_table_track.h
    frontend/maxwell/instruction.h
    frontend/maxwell/location.h
    frontend/maxwell/opcodes.cpp
    frontend/maxwell/opcodes.h
    frontend/maxwell/structured_control_flow.cpp
    frontend/maxwell/structured_control_flow.h
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/stubs.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/move_pred_warp.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/float_double.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/int_logic_video.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/half_convert.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/memory_atomic.cpp
    ${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir/surface_texture.cpp
    frontend/maxwell/translate/impl/common_encoding.h
    frontend/maxwell/translate/impl/common_funcs.cpp
    frontend/maxwell/translate/impl/common_funcs.h
    frontend/maxwell/translate/impl/half_floating_point_helper.cpp
    frontend/maxwell/translate/impl/half_floating_point_helper.h
    frontend/maxwell/translate/impl/impl.cpp
    frontend/maxwell/translate/impl/impl.h
    frontend/maxwell/translate/impl/load_constant.h
    frontend/maxwell/translate/impl/logic_operation_three_input.cpp
    frontend/maxwell/translate/impl/video_helper.cpp
    frontend/maxwell/translate/impl/video_helper.h
    frontend/maxwell/translate/translate.cpp
    frontend/maxwell/translate/translate.h
    frontend/maxwell/translate_program.cpp
    frontend/maxwell/translate_program.h
    host_translate_info.h
    ir_opt/collect_shader_info_pass.cpp
    ir_opt/conditional_barrier_pass.cpp
    ir_opt/conditional_guards.h
    ir_opt/conditional_select_pass.cpp
    ir_opt/constant_propagation_pass.cpp
    ir_opt/dead_code_elimination_pass.cpp
    ir_opt/dual_vertex_pass.cpp
    ir_opt/geometry_compaction_pass.cpp
    ir_opt/global_memory_to_storage_buffer_pass.cpp
    ir_opt/identity_removal_pass.cpp
    ir_opt/layer_pass.cpp
    ir_opt/lower_fp16_to_fp32.cpp
    ir_opt/lower_fp64_to_fp32.cpp
    ir_opt/lower_int64_to_int32.cpp
    ir_opt/passes.h
    ir_opt/predicate_mask.h
    ir_opt/position_pass.cpp
    ir_opt/rescaling_pass.cpp
    ir_opt/ssa_rewrite_pass.cpp
    ir_opt/texture_pass.cpp
    ir_opt/value_numbering_pass.cpp
    ir_opt/vendor_workaround_pass.cpp
    ir_opt/verification_pass.cpp
    object_pool.h
    profile.h
    program_header.h
    runtime_info.h
    shader_info.h
    varying_state.h)

target_link_libraries(shader_recompiler PUBLIC common fmt::fmt sirit::sirit)

if (MSVC)
    target_compile_options(shader_recompiler PRIVATE
        /we4242
        /we4254
        /we4800
    )
else()
    target_compile_options(shader_recompiler PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wconversion>
        $<$<CXX_COMPILER_ID:Clang>:-fbracket-depth=1024>
        $<$<CXX_COMPILER_ID:AppleClang>:-fbracket-depth=1024>
    )
endif()

create_target_directory_groups(shader_recompiler)
