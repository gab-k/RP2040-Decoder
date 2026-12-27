//////////////////////////
//   RP2040-Decoder     //
// Gabriel Koppenstein  //
//      core0.c         //
//////////////////////////

#include "core0.h"

// Define pointer to CV array stored in flash memory, FLASH_TARGET_OFFSET is defined in CMakeLists.txt and depending on flash size,
// it gets stored in the highest address flash sector possible, to avoid interference with the program code.
// CMakelists.txt also checks for program code exceeding past the last sector. Just have to make sure the correct flash size is set in CMakeLists.txt
const uint8_t *CV_ARRAY_FLASH = (const uint8_t *) (XIP_BASE + FLASH_TARGET_OFFSET);

// level_table is used to store pwm levels for any output using PWM
uint16_t level_table[sizeof(uint32_t)*8] = {0};

// Volatile due to modification in gpio interrupt context 
volatile absolute_time_t falling_edge_time, rising_edge_time;

dcc_ring_buffer_t dcc_r_buf = {0};
absolute_time_t last_valid_packet_time;     // Used for the packet timeout, see check_packet_timeout()


static size_t next_ring_buffer_idx(size_t const idx) {
    return (idx + 1) % RING_BUFFER_PACKETS;
}

static bool get_next_packet(dcc_packet_t *const packet) {
    // Interrupts are disabled, because track_signal_fall() can overwrite the oldest packet at any time
    const uint32_t interrupt_status = save_and_disable_interrupts();
    const bool packet_available = dcc_r_buf.rd_idx != dcc_r_buf.wr_idx;
    if (packet_available) {
        *packet = dcc_r_buf.packets[dcc_r_buf.rd_idx];
        dcc_r_buf.rd_idx = next_ring_buffer_idx(dcc_r_buf.rd_idx);
    }
    restore_interrupts(interrupt_status);
    return packet_available;
}

static size_t get_flash_size() {
    // Function to read the flash size of the chip, used for debugging/testing purposes
    // Prepare TX and RX buffers for reading the JEDEC ID
    uint8_t tx_buf[4] = { FLASH_CMD_READ_JEDEC_ID, 0, 0, 0 }; // Send the 0x9F command
    uint8_t rx_buf[4] = { 0, 0, 0, 0 }; // RX buffer for the response
    size_t buf_size = sizeof(tx_buf);
    void * params[] = {tx_buf, rx_buf, &buf_size};
    int ret_val = flash_safe_execute(call_flash_do_cmd, params, FLASH_TIMEOUT_IN_MS);
    if (ret_val != PICO_OK){
        set_error(FLASH_SIZE_READBACK_FAILURE);
        return 0;
    }

    // The third byte of the response (rxbuf[3]) contains the log2 size (e.g., 0x18 for 16 MB)
    if (rx_buf[3] == 0) {
        set_error(FLASH_SIZE_READBACK_FAILURE);
        return 0;
    }

    // Calculate the actual size (2^size_code bytes)
    size_t flash_size = (1u<<rx_buf[3]);
    
    // Return the flash size in bytes
    return flash_size;
}

void hardfault_handler(void) {
    // Custom HardFault handler
    // Log hardfault
    LOG(1, "HARDFAULT @ core%u!\n", get_core_num());
    LOG(1, "Rebooting...\n")

    // Hardfault can't be recovered, trigger the watchdog to reset the system
    watchdog_reboot(0, 0, 1);
}

static void trigger_hardfault(void) {
    // Force a hardfault, used for debugging/testing purposes
    __asm volatile("UDF #0"); // Undefined instruction
}

static void call_flash_range_erase(void *param) {
    // This function will be called when it's safe to call flash_range_erase
    // Always erases one sector, see FLASH_SECTOR_SIZE
    // Flash can only be erased in sectors, which effectively sets all bits to 1
    // Flash can than be programmed by setting bits to 0
    // Extract the parameters
    uint32_t offset = ((uintptr_t*)param)[0];
    uint32_t byte_count = ((uintptr_t*)param)[1];
    // Check for offset alignment (Must be aligned to a 4096-byte flash sector) 
    // Check byte count (Must be a multiple of 4096 bytes (one sector))
    if ((offset % FLASH_SECTOR_SIZE != 0) || (byte_count % FLASH_SECTOR_SIZE !=0)) {
        set_error(FLASH_SAFE_EXECUTE_PROGRAM_FAILURE);
        return;
    }
    flash_range_erase(offset, byte_count);
}

static void call_flash_range_program(void *param) {
    // This function will be called when it's safe to call flash_range_program
    // Extract the parameters
    uint32_t offset = ((uintptr_t*)param)[0];
    uint32_t byte_count = ((uintptr_t*)param)[1];
    const uint8_t *data = (const uint8_t *)((uintptr_t*)param)[2];
    // Check for offset alignment (Must be aligned to a 256-byte flash page)
    // Check byte count (Must be a multiple of 256 bytes (one page))
    if ((offset % FLASH_PAGE_SIZE != 0) || (byte_count % FLASH_PAGE_SIZE != 0)) {
        set_error(FLASH_SAFE_EXECUTE_PROGRAM_FAILURE);
        return;
    }
    flash_range_program(offset, data, byte_count);
}

