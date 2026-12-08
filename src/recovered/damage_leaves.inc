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

static vf2_status damage_preflight(vf2_model2a *machine, uint32_t defender,
                                  uint32_t attacker, uint32_t amount, uint32_t depth)
{
    uint32_t base, row, command;
    uint8_t fighter_type;
    vf2_status status;
    /* The subtraction is signed; restrict damage to a proven 16-bit input. */
    if (amount > UINT16_MAX || depth >= VF2_I960_MAX_LOCAL_FRAMES ||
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
    return VF2_OK;
}

static vf2_status apply_damage_zero_selection(vf2_model2a *machine, vf2_i960_cpu *cpu,
                                        uint64_t *count)
{
    const uint32_t defender = cpu->registers[23], attacker = cpu->registers[24];
    const uint32_t amount = cpu->registers[16];
    uint8_t bytes[2];
    uint32_t flags, hp_word, remaining;
    int32_t hp;
    uint64_t tally_count;
    vf2_status status;
    status = damage_preflight(machine, defender, attacker, amount, cpu->local_frame_depth);
    if (status != VF2_OK) return status;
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

/* Admit the entire continuation before the prefix writes its halfword. */
static vf2_status collision_gate_preflight(vf2_model2a *machine,
                                           const vf2_i960_cpu *cpu,
                                           uint32_t *raw)
{
    uint8_t gate[2];
    vf2_status status = vf2_model2a_read(machine, 0x500028u, gate, sizeof(gate));
    if (status != VF2_OK) return status;
    *raw = (uint32_t)gate[0] | ((uint32_t)gate[1] << 8u);
    if (*raw != 0u && *raw < 0x8000u) {
        if (cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES - 1u)
            return VF2_ERROR_UNSUPPORTED;
        return damage_preflight(machine, cpu->registers[24], cpu->registers[23],
                                cpu->registers[11], cpu->local_frame_depth + 1u);
    }
    return VF2_OK;
}

/* Collision tail: signed global gate, swap roles for the damage call,
 * restore the original roles and return from the enclosing procedure. */
static vf2_status collision_damage_tail_admitted(vf2_model2a *machine,
                                                vf2_i960_cpu *cpu,
                                                uint32_t raw, uint64_t *count)
{
    const uint32_t first = cpu->registers[23], second = cpu->registers[24];
    uint64_t damage_count;
    vf2_status status;
    cpu->compare_result = raw == 0u ? VF2_I960_COMPARE_EQUAL :
        raw >= 0x8000u ? VF2_I960_COMPARE_GREATER : VF2_I960_COMPARE_LESS;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~UINT32_C(7)) |
        (raw == 0u ? 2u : raw >= 0x8000u ? 1u : 4u);
    *count = 4u;
    if (raw == 0u || raw >= 0x8000u) return VF2_OK;
    cpu->registers[14] = raw;
    cpu->registers[15] = second;
    cpu->registers[23] = second;
    cpu->registers[24] = first;
    cpu->registers[16] = cpu->registers[11];
    status = vf2_i960_cpu_enter_procedure(cpu, 0x18a54u, 0x23090u);
    if (status != VF2_OK) return status;
    status = apply_damage_zero_selection(machine, cpu, &damage_count);
    if (status == VF2_OK) status = vf2_i960_cpu_return_procedure(cpu, machine);
    if (status != VF2_OK) return status;
    cpu->registers[15] = first;
    cpu->registers[23] = first;
    cpu->registers[24] = second;
    *count = 12u + damage_count;
    return VF2_OK;
}

static vf2_status collision_damage_tail(vf2_model2a *machine, vf2_i960_cpu *cpu,
                                       uint64_t *count)
{
    uint32_t raw;
    vf2_status status = collision_gate_preflight(machine, cpu, &raw);
    if (status != VF2_OK) return status;
    return collision_damage_tail_admitted(machine, cpu, raw, count);
}

/* 0x22dac..0x22dd0: store a scaled signed halfword, then join 0x23070.
 * The original unsigned arithmetic wraps before the low-halfword store. */
static vf2_status collision_scaled_damage_tail(vf2_model2a *machine,
                                              vf2_i960_cpu *cpu,
                                              uint64_t *count)
{
    const uint32_t defender = cpu->registers[24];
    const uint32_t scaled = ((cpu->registers[11] >> 1u) - 7u) * 2u;
    uint32_t raw, mode, value;
    uint8_t bytes[2];
    vf2_status status;
    if (defender != 0x510980u && defender != 0x512980u)
        return VF2_ERROR_UNSUPPORTED;
    status = collision_gate_preflight(machine, cpu, &raw);
    if (status != VF2_OK) return status;
    status = vf2_model2a_read_u32(machine, 0x500068u, &mode);
    if (status != VF2_OK) return status;
    value = (mode & 0x100000u) != 0u ? scaled << 1u : scaled;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8u);
    status = vf2_model2a_write(machine, defender + 0x5deu, bytes, sizeof(bytes));
    if (status != VF2_OK) return status;
    cpu->registers[3] = scaled;
    cpu->registers[14] = value;
    cpu->registers[15] = mode;
    status = collision_damage_tail_admitted(machine, cpu, raw, count);
    if (status == VF2_OK) *count += (mode & 0x100000u) != 0u ? 9u : 8u;
    return status;
}

/* The bit-22-set command selection path rejoins the scaled damage tail.
 * The table helper only reads ROM/RAM and uses ordinary CPU frames.
 * Stage it on a CPU copy so rejected selections cannot leak frame changes. */
