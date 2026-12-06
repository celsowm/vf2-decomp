/* Semantic recovery of the persistent damage tally and zero-selection damage path.
 * The original subroutine uses unsigned division by ten; the low nibble
 * wraps independently of the high nibble. This is not ordinary BCD addition. */
static vf2_status damage_tally(vf2_model2a *machine, vf2_i960_cpu *cpu,
                               uint64_t *count)
{
    uint32_t base;
    const uint32_t amount = cpu->registers[16];
    uint8_t old, next;
    vf2_status status = vf2_model2a_read_u32(machine, 0x50016cu, &base);
    if (status != VF2_OK) return status;
    if (base != 0x599000u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read(machine, base + 0x3001u, &old, 1u);
    if (status != VF2_OK) return status;
    next = (uint8_t)((old & 0xf0u) + ((amount / 10u) << 4u) +
                     (((old & 15u) + amount % 10u) & 15u));
    status = vf2_model2a_write(machine, 0x1d03001u, &next, 1u);
    if (status == VF2_OK) status = vf2_model2a_write(machine, 0x59c001u, &next, 1u);
    *count = 15u;
    return status;
}

static vf2_status apply_damage_zero_selection(vf2_model2a *machine, vf2_i960_cpu *cpu,
                                        uint64_t *count)
{
    const uint32_t defender = cpu->registers[23], attacker = cpu->registers[24];
    const uint32_t amount = cpu->registers[16];
    uint8_t bytes[2];
    uint32_t base, flags, hp_word, remaining, row, command;
    uint8_t fighter_type;
    int32_t hp;
    uint64_t tally_count;
    vf2_status status;
    /* The subtraction is signed; restrict damage to a proven 16-bit input. */
    if (amount > UINT16_MAX || cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES ||
        !((defender == 0x510980u && attacker == 0x512980u) ||
          (defender == 0x512980u && attacker == 0x510980u)))
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, 0x50016cu, &base);
    if (status != VF2_OK) return status;
    if (base != 0x599000u) return VF2_ERROR_UNSUPPORTED;
    /* Preflight the original event row before any writes or frame changes.
     * The supported ROM has zero commands for all eleven valid columns.
     * Nonzero selections still require the sound-call continuation. */
    if (amount > 40u) {
        if (machine->main_data == NULL) return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read(machine, defender + 0x1b1u, &fighter_type, 1u);
        if (status != VF2_OK) return status;
        if (fighter_type >= 11u) return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read_u32(machine, 0x0201e44cu + 14u * 4u, &row);
        if (status != VF2_OK) return status;
        if (row < 0x02000000u || row > 0x023fffd4u || (row & 3u) != 0u)
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read_u32(machine, row + (uint32_t)fighter_type * 4u, &command);
        if (status != VF2_OK) return status;
        if (command != 0u) return VF2_ERROR_UNSUPPORTED;
    }
    status = vf2_i960_cpu_enter_procedure(cpu, 0x18ac8u, 0x18a58u);
    if (status != VF2_OK) return status;
    status = damage_tally(machine, cpu, &tally_count);
    if (status == VF2_OK) status = vf2_i960_cpu_return_procedure(cpu, machine);
    if (status != VF2_OK) return status;
    bytes[0] = (uint8_t)amount; bytes[1] = (uint8_t)(amount >> 8u);
    status = vf2_model2a_write(machine, attacker + 0x1e20u, bytes, 2u);
    if (status == VF2_OK) status = vf2_model2a_read(machine, defender + 0x1acu, bytes, 2u);
    if (status != VF2_OK) return status;
    hp_word = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u);
    hp = (int32_t)hp_word - (hp_word >= 0x8000u ? 65536 : 0);
    hp -= (int32_t)amount;
    *count = tally_count + 9u;
    if (hp <= 0) {
        status = vf2_model2a_read_u32(machine, defender, &flags);
        if (status == VF2_OK) status = vf2_model2a_write_u32(machine, defender, flags | 32u);
        if (status != VF2_OK) return status;
        hp = 0;
        *count += 4u;
    }
    remaining = (uint32_t)hp;
    bytes[0] = (uint8_t)remaining; bytes[1] = (uint8_t)(remaining >> 8u);
    status = vf2_model2a_write(machine, defender + 0x1acu, bytes, 2u);
    /* High damage takes the zero-command table branch: five additional
     * instructions, and CMPobe 0,command leaves equality in AC. */
    if (amount > 40u) *count += 5u;
    cpu->compare_result = amount >= 40u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_GREATER;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~UINT32_C(7)) | (amount >= 40u ? 2u : 1u);
    return status;
}