static void call_flash_do_cmd(void *param) {
    // This function will be called when it's safe to call flash_do_cmd
    // Cast void pointer to void pointer array
    void **params = (void **)param;
    // Extract the parameters
    uint8_t * tx_buf = (uint8_t *)params[0];
    uint8_t * rx_buf = (uint8_t *)params[1];
    uint8_t * size_ptr = (uint8_t *)params[2];
    flash_do_cmd(tx_buf, rx_buf, *size_ptr);
}

static bool save_cv_array(const uint8_t *const cv_array) {
    // Flash has to be erased before it can be written
    uintptr_t params_erase[] = {FLASH_TARGET_OFFSET, FLASH_SECTOR_SIZE};
    int ret_val = flash_safe_execute(call_flash_range_erase, params_erase, FLASH_TIMEOUT_IN_MS);
    if (ret_val != PICO_OK){
        set_error(FLASH_SAFE_EXECUTE_ERASE_FAILURE);
        return false;
    }
    uintptr_t params_program[] = {FLASH_TARGET_OFFSET, CV_ARRAY_SIZE, (uintptr_t)cv_array};
    ret_val = flash_safe_execute(call_flash_range_program, params_program, FLASH_TIMEOUT_IN_MS);
    if (ret_val != PICO_OK){
        set_error(FLASH_SAFE_EXECUTE_PROGRAM_FAILURE);
        return false;
    }
    return true;
}

static float measure_adc_average(uint const channel, uint32_t const n) {
    uint32_t sum = 0;
    adc_select_input(channel);
    adc_run(true);
    for (uint32_t i = 0; i < n; i++) {
        sum += adc_fifo_get_blocking();
    }
    adc_run(false);
    adc_fifo_drain();
    return (float) sum / (float) n;
}

static void adc_offset_adjustment(uint32_t const n) {
    // Measures constant adc offset and programs the offset into flash
    LOG(1, "ADC offset adjustment with %u iterations...\n", n);

    // Set PWM level to 0 just to be sure and wait until the motor stands still
    pwm_set_gpio_level(MOTOR_FWD_PIN, 0);
    pwm_set_gpio_level(MOTOR_REV_PIN, 0);
    busy_wait_ms(1000);
    const float offset_rev = measure_adc_average(REV_V_EMF_ADC_CHANNEL, n);
    busy_wait_ms(1000);
    const float offset_fwd = measure_adc_average(FWD_V_EMF_ADC_CHANNEL, n);

    long offset = lroundf((offset_fwd + offset_rev) / 2);
    // 255 is reserved, it triggers a new measurement on startup
    if (offset > ADC_OFFSET_MAX) offset = ADC_OFFSET_MAX;
    LOG(1, "ADC offset forward: %f, reverse: %f -> new value CV_172 = %ld\n", offset_fwd, offset_rev, offset);

    // Create temporary array -> change CV 172 in temp array -> erase flash -> write temp array to flash
    uint8_t CV_ARRAY_TEMP[CV_ARRAY_SIZE];
    memcpy(CV_ARRAY_TEMP, CV_ARRAY_FLASH, sizeof(CV_ARRAY_TEMP));
    CV_ARRAY_TEMP[CV_ADC_OFFSET] = offset;
    save_cv_array(CV_ARRAY_TEMP);
}

static void acknowledge() {
    // Acknowledge a CV rd/wr instruction by pulsing the motor in both directions
    const uint16_t max_level = get_motor_pwm_max_level();
    pwm_set_gpio_level(MOTOR_FWD_PIN, max_level);
    busy_wait_ms(3);
    pwm_set_gpio_level(MOTOR_FWD_PIN, 0);
    pwm_set_gpio_level(MOTOR_REV_PIN, max_level);
    busy_wait_ms(3);
    pwm_set_gpio_level(MOTOR_REV_PIN, 0);
}

static bool verify_cv_bit(uint16_t const cv_index, const bool bit_val, uint8_t const bit_pos) {
    const uint8_t mask = 0b00000001;
    return ((CV_ARRAY_FLASH[cv_index] >> bit_pos) & mask) == bit_val;
}

static bool write_cv_bit(uint16_t const cv_index, const bool bit_val, uint8_t const bit_pos) {
    // Writing CV_7 or CV_8 triggers special functions, this shall only be possible by writing the whole byte
    if (cv_index == CV_VERSION || cv_index == CV_MANUFACTURER) return false;

    uint8_t cv_data = CV_ARRAY_FLASH[cv_index];
    if (bit_val) cv_data |= 1 << bit_pos;
    else cv_data &= ~(1 << bit_pos);
    return write_cv_byte(cv_index, cv_data);
}

static bool verify_cv_byte(uint16_t const cv_index, uint8_t const cv_data) {
    return CV_ARRAY_FLASH[cv_index] == cv_data;
}

static bool save_cv_byte(uint16_t cv_index, uint8_t cv_data) {
    // Commands are repeated on the main track, don't write the same value to flash again
    if (CV_ARRAY_FLASH[cv_index] == cv_data) return true;
    uint8_t CV_ARRAY_TEMP[CV_ARRAY_SIZE];
    memcpy(CV_ARRAY_TEMP, CV_ARRAY_FLASH, sizeof(CV_ARRAY_TEMP));
    CV_ARRAY_TEMP[cv_index] = cv_data;
    return save_cv_array(CV_ARRAY_TEMP);
}