static vf2_status collision_command_damage_tail(vf2_model2a *machine,
                                               vf2_i960_cpu *cpu,
                                               uint64_t *count)
{
    const uint32_t first = cpu->registers[23], second = cpu->registers[24];
    vf2_i960_cpu staged;
    uint32_t flags, raw;
    uint64_t child_count;
    vf2_status status;
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u)) ||
        cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES)
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, first + 0x1a4u, &flags);
    if (status != VF2_OK) return status;
    if ((flags & 0x400000u) == 0u) return VF2_ERROR_UNSUPPORTED;
    status = collision_gate_preflight(machine, cpu, &raw);
    if (status != VF2_OK) return status;
    staged = *cpu;
    staged.registers[15] = flags;
    staged.registers[16] = 5u;
    status = vf2_i960_cpu_enter_procedure(&staged, 0x230d4u, 0x22d9cu);
    if (status == VF2_OK) status = vf2_collision_table_leaf(machine, &staged);
    if (status != VF2_OK) return status;
    child_count = staged.executed_instructions - cpu->executed_instructions;
    /* The child already accounted for its instructions. */
    staged.executed_instructions -= child_count;
    staged.registers[14] = 0x0c010000u;
    staged.registers[15] = staged.registers[16] + staged.registers[14];
    status = vf2_model2a_write_u32(machine, second + 0x198u, staged.registers[15]);
    if (status != VF2_OK) return status;
    *cpu = staged;
    status = collision_scaled_damage_tail(machine, cpu, count);
    if (status == VF2_OK) *count += 7u + child_count;
    return status;
}

/* Join at 0x22e24: only the back edge to the argument-five path. */
static vf2_status collision_command_join(vf2_model2a *machine,
                                         vf2_i960_cpu *cpu, uint64_t *count)
{
    const uint32_t first = cpu->registers[23], second = cpu->registers[24];
    uint32_t flags1, flags2;
    vf2_i960_cpu staged;
    vf2_status status;
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u)))
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, first + 0x1a4u, &flags1);
    if (status != VF2_OK) return status;
    if ((flags1 & 0x400000u) == 0u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, second + 0x1a4u, &flags2);
    if (status != VF2_OK) return status;
    if ((flags2 & 0x810u) != 0x800u) return VF2_ERROR_UNSUPPORTED;
    staged = *cpu;
    staged.registers[15] = flags1;
    staged.registers[4] = flags2;
    status = collision_command_damage_tail(machine, &staged, count);
    if (status != VF2_OK) return status;
    *cpu = staged;
    *count += 5u;
    return VF2_OK;
}

/* The early exit decrements the enclosing collision counter modulo 2^32. */
static vf2_status collision_counter_exit(vf2_model2a *machine,
                                         vf2_i960_cpu *cpu, uint64_t *count)
{
    const uint32_t base = cpu->registers[23];
    uint32_t value;
    vf2_status status;
    if (base != 0x510980u && base != 0x512980u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, base + 0x1234u, &value);
    if (status != VF2_OK) return status;
    status = vf2_model2a_write_u32(machine, base + 0x1234u, value - 1u);
    if (status == VF2_OK) *count = 4u;
    return status;
}

/* Argument-four collision prefix: two read-only command selections, then
 * commit the fighter fields and stop at the next unrecovered call. */
static vf2_status collision_argument4_prefix(vf2_model2a *machine,
                                             vf2_i960_cpu *cpu)
{
    const uint32_t first = cpu->registers[23], second = cpu->registers[24];
    vf2_i960_cpu staged = *cpu;
    uint32_t flags, mode, flags700, scaled;
    uint8_t bytes[2];
    vf2_status status;
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u)) ||
        cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES)
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(machine, second + 0x1a4u, &flags);
    if (status == VF2_OK) status = vf2_model2a_read_u32(machine, 0x500068u, &mode);
    if (status == VF2_OK) status = vf2_model2a_read_u32(machine, second + 0x700u, &flags700);
    if (status != VF2_OK) return status;
    staged.registers[16] = 4u;
    status = vf2_i960_cpu_enter_procedure(&staged, 0x230d4u, 0x22e40u);
    if (status == VF2_OK) status = vf2_collision_table_leaf(machine, &staged);
    if (status != VF2_OK) return status;
    staged.registers[15] = flags;
    if ((flags & 16u) != 0u) staged.registers[16] = 0x2ceu;
    status = vf2_i960_cpu_enter_procedure(&staged, 0x23238u, 0x22e50u);
    if (status == VF2_OK) status = vf2_collision_adjust_command(machine, &staged);
    if (status != VF2_OK) return status;
    scaled = ((staged.registers[11] >> 1u) - 7u) * 2u;
    staged.registers[3] = scaled;
    staged.registers[14] = (mode & 0x100000u) != 0u ? scaled << 1u : scaled;
    staged.registers[15] = flags700 | 2u;
    staged.registers[17] = 17u;
    bytes[0] = (uint8_t)staged.registers[14];
    bytes[1] = (uint8_t)(staged.registers[14] >> 8u);
    status = vf2_model2a_write_u32(machine, second + 0x198u, staged.registers[16] + 0x0c000000u);
    if (status == VF2_OK) status = vf2_model2a_write(machine, second + 0x5deu, bytes, sizeof(bytes));
    if (status == VF2_OK) status = vf2_model2a_write_u32(machine, second + 0x700u, staged.registers[15]);
    if (status != VF2_OK) return status;
    staged.compare_result = (mode & 0x100000u) != 0u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE;
    staged.arithmetic_control = (staged.arithmetic_control & ~7u) | ((mode & 0x100000u) != 0u ? 2u : 0u);
    staged.ip = 0x22e90u;
    staged.executed_instructions += 19u + ((flags & 16u) != 0u ? 1u : 0u) +
        ((mode & 0x100000u) != 0u ? 1u : 0u);
    *cpu = staged;
    return VF2_OK;
}
