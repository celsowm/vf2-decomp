/* ROM-backed semantic helpers; ordinary procedure frames only. */
static vf2_status restore_fighter_position(vf2_model2a *machine, vf2_i960_cpu *cpu, uint32_t base,
                                           uint64_t *count)
{
    uint32_t flags, value;
    uint8_t mode;
    vf2_status status = vf2_model2a_read_u32(machine, base, &flags);
    if (status != VF2_OK) return status;
    *count = 8u;
    cpu->compare_result = (flags & 4u) != 0u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~UINT32_C(7)) | ((flags & 4u) != 0u ? 2u : 0u);
    if ((flags & 4u) == 0u) {
        status = vf2_model2a_read_u32(machine, base + 0x1f8u, &value);
        if (status == VF2_OK) status = vf2_model2a_write_u32(machine, base + 0x1cu, value);
        if (status == VF2_OK) status = vf2_model2a_read(machine, base + 0x840u, &mode, 1u);
        if (status != VF2_OK) return status;
        *count += 5u;
        cpu->compare_result = (mode & 1u) != 0u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE;
        cpu->arithmetic_control = (cpu->arithmetic_control & ~UINT32_C(7)) | ((mode & 1u) != 0u ? 2u : 0u);
        if ((mode & 1u) == 0u) {
            status = vf2_model2a_read_u32(machine, base + 0x1f4u, &value);
            if (status == VF2_OK) status = vf2_model2a_write_u32(machine, base + 0x18u, value);
            if (status == VF2_OK) status = vf2_model2a_read_u32(machine, base + 0x1fcu, &value);
            if (status == VF2_OK) status = vf2_model2a_write_u32(machine, base + 0x20u, value);
            if (status != VF2_OK) return status;
            *count += 4u;
        }
    }
    status = vf2_model2a_write_u32(machine, base, flags | 12u);
    if (status == VF2_OK) status = vf2_model2a_read_u32(machine, base + 0x1a4u, &value);
    if (status == VF2_OK) status = vf2_model2a_write_u32(machine, base + 0x1a4u, value | 16u);
    return status;
}

static vf2_status clear_fighter_field_if_due(vf2_model2a *machine, vf2_i960_cpu *cpu,
                                            uint32_t base, uint64_t *count)
{
    uint8_t left[2], right[2];
    uint32_t a, b, cc;
    vf2_status status = vf2_model2a_read(machine, base + 0x1aau, left, sizeof(left));
    if (status == VF2_OK) status = vf2_model2a_read(machine, base + 0x800u, right, sizeof(right));
    if (status != VF2_OK) return status;
    a = (uint32_t)left[0] | ((uint32_t)left[1] << 8u);
    b = (uint32_t)right[0] | ((uint32_t)right[1] << 8u);
    cc = a < b ? 4u : a == b ? 2u : 1u;
    cpu->compare_result = a < b ? VF2_I960_COMPARE_LESS : a == b ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_GREATER;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~UINT32_C(7)) | cc;
    *count = 4u;
    if (a >= b) {
        *count += 2u;
        status = vf2_model2a_write_u32(machine, base + 0x19cu, 0u);
    }
    return status;
}