static bool save_short_address(uint8_t const address) {
    // All three CVs are changed in a single flash write
    uint8_t CV_ARRAY_TEMP[CV_ARRAY_SIZE];
    memcpy(CV_ARRAY_TEMP, CV_ARRAY_FLASH, sizeof(CV_ARRAY_TEMP));
    CV_ARRAY_TEMP[CV_PRIMARY_ADDRESS] = address;
    CV_ARRAY_TEMP[CV_CONFIGURATION] &= ~LONG_ADDRESS_ENABLED_MASK;
    CV_ARRAY_TEMP[CV_CONSIST_ADDRESS] = 0;
    return save_cv_array(CV_ARRAY_TEMP);
}

static void reset_cv_array_to_default(){
    // Reset all CVs to default (CV_ARRAY_DEFAULT)
    save_cv_array(CV_ARRAY_DEFAULT);
}

static bool write_cv_byte(uint16_t const cv_index, uint8_t const cv_data) {
    // There are some exceptions to writing CVs - e.g. writing to a read only CV is not valid - this gets handled here
    switch (cv_index) {
        case CV_PRIMARY_ADDRESS: //CV_1
            // CV_1 => Value = 0 is not allowed
            if (cv_data == 0 || cv_data > SHORT_ADDRESS_MAX) {
                break;
            }
            return save_short_address(cv_data);
        case CV_VERSION: //CV_7
            // Read only (CV_7 - Version no.)
            // ADC offset Adjustment is triggered when setting CV_7 = 7
            if (cv_data == 7) {
                LOG(1, "Triggered ADC offset adjustment via CV_7 = 7\n");
                adc_offset_adjustment(ADC_CALIBRATION_ITERATIONS);
            }
            break;
        case CV_MANUFACTURER: //CV_8
            // Read only (CV_8 - Manufacturer ID)
            // Reset all CVs to default (CV_ARRAY_DEFAULT) when setting CV_8 = 8)
            if (cv_data == 8) {
                LOG(1, "reset of flash triggered via CV_8 = 8\n");
                reset_cv_array_to_default();
            }
            break;
        case CV_LONG_ADDRESS_HIGH: // CV_17
            // CV_17 must have a value between 11000000->(192dec) and 11100111->(231dec) inclusive
            // CV_17 == 192 && CV_18 == 0 -> Address = 0 is also not valid and therefore shall not be set
            if ((cv_data < LONG_ADDRESS_FIRST_BYTE_MIN || cv_data > LONG_ADDRESS_FIRST_BYTE_MAX) ||
                (CV_ARRAY_FLASH[CV_LONG_ADDRESS_LOW] == 0 && cv_data == LONG_ADDRESS_FIRST_BYTE_MIN)) {
                break;
            }
            return save_cv_byte(cv_index, cv_data);
        case CV_LONG_ADDRESS_LOW: // CV_18
            if(CV_ARRAY_FLASH[CV_LONG_ADDRESS_HIGH] == LONG_ADDRESS_FIRST_BYTE_MIN && cv_data == 0){
                break;
            }
            return save_cv_byte(cv_index, cv_data);
        case CV_INDEX_HIGH: // CV_31 & CV_32 Index isn't implemented and shall not be set
            break;
        case CV_INDEX_LOW: // CV_31 & CV_32 Index isn't implemented and shall not be set
            break;
        case CV_V_MAX: // CV_5
        case CV_PID_TAU: // CV_48
        case CV_PID_SAMPLING_TIME: // CV_49
        case CV_EMF_ITERATIONS: // CV_61
        case CV_SPEED_HELPER_DELAY: // CV_175
            // Value = 0 is not allowed, the motor controller can't work with it
            if (cv_data == 0) break;
            return save_cv_byte(cv_index, cv_data);
        case CV_PID_KP_X1_SHIFT: // CV_60
            // Value = 255 is not allowed, there would be no speed range left for the second part of the k_p curve
            if (cv_data == 255) break;
            return save_cv_byte(cv_index, cv_data);
        default: // Regular CV write is carried out
            return save_cv_byte(cv_index, cv_data);
    }
    return false;
}

static uint16_t get_cv_index(const dcc_packet_t *const packet, size_t const instruction_start) {
    const uint16_t cv_index_ms_bits = packet->data[instruction_start] & 0b00000011;
    return packet->data[instruction_start + 1] + (cv_index_ms_bits << 8);
}

static bool execute_cv_instruction(const dcc_packet_t *const packet, size_t const instruction_start) {
    const uint8_t instruction_type = packet->data[instruction_start] & 0b00001100;
    const uint16_t cv_index = get_cv_index(packet, instruction_start);
    const uint8_t cv_data = packet->data[instruction_start + 2];
    // Only used by the bit instructions, cv_data = 111F-DBBB (F: write or verify, D: bit value, BBB: bit position)
    const bool bit_write = cv_data & 0b00010000;
    const bool bit_val = cv_data & 0b00001000;
    const uint8_t bit_pos = cv_data & 0b00000111;

    switch (instruction_type) {
        case CV_VERIFY_BYTE:
            return verify_cv_byte(cv_index, cv_data);
        case CV_WRITE_BYTE:
            return write_cv_byte(cv_index, cv_data);
        case CV_BIT_MANIPULATION:
            if (bit_write) return write_cv_bit(cv_index, bit_val, bit_pos);
            return verify_cv_bit(cv_index, bit_val, bit_pos);
        default:
            return false;
    }
}

static bool identical_packets(const dcc_packet_t *const a, const dcc_packet_t *const b) {
    return a->length == b->length && memcmp(a->data, b->data, a->length) == 0;
}

static void program_on_main_track(const dcc_packet_t *const packet, size_t const instruction_start) {
    static dcc_packet_t previous;       // Previous CV instruction for this decoder
    const bool received_twice = identical_packets(&previous, packet);
    previous = *packet;
    if (!received_twice) return;

    switch (get_cv_index(packet, instruction_start)) {
        // The locomotive could keep running without listening to its address anymore
        case CV_PRIMARY_ADDRESS:
        case CV_LONG_ADDRESS_HIGH:
        case CV_LONG_ADDRESS_LOW:
        case CV_CONFIGURATION:
        // ADC offset adjustment and reset to default
        case CV_VERSION:
        case CV_MANUFACTURER:
            return;
        default:
            // No acknowledgment, the pulse would disturb the running motor
            execute_cv_instruction(packet, instruction_start);
    }
}

static void program_mode(const dcc_packet_t *const packet) {
    // Only direct mode is supported, its packets are always 4 bytes long. Address-only, register and paged mode
    // packets are 3 bytes long and have a different meaning.
    if (packet->length != DIRECT_MODE_PACKET_LENGTH) {
        return;
    }
    // There is no address in service mode, the instruction starts with the first byte
    if (execute_cv_instruction(packet, 0)) acknowledge();
    busy_wait_ms(5);
}

static void set_outputs(uint32_t const functions_to_set_bitmask) {
    // Collect the outputs of all active functions for the current direction (one bit per GPIO)
    const direction_t dir = get_direction_of_speed_step(speed_step_target);
    const uint16_t first_index = (dir == DIRECTION_FORWARD) ? CV_FUNCTION_OUTPUTS_FORWARD : CV_FUNCTION_OUTPUTS_REVERSE;
    uint32_t active_outputs = 0;
    for (uint8_t function = 0; function < 32; function++) {
        if (functions_to_set_bitmask & (1u << function)) {
            active_outputs |= get_32bit_CV(first_index + CVS_PER_FUNCTION * function);
        }
    }

    // Regular outputs, only allowed GPIOs are changed
    const uint32_t pwm_outputs = get_32bit_CV(CV_PWM_ENABLE) & GPIO_ALLOWED_OUTPUTS;
    gpio_put_masked(GPIO_ALLOWED_OUTPUTS, active_outputs & ~pwm_outputs);

    // PWM outputs
    for (uint8_t gpio = 0; gpio < 32; gpio++) {
        const uint32_t gpio_mask = 1u << gpio;
        if (pwm_outputs & gpio_mask) {
            pwm_set_gpio_level(gpio, (active_outputs & gpio_mask) ? level_table[gpio] : 0);
        }
    }
}

static void update_active_functions(uint32_t new_function_bitmask, const uint8_t function_group, bool const direction_change) {
    // Update functions F0 - F31 when function command is received or in case of direction change
    static uint32_t active_functions;
    static uint32_t prev_active_func;

    // Outputs depend on direction, therefore on direction change outputs need to be set for the other direction.
    if (direction_change) {
        // In case of a direction change every output needs to be set according to configuration for the other direction
        set_outputs(active_functions);
    }
    else {
        // In case of a change in active functions only the function group corresponding to the instruction is considered for updating the outputs
        // First, check for changes
        new_function_bitmask &= ~(clr_bit_arr[function_group]); // Clear every bit except bits corresponding to group of functions
        active_functions &= clr_bit_arr[function_group];          // Clear bits corresponding to group of functions
        active_functions |= new_function_bitmask;               // Write bits corresponding to group of functions
        const uint32_t changes = active_functions ^ prev_active_func; // Checks for changes from previous state
        // When there is changes, set outputs accordingly
        if (changes) {
            set_outputs(active_functions);
        }
        // Update previously active function variable
        prev_active_func = active_functions;
    }
}

static bool error_detection(const dcc_packet_t *const packet) {
    // Bitwise XOR for all Bytes -> when result is: "0b00000000" error check is passed.
    uint8_t xor_byte = 0;
    for (size_t i = 0; i < packet->length; i++) {
        xor_byte = xor_byte ^ packet->data[i];
    }
    return (0 == xor_byte);
}

static bool is_long_address(const dcc_packet_t *const packet) {
    // Check for long address. Function returns true for long address, false for short address.
    if ((packet->data[0] >> 6) == 0b11) {
        return true;
    }
    return false;
}

static bool address_evaluation(const dcc_packet_t *const packet) {
    // First checks for idle message and then evaluates address of the received packet
    // Check for idle message
    if (packet->data[0] == IDLE_ADDRESS) {
        return false;
    }

    // Long/extended address decoder configuration (CV_29 Bit5)
    const bool long_address_enabled = CV_ARRAY_FLASH[CV_CONFIGURATION] & LONG_ADDRESS_ENABLED_MASK;
    uint16_t read_address;
    // Check if decoder is configured to receive long/extended address (CV_29 Bit5 set)
    if (long_address_enabled) {
        // Check DCC message for long address format
        if (is_long_address(packet)) {
            // DCC message received has long address format
            // start of transmission -> address_byte_1 -> address_byte_0 -> ... -> end of transmission
            const uint16_t address_byte_1 = packet->data[0] - LONG_ADDRESS_FIRST_BYTE_MIN;  // Remove long address identifier bits
            const uint16_t address_byte_0 = packet->data[1];
            read_address = (address_byte_1 << 8) + address_byte_0;
            const uint16_t long_address = get_16bit_CV(CV_LONG_ADDRESS_HIGH) & 0x3FFF;      // &Mask to remove long address identifier bits
            return (long_address == read_address);
        }
        else {
            // DCC message received does not have long address format
            return false;
        }
    }
    else {
        // Else decoder is configured to receive short address (CV_29 Bit5 not set)
        // Short address message:
        // start of transmission ->  address_byte_0 -> ... -> end of transmission
        read_address = packet->data[0];
        return CV_ARRAY_FLASH[CV_PRIMARY_ADDRESS] == read_address;
    }
}

static void instruction_evaluation(const dcc_packet_t *const packet) {
    // Evaluate the type of instruction
    // start of transmission -> address -> command_byte -> (data bytes) -> error detection byte -> end of transmission
    // The position of command bytes depend on whether the address is long or not
    const size_t address_length = is_long_address(packet) ? 2 : 1;
    // Address, at least one command byte and the error detection byte are required
    if (packet->length < address_length + 2) {
        return;
    }
    const uint8_t command_byte = packet->data[address_length];
    // The error detection byte must not be used as data for instructions with a length of 2 bytes
    const bool has_data_byte = packet->length >= address_length + 3;
    const uint8_t data_byte = has_data_byte ? packet->data[address_length + 1] : 0;

    if (command_byte == CMD_SPEED_128_STEPS) {
        // 0011-1111 (128 Speed Step Control) - 2 Byte length
        if (!has_data_byte) {
            return;
        }
        // Check for direction change
        const bool direction_changed = get_direction_of_speed_step(data_byte) !=
                                       get_direction_of_speed_step(speed_step_target);
        speed_step_target = data_byte;
        // In case of a direction change, functions need to be updated because functions depend on direction
        if (direction_changed) {
            update_active_functions(0, 0, true);  // Bitmask and function group are ignored
        }
    }

    else if (command_byte >> 6 == 0b10) {
        // 10XX-XXXX (Function Group Instruction)
        switch (command_byte >> 4) {
            case 0b1011:    // 1011-XXXX: F8-F5
                update_active_functions((command_byte << 5), FUNCTION_GROUP_F5_F8, false);
                break;
            case 0b1010:    // 1010-XXXX: F12-F9
                update_active_functions((command_byte << 9), FUNCTION_GROUP_F9_F12, false);
                break;
            default: {      // 100X-XXXX: F0, F4-F1
                const uint8_t f0 = (command_byte >> 4) & 0b1;
                const uint8_t f1_to_f4 = command_byte & 0b1111;
                update_active_functions((f1_to_f4 << 1) | f0, FUNCTION_GROUP_F0_F4, false);
                break;
            }
        }
    }

    else if (command_byte >> 5 == 0b110) {
        // Feature Expansion Instruction 110X-XXXX - 2 Byte length for all supported instructions
        if (!has_data_byte) {
            return;
        }
        switch (command_byte) {
            case CMD_F13_F20:
                update_active_functions((data_byte << 13), FUNCTION_GROUP_F13_F20, false);
                break;
            case CMD_F21_F28:
                update_active_functions((data_byte << 21), FUNCTION_GROUP_F21_F28, false);
                break;
            case CMD_F29_F36:   // Only F29-F31 are supported
                update_active_functions(((uint32_t) data_byte << 29), FUNCTION_GROUP_F29_F31, false);
                break;
            default:
                break;
        }
    }

    else if (command_byte >> 4 == 0b1110) {
        // CV Access Instruction 1110-GGVV VVVV-VVVV DDDD-DDDD - 3 Byte length
        if (packet->length == address_length + 4) {
            program_on_main_track(packet, address_length);
        }
    }
}

static void emergency_stop() {
    // The emergency stop speed step also contains the direction (1 for reverse / 129 for forward),
    // for details see get_direction_of_speed_step() comment in "shared.h"
    const direction_t dir = get_direction_of_speed_step(speed_step_target);
    speed_step_target = (dir == DIRECTION_FORWARD) ? SPEED_STEP_FORWARD_EMERGENCY_STOP : SPEED_STEP_REVERSE_EMERGENCY_STOP;
}

static void check_packet_timeout() {
    const uint8_t timeout_in_s = CV_ARRAY_FLASH[CV_PACKET_TIMEOUT];
    if (timeout_in_s == 0) return;
    if (absolute_time_diff_us(last_valid_packet_time, get_absolute_time()) > timeout_in_s * 1000000) emergency_stop();
}

static bool reset_message_check(const dcc_packet_t *const packet) {
    // Check for reset message - When reset message is found, stop the motor and disable all functions.
    if (packet->length == 3 && packet->data[0] == 0b00000000 && packet->data[1] == 0b00000000) {
        emergency_stop();
        update_active_functions(0, FUNCTION_GROUP_ALL, false);
        return true;
    }
    return false;
}

static bool receive_bit(bool const bit, dcc_packet_t *const packet) {
    static receiver_state_t state = WAIT_FOR_PREAMBLE;
    static uint32_t ones_in_a_row;
    static uint8_t byte;
    static uint8_t bits_in_byte;

    // Always counted, so that the next preamble is also found after a broken packet
    const bool preamble_end = !bit && ones_in_a_row >= DCC_PREAMBLE_MIN_BITS;
    ones_in_a_row = bit ? ones_in_a_row + 1 : 0;

    switch (state) {
        case WAIT_FOR_PREAMBLE:
            if (preamble_end) {
                packet->length = 0;
                state = RECEIVE_BYTE;
            }
            return false;

        case RECEIVE_BYTE:
            byte = byte << 1 | bit;
            bits_in_byte++;
            if (bits_in_byte == 8) {
                packet->data[packet->length] = byte;
                packet->length++;
                bits_in_byte = 0;
                state = RECEIVE_BYTE_END;
            }
            return false;

        case RECEIVE_BYTE_END:
            if (bit) {
                // Packet end
                state = WAIT_FOR_PREAMBLE;
                return packet->length >= DCC_PACKET_MIN_BYTES;
            }
            // Another byte follows, ignore the packet when it is too long
            state = packet->length < DCC_PACKET_MAX_BYTES ? RECEIVE_BYTE : WAIT_FOR_PREAMBLE;
            return false;
    }
    return false;
}

static bool service_mode_evaluation(const dcc_packet_t *const packet) {
    // Handles reset packets and service mode packets, returns false for packets which belong to operations mode
    static bool allowed;                // A reset packet was received, service mode packets may follow
    static bool ignore_service_packets; // Service mode was entered, operations mode has not been resumed yet
    static bool executed;               // The current sequence of identical packets was already executed
    static dcc_packet_t previous;       // Previous service mode packet, length == 0 when there is none
    static absolute_time_t last_packet_time;

    // Service mode ends when no reset or service mode packet was received for some time
    if (allowed && absolute_time_diff_us(last_packet_time, get_absolute_time()) > SERVICE_MODE_TIMEOUT_IN_US) {
        allowed = false;
    }

    if (reset_message_check(packet)) {
        allowed = true;
        previous.length = 0;
        last_packet_time = get_absolute_time();
        return true;
    }

    const uint8_t address = packet->data[0];
    if (address < SERVICE_MODE_ADDRESS_MIN || address > SERVICE_MODE_ADDRESS_MAX) {
        // Any other valid packet ends service mode
        allowed = false;
        ignore_service_packets = false;
        return false;
    }

    if (!allowed) {
        // Either a regular packet for a short address from 112 to 127 or a leftover service mode packet
        return ignore_service_packets;
    }

    ignore_service_packets = true;
    if (!identical_packets(&previous, packet)) {
        previous = *packet;
        executed = false;
    }
    else if (!executed) {
        // Execute once, as soon as two identical packets were received in a row
        executed = true;
        program_mode(packet);
    }
    // Take the time after execution, no packets are received while writing to flash
    last_packet_time = get_absolute_time();
    return true;
}

static void evaluate_packet(dcc_packet_t * packet) {
    // DCC packet evaluation
    // Check for errors
    if (!error_detection(packet)) {
        return;
    }
    last_valid_packet_time = get_absolute_time();
    // Service mode has priority, as its packets look like packets for the short addresses 112 to 127
    if (service_mode_evaluation(packet)) {
        return;
    }
    // Check for matching address
    if (address_evaluation(packet)) {
        instruction_evaluation(packet);
    }
}

static void gpio_irq_cb(uint gpio, uint32_t events) {
    absolute_time_t start_time = get_absolute_time();
    // Check for rising edge on DCC input pin
    if ((events & GPIO_IRQ_EDGE_RISE) && (gpio == DCC_INPUT_PIN)) {
        track_signal_rise(gpio, events);
    }
    // Check for falling edge on DCC input pin
    else if ((events & GPIO_IRQ_EDGE_FALL) && (gpio == DCC_INPUT_PIN)) {
        track_signal_fall(gpio, events);
    }
    absolute_time_t end_time = get_absolute_time();
    if (absolute_time_diff_us(start_time, end_time) > 20) {
        LOG(1, "Time gpio_irq_cb: %lld us\n", absolute_time_diff_us(start_time, end_time));
    }
    
}

static void track_signal_rise() {
    // DCC-Signal pin rising edge. Write current time to rising_edge_time
    rising_edge_time = get_absolute_time();
}

static void track_signal_fall() {
    // DCC-Signal pin falling edge. Write current time to falling_edge_time
    falling_edge_time = get_absolute_time();
    // Time difference is equal to the time the signal was in a logical high state
    const int64_t time_logical_high = absolute_time_diff_us(rising_edge_time, falling_edge_time);
    // A short logical high is a 1 bit, a long one is a 0 bit
    const bool bit = time_logical_high <= DCC_ONE_BIT_MAX_US;
    // The packet is put together in the free slot of the ring buffer
    if (receive_bit(bit, &dcc_r_buf.packets[dcc_r_buf.wr_idx])) {
        dcc_r_buf.wr_idx = next_ring_buffer_idx(dcc_r_buf.wr_idx);
        // Buffer is full -> drop the oldest packet
        if (dcc_r_buf.wr_idx == dcc_r_buf.rd_idx) dcc_r_buf.rd_idx = next_ring_buffer_idx(dcc_r_buf.rd_idx);
    }
}

static void init_outputs() {
    LOG(1, "Initializing Outputs...\n");
    gpio_init_mask(GPIO_ALLOWED_OUTPUTS);
    gpio_set_dir_out_masked(GPIO_ALLOWED_OUTPUTS);  // Note: This might also disable UART on GPIO0 & GPIO1
    const uint32_t pwm_enabled_outputs = get_32bit_CV(CV_PWM_ENABLE) & GPIO_ALLOWED_OUTPUTS;
    uint32_t mask = 1;
    for (uint8_t i = 0; i < sizeof(uint32_t)*8; ++i) {
        if (pwm_enabled_outputs & mask) {
            const uint32_t slice = pwm_gpio_to_slice_num(i);
            const uint32_t channel = pwm_gpio_to_channel(i);   // Channel A = "0"; Channel B = "1"
            const uint16_t wrap = get_16bit_CV(CV_PWM_WRAP + CVS_PER_PWM_SLICE * slice);
            const uint16_t level = get_16bit_CV(CV_PWM_LEVEL + CVS_PER_PWM_SLICE * slice + 2 * channel);
            const uint8_t clock_divider = CV_ARRAY_FLASH[CV_PWM_CLOCK_DIVIDER + CVS_PER_PWM_SLICE * slice] + 1;
            gpio_set_function(i, GPIO_FUNC_PWM);
            pwm_set_wrap(slice, wrap);
            pwm_set_gpio_level(i, 0);
            level_table[i] = level;
            pwm_set_clkdiv_int_frac(slice, clock_divider, 0);
            pwm_set_enabled(slice, true);
            LOG(1, "Set GPIO pin: %u as PWM output; PWM slice: %u; PWM channel: %u; Duty cycle: %f; Clock divider: %u\n", i, slice, channel, (float) level/wrap, clock_divider);
        }
        mask <<= 1;
    }
}

static void update_watchdog() {
    if (motor_control_ran) {
        motor_control_ran = false;
        watchdog_update();
    }
}

static void check_factory_condition() {
    // Check for flash factory setting and set CV_FLASH_ARRAY to default values when factory condition ("0xFF") is found.
    if (CV_ARRAY_FLASH[CV_FACTORY_CONDITION] == 0xFF) {
        LOG(1, "Detected flash memory factory condidition (CV_65 == %u), resetting all CVs to default values...\n", CV_ARRAY_FLASH[CV_FACTORY_CONDITION]);
        reset_cv_array_to_default();
    }
}

static void check_adc_offset() {
    // Check for existing ADC offset setup
    if (CV_ARRAY_FLASH[CV_ADC_OFFSET] == 0xFF) {
        LOG(1, "Detected ADC offset factory condidition (CV_172 == %u), running offset adjustment measurement function...\n", CV_ARRAY_FLASH[CV_ADC_OFFSET]);
        adc_offset_adjustment(ADC_CALIBRATION_ITERATIONS);
    }
}

static void init_motor_pwm(uint8_t const gpio) {
    // Motor PWM initialization
    LOG(2, "Initializing Motor PWM on GPIO pin: %u...\n", gpio);
    // Set GPIO pin to PWM functionality
    gpio_set_function(gpio, GPIO_FUNC_PWM);
    // The counter runs from 0 to wrap_counter, so max_level keeps the output on for the entire PWM cycle
    const uint16_t max_level = get_motor_pwm_max_level();
    const uint16_t wrap_counter = max_level - 1;
    const uint32_t slice_num = pwm_gpio_to_slice_num(gpio);
    pwm_set_clkdiv_int_frac(slice_num, CV_ARRAY_FLASH[CV_MOTOR_PWM_CLOCK_DIVIDER], 0);
    pwm_set_wrap(slice_num, wrap_counter);
    // Set initial level to 0
    pwm_set_gpio_level(gpio, 0);
    // Enable PWM
    pwm_set_enabled(slice_num, true);
    LOG(2, "Initialized motor PWM on pin: %u; wrap_counter %u; clkdiv %d;\n", gpio, wrap_counter, CV_ARRAY_FLASH[CV_MOTOR_PWM_CLOCK_DIVIDER]);
}

static void init_adc() {
    LOG(1, "Initializing ADC...\n")
    // Initialize ADC
    adc_init();
    // Set ADC GPIO pins to ADC functionality
    adc_gpio_init(FWD_V_EMF_ADC_PIN);
    adc_gpio_init(REV_V_EMF_ADC_PIN);
    // Configure ADC FIFO
    adc_fifo_setup(true, false, 0, false, false);
    LOG(1, "ADC initialization done!\n")
}

static void init_digital_input() {
    LOG(1, "Initializing DCC input pin...\n");
    gpio_init(DCC_INPUT_PIN);
    gpio_set_dir(DCC_INPUT_PIN, GPIO_IN);
    gpio_pull_up(DCC_INPUT_PIN);
    LOG(1, "DCC input pin initialization done!\n");
}

static void wait_for_stdio_input() {
    while (true) {
        //watchdog_update();
        // Send a message to the user asking them to acknowledge it by sending a reply
        LOG(1, "Send any character to continue.\n");
        // Wait for a character
        int received_char = getchar_timeout_us(1e6);
        if ((received_char != PICO_ERROR_TIMEOUT) && (received_char > 0)) {
            // If a character is received, exit the function
            LOG(1, "Character '%c' received. Continuing...\n", (char)received_char);
            return;
        }
        // If no character is received, retry...
    }
}

int main() {
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, hardfault_handler);

    // Run at 48 MHz instead of 125 MHz to reduce the current consumption, this also switches the system PLL off
    set_sys_clock_48mhz();

    #ifdef RP2040_DECODER_DEFAULT_LED_PIN
        // Initialize LED GPIO pin
        gpio_init(RP2040_DECODER_DEFAULT_LED_PIN);
        gpio_set_dir(RP2040_DECODER_DEFAULT_LED_PIN, GPIO_OUT);
        // Blink LED once for 200ms to indicate startup
        gpio_put(RP2040_DECODER_DEFAULT_LED_PIN, 1);
        busy_wait_ms(200);
        gpio_put(RP2040_DECODER_DEFAULT_LED_PIN, 0);
        busy_wait_ms(200);
    #endif
    
    // Initialize stdio when logging is enabled
    #if (LOGLEVEL > 0) && (STDIO_UART_ENABLED || STDIO_USB_ENABLED)
        if(stdio_init_all() != true){
            set_error(STDIO_INIT_FAILURE);
        }
        // When LOG_WAIT == 1 wait for user input before continuing. User input can be any character.
        #if (LOG_WAIT == 1)
            wait_for_stdio_input();
            printf("%u", STDIO_UART_ENABLED);
        #endif
    #endif

    LOG(1, "core0 Initialization...\n");
    
    // Check for reboot by watchdog and set error when true
    if (watchdog_caused_reboot()) {
        LOG(1, "Reboot by watchdog detected!\n");
        set_error(REBOOT_BY_WATCHDOG);
    }

    // Launch core1. Flash can only be written once core1 is ready to pause during the write (flash_safe_execute)
    multicore_launch_core1(core1_entry);

    // Wait for core1 to call flash_safe_execute_core_init() and set the flash_safe_execute_core_init_done flag
    LOG(1, "Waiting for flash_safe_execute_core_init_done flag...\n");
    while (!flash_safe_execute_core_init_done) {
        tight_loop_contents();
    }
    
    // Write default CVs on first boot. This must be done first, because the CVs are used for everything below.
    check_factory_condition();

    // Initialize Motor PWM pins
    init_motor_pwm(MOTOR_FWD_PIN);
    init_motor_pwm(MOTOR_REV_PIN);

    // Initialize outputs
    init_outputs();

    // Initialize ADC
    init_adc();

    // Measure the ADC offset on first boot. The motor PWM must already be initialized, so that the motor is off
    check_adc_offset();

    // CVs are ready, core1 can start controlling the motor
    cv_setup_check_done = true;

    // Initialize digital inputs and track signal irq
    init_digital_input();

    LOG(1, "core0 initialization done!\n");

    // Register GPIO IRQ callback
    gpio_set_irq_callback(gpio_irq_cb);
    // Enable IRQ
    gpio_set_irq_enabled(DCC_INPUT_PIN, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
    irq_set_enabled(IO_IRQ_BANK0, true);
    
    // Enable the watchdog, requiring the watchdog to be updated every WATCHDOG_TIMER_IN_MS milliseconds or the chip will reboot
    // second arg is pause on debug which means the watchdog will pause when stepping through code
    watchdog_enable(WATCHDOG_TIMER_IN_MS, 1);
    
    // Endless loop
    while (true) {
        // Check for new messages in ring buffer
        dcc_packet_t packet;
        if (get_next_packet(&packet)) {
            absolute_time_t start_time = get_absolute_time();
            evaluate_packet(&packet);
            absolute_time_t end_time = get_absolute_time();
            if (absolute_time_diff_us(start_time, end_time) > 40) {
                LOG(1, "Time to evaluate message: %lld us\n", absolute_time_diff_us(start_time, end_time));
            }
        }
        check_packet_timeout();
        update_watchdog();
        // Sleep until the next interrupt (DCC signal or timer). If one occurred during this loop, this returns immediately.
        __wfe();
    }
}