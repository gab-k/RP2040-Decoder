/*!
 *
 * \file core0.h
 * Used exclusively by core0
 *
 */
#pragma once

#include "shared.h"
#include "CV.h"

/**
 * @def DCC_PREAMBLE_MIN_BITS
 * @brief A packet starts after at least this many 1 bits (NMRA S-9.2).
 */
#define DCC_PREAMBLE_MIN_BITS 10
/**
 * @def DCC_PACKET_MIN_BYTES
 * @brief Length of the shortest DCC packet including the error detection byte, shorter ones are ignored.
 */
#define DCC_PACKET_MIN_BYTES 3
/**
 * @def DCC_PACKET_MAX_BYTES
 * @brief Length of the longest DCC packet including the error detection byte (NMRA S-9.2.1), longer ones are ignored.
 */
#define DCC_PACKET_MAX_BYTES 6

/**
 * @def RING_BUFFER_PACKETS
 * @brief Number of slots in the DCC ring buffer. One slot always stays free, so RING_BUFFER_PACKETS - 1 packets can wait.
 *        When more packets arrive, the oldest ones are dropped.
 */
#define RING_BUFFER_PACKETS 8

/**
 * @def FLASH_CMD_READ_JEDEC_ID
 * @brief Constant value of 0x9F used as a JEDEC ID read command for reading the JEDEC ID of a winbond flash memory chip
 */
#define FLASH_CMD_READ_JEDEC_ID 0x9F
/**
 * @def FLASH_TIMEOUT_IN_MS
 * @brief Timeout value for flash access
 */
#define FLASH_TIMEOUT_IN_MS 500

/**
 * @def ADC_CALIBRATION_ITERATIONS
 * @brief Iterations for measuring adc offset
 */
#define ADC_CALIBRATION_ITERATIONS 8192

/**
 * @def ADC_OFFSET_MAX
 * @brief Highest valid ADC offset (CV_172), 255 triggers a new measurement on startup.
 */
#define ADC_OFFSET_MAX 254

/**
 * @def WATCHDOG_TIMER_IN_MS
 * @brief Watchdog timer setting, watchdog update needs to be called every WATCHDOG_TIMER_IN_MS milliseconds, otherwise decoder resets itself.
 *        Must be longer than an ADC offset adjustment, which takes about 2 seconds. See update_watchdog().
 */
#define WATCHDOG_TIMER_IN_MS 5000

/**
 * @def SERVICE_MODE_TIMEOUT_IN_US
 * @brief Service mode ends when no reset or service mode packet is received for this time (NMRA S-9.2.3 Section C).
 */
#define SERVICE_MODE_TIMEOUT_IN_US 20000

/**
 * @def DIRECT_MODE_PACKET_LENGTH
 * @brief Length of a direct mode packet in bytes, including the error detection byte (NMRA S-9.2.3 Section E).
 */
#define DIRECT_MODE_PACKET_LENGTH 4

/**
 * @brief Command bytes of the supported 2 byte long instructions (NMRA S-9.2.1 Section 2.3).
 */
enum {
        CMD_SPEED_128_STEPS = 0b00111111,
        CMD_F13_F20         = 0b11011110,
        CMD_F21_F28         = 0b11011111,
        CMD_F29_F36         = 0b11011000,
};

/**
 * @brief CV instruction types, bits 2 and 3 of the first byte. They are the same on the programming track
 * (NMRA S-9.2.3 Section E) and on the main track (NMRA S-9.2.1 Section 2.3.7.3).
 */
enum {
        CV_VERIFY_BYTE      = 0b00000100,
        CV_BIT_MANIPULATION = 0b00001000,   // Verify or write a single bit
        CV_WRITE_BYTE       = 0b00001100,
};

/**
 * @def DCC_ONE_BIT_MAX_US
 * @brief Longest logical high in microseconds which is received as a 1 bit, anything longer is a 0 bit.
 */
#define DCC_ONE_BIT_MAX_US 87

/**
 * @brief Values of the first packet byte (NMRA S-9.2.1 Section 2.3, S-9.2.3 Section C).
 *
 * A first byte from 112 to 127 is a regular short address in operations mode.
 */
enum {
        SHORT_ADDRESS_MAX           = 127,
        SERVICE_MODE_ADDRESS_MIN    = 112,
        SERVICE_MODE_ADDRESS_MAX    = 127,
        LONG_ADDRESS_FIRST_BYTE_MIN = 192,  // 0b11000000, the upper two bits mark a long address
        LONG_ADDRESS_FIRST_BYTE_MAX = 231,
        IDLE_ADDRESS                = 255,
};

/**
 * @def LONG_ADDRESS_ENABLED_MASK
 * @brief Bit 5 of CV_29, set when the long address (CV_17 and CV_18) is used instead of the short address (CV_1).
 */
#define LONG_ADDRESS_ENABLED_MASK 0b00100000

/**
 * @brief Functions are received in groups, each group has its own instruction.
 */
enum {
        FUNCTION_GROUP_F0_F4,
        FUNCTION_GROUP_F5_F8,
        FUNCTION_GROUP_F9_F12,
        FUNCTION_GROUP_F13_F20,
        FUNCTION_GROUP_F21_F28,
        FUNCTION_GROUP_F29_F31,
        FUNCTION_GROUP_ALL,     // Not a DCC group, used for reset
};

/*!
 * \brief Bitmasks used for clearing bits corresponding to function blocks
 *
 */
const uint32_t clr_bit_arr[7] = {
        [FUNCTION_GROUP_F0_F4]    = 0b11111111111111111111111111100000, // Clear Bits 0-4 (F0-F4)
        [FUNCTION_GROUP_F5_F8]    = 0b11111111111111111111111000011111, // Clear Bits 5-8 (F5-F8)
        [FUNCTION_GROUP_F9_F12]   = 0b11111111111111111110000111111111, // Clear Bits 9-12 (F9-F12)
        [FUNCTION_GROUP_F13_F20]  = 0b11111111111000000001111111111111, // Clear Bits 13-20 (F13-F20)
        [FUNCTION_GROUP_F21_F28]  = 0b11100000000111111111111111111111, // Clear Bits 21-28 (F21-F28)
        [FUNCTION_GROUP_F29_F31]  = 0b00011111111111111111111111111111, // Clear Bits 29-31 (F29-F31)
        [FUNCTION_GROUP_ALL]      = 0,                                  // Clear Bits 0-31 (F0-F31)
};


/**
 * @brief Structure representing a DCC packet.
 * 
 * This structure is used to store the data and length of a DCC packet.
 * 
 * @typedef dcc_packet_t
 * @struct dcc_packet_t
 * 
 * @param data An array of bytes representing the DCC packet data.
 * @param length The length of the DCC packet data.
 */
typedef struct dcc_packet_t {
        /*! Bytes in transmission order: data[0] is the (first) address byte, data[length - 1] is the error detection byte. */
        uint8_t data[DCC_PACKET_MAX_BYTES];
        /*! The length of the DCC packet data. */
        size_t length;
}dcc_packet_t;

/**
 * @brief Structure representing a ring buffer for DCC packets.
 * 
 * This structure is used to manage a ring buffer that stores DCC packets.
 * It contains an array of packets and indices for writing and reading.
 * 
 * @typedef dcc_ring_buffer_t
 * @struct dcc_ring_buffer_t
 */
typedef struct dcc_ring_buffer_t {
        /*! Array of DCC packets stored in the ring buffer. */
        dcc_packet_t packets[RING_BUFFER_PACKETS];
        /*! Index for the next write operation in the ring buffer. */
        volatile size_t wr_idx;
        /*! Index for the next read operation in the ring buffer. */
        volatile size_t rd_idx;
} dcc_ring_buffer_t;



/**
 * @brief Returns the index following idx in the ring buffer, 0 follows after the last one.
 */
static size_t next_ring_buffer_idx(size_t idx);

/**
 * @brief Takes the oldest packet out of the ring buffer.
 *
 * @param packet The packet is copied to this address.
 * @return false when there is no packet.
 */
static bool get_next_packet(dcc_packet_t *packet);

/*!
 * \brief Function for erasing a sector of flash memory.
 *
 * This function erases a specified range of flash memory sectors.
 *
 * \param param Pointer to parameters.
 *              - First parameter: Offset into flash, in bytes. Must be aligned to a 4096-byte flash sector.
 *              - Second parameter: Number of bytes to be erased. Must be a multiple of 4096 bytes (one sector).
 */
static void call_flash_range_erase(void *param);

/*!
 * \brief Function for programming a range of flash memory
 *
 * This function programs a specified range of flash memory with the provided data.
 *
 * \param param Pointer to parameters
 *              - First parameter: The Flash address of the first byte to be programmed. Must be aligned to a 256-byte flash page.
 *              - Second parameter: The number of bytes to program. Must be a multiple of 256 bytes (one page).
 *              - Third parameter: Pointer to the data to program into flash.
 */
static void call_flash_range_program(void *param);

/*!
 * \brief Function for executing a flash command via QSPI
 *
 * \param param Pointer to parameters
 *              First parameter is the pointer to a byte buffer which will be transmitted to the flash
 *              Second parameter is the pointer to a byte buffer where data received from the flash will be written.
 *              Third parameter is the length in bytes of any of the two buffers (same size).
 */
static void call_flash_do_cmd(void *param);

/*!
 * \brief Measures an ADC channel several times and returns the average.
 *
 * \param channel ADC input channel
 * \param n Number of measurements
 */
static float measure_adc_average(uint channel, uint32_t n);

/*!
 * \brief Measures ADC offset and saves the offset value to flash memory.
 * 
 * This function performs a series of ADC measurements to determine the offset
 * and then stores this offset value in the flash memory for future use.
 *
 * \param n The number of measurements to be performed to calculate the offset.
 */
static void adc_offset_adjustment(uint32_t n);

/*!
 * \brief Function for acknowledging a CV write or CV verify instruction
 *
 * Acknowledgement works by creating a spike in current consumption, normally realized by running the motor in alternating directions.
 * This current increase is detected by the command station.
 * 
 * \note Refers to NMRA S-9.2.3 Section D and RCN-216 Section 3
 */
static void acknowledge();

/*!
 * \brief Replaces all CVs in flash. Sets an error when this fails.
 *
 * \param cv_array New values of all CVs (CV_ARRAY_SIZE bytes)
 * \return true when all CVs were written
 */
static bool save_cv_array(const uint8_t *cv_array);

/*!
 * \brief Function for verifying a single bit of a CV
 * \param cv_index Index of the CV, which is the CV number minus 1
 * \param bit_val Value of bit to be verified
 * \param bit_pos Position of bit to be verified
 * \return true when the bit has this value
 */
static bool verify_cv_bit(uint16_t cv_index, bool bit_val, uint8_t bit_pos);

/*!
 * \brief Function for verifying a CV byte
 * 
 * This function verifies the byte of a Configuration Variable (CV).
 * 
 * \param cv_index Index of the CV, which is the CV number minus 1
 * \param cv_data The byte value to be verified against the CV.
 * \return true when the CV has this value
 */
static bool verify_cv_byte(uint16_t cv_index, uint8_t cv_data);

/*!
 * \brief Saves the value of a CV to flash without checking it, see write_cv_byte(). Nothing is written when the CV
 * already has this value.
 *
 * \param cv_index Index of the CV, which is the CV number minus 1
 * \param cv_data New value of the CV
 * \return true when the CV has the new value
 */
static bool save_cv_byte(uint16_t cv_index, uint8_t cv_data);

/*!
 * \brief Writes a single bit of a CV, the other bits stay the same.
 *
 * The same rules as for writing the whole byte apply, see write_cv_byte(). CV_7 and CV_8 are ignored, because
 * ADC offset adjustment and factory reset shall only be triggered by writing the whole byte.
 *
 * \param cv_index Index of the CV, which is the CV number minus 1
 * \param bit_val New value of the bit
 * \param bit_pos Position of the bit
 * \return true when the CV was written
 */
static bool write_cv_bit(uint16_t cv_index, bool bit_val, uint8_t bit_pos);

/*!
 * \brief Saves the short address (CV_1) to flash without checking it and switches from the long to the short address.
 *
 * NMRA S-9.2.3 requires that writing CV_1 also clears bit 5 of CV_29 and the consist address (CV_19).
 *
 * \param address New short address
 * \return true when the CVs were saved
 */
static bool save_short_address(uint8_t address);

/*!
 * \brief This function sets all the CV values stored in flash back to their default settings (CV_ARRAY_DEFAULT).
 */
static void reset_cv_array_to_default();

/*!
 * \brief Writes a CV if the value is allowed, and handles CVs with special functions.
 *
 * Invalid values and writes to read only CVs are ignored. CV_7 = 7 triggers the ADC offset adjustment and
 * CV_8 = 8 resets all CVs to default.
 *
 * \param cv_index Index of the CV, which is the CV number minus 1
 * \param cv_data The data byte to write to the CV
 * \return true when the CV was written, false for ADC offset adjustment and reset
 */
static bool write_cv_byte(uint16_t cv_index, uint8_t cv_data);

/*!
 * \brief Updates the watchdog if the motor controller on core1 has run since the last update.
 *
 * This is the only place where the watchdog gets updated, so the decoder resets itself when either core hangs.
 */
static void update_watchdog();

/*!
 * \brief Returns the CV index (CV number minus 1) of a CV instruction.
 *
 * \param packet The packet which contains the instruction
 * \param instruction_start Index of the first instruction byte in the packet
 */
static uint16_t get_cv_index(const dcc_packet_t *packet, size_t instruction_start);

/*!
 * \brief Executes a CV instruction: write byte, verify byte, write bit or verify bit.
 *
 * See write_cv_byte(), verify_cv_byte(), write_cv_bit() and verify_cv_bit().
 *
 * The instruction is 3 bytes long: instruction type and CV address (bits 8-9), CV address (bits 0-7), data.
 *
 * \param packet The packet which contains the instruction
 * \param instruction_start Index of the first instruction byte in the packet
 * \return true when the instruction shall be acknowledged
 */
static bool execute_cv_instruction(const dcc_packet_t *packet, size_t instruction_start);

/*!
 * \brief Returns true when both packets have the same length and content.
 */
static bool identical_packets(const dcc_packet_t *a, const dcc_packet_t *b);

/*!
 * \brief Writes CVs on the main track (POM), as soon as the same instruction was received twice.
 *
 * Other packets may arrive in between. According to the standard, packets for the same decoder cancel the instruction,
 * but DCC-EX sends the speed between the identical packets.
 *
 * The CVs for the address, CV_7 (ADC offset adjustment) and CV_8 (reset) can only be written on the programming track.
 *
 * \note Refer to NMRA S-9.2.1 Section 2.3.7.3 for more details.
 *
 * \param packet A packet with a CV access instruction for this decoder
 * \param instruction_start Index of the first instruction byte in the packet
 */
static void program_on_main_track(const dcc_packet_t *packet, size_t instruction_start);

/*!
 * \brief CV Programming mode function
 * 
 * This function is used to enter programming mode in order to write CV values to persistent flash memory or verify/read bits/bytes from flash memory.
 * 
 * Procedure:
 * 1. Ignores packets which don't belong to direct mode.
 * 2. Executes the instruction, see execute_cv_instruction().
 * 3. Sends the acknowledgment pulse when the instruction was successful.
 *
 * @param packet A service mode packet, see service_mode_evaluation().
 *
 * @note Refer to NMRA Standard 9.2.3 ("Service Mode Programming") or RCN-216 for more details.
 */
static void program_mode(const dcc_packet_t *packet);

/*!
 * \brief Set outputs according to function mapping in CV257 to CV512
 *
 * This function maps the functions and direction to the mapped outputs configured in CV257 to CV512.
 * Also enables PWM when enabled according to CV112 to CV115.
 *
 * \param functions_to_set_bitmask Function bitmask F0 is bit0, F1 is bit1, ...
 */
static void set_outputs(uint32_t functions_to_set_bitmask);

/**
 * @brief Update functions F0 - F31 when function command is received or in case of direction change.
 *
 * This function updates the active functions based on the provided bitmask. It can also clear a specific bit
 * and handle changes in direction.
 *
 * @param new_function_bitmask New function bitmask representing the state of functions F0 - F31.
 * @param function_group Group of functions to be updated, e.g. FUNCTION_GROUP_F0_F4.
 * @param direction_change Flag indicating if there is a change in direction.
 */
static void update_active_functions(uint32_t new_function_bitmask, uint8_t function_group, bool direction_change);

/**
 * @brief Detect errors in the packet using exor of all bytes.
 * 
 * Exor of all bytes is expected to be "0b00000000".
 *
 * @param packet The received DCC packet.
 * @return true if no error is detected, false otherwise.
 */
static bool error_detection(const dcc_packet_t *packet);

/**
 * @brief Check if the address is a long address.
 *
 * @param packet The received DCC packet.
 * @return true if it is a long address, false otherwise.
 */
static bool is_long_address(const dcc_packet_t *packet);

/**
 * @brief Evaluate the address of the message.
 *
 * @param packet The received DCC packet.
 * @return true if the address is correct, false otherwise.
 */
static bool address_evaluation(const dcc_packet_t *packet);

/**
 * @brief Evaluate the instruction of the message.
 *
 * @param packet The received DCC packet.
 */
static void instruction_evaluation(const dcc_packet_t *packet);

/**
 * @brief Stops the motor immediately, the direction stays the same.
 */
static void emergency_stop();

/**
 * @brief Triggers an emergency stop when no valid packet was received for CV_11 seconds (0 disables the timeout).
 *
 * Packets for other addresses also count, as they show that the DCC signal is still there.
 */
static void check_packet_timeout();

/**
 * @brief Check for reset message - When reset message is found, stop the motor and disable all functions.
 *
 * @param packet The received DCC packet.
 * @return true if the packet is a reset message.
 */
static bool reset_message_check(const dcc_packet_t *packet);

/**
 * @brief States of receive_bit(), in the order of a DCC packet.
 */
typedef enum receiver_state_t {
        WAIT_FOR_PREAMBLE,      // At least DCC_PREAMBLE_MIN_BITS 1 bits followed by a 0 bit
        RECEIVE_BYTE,           // 8 data bits
        RECEIVE_BYTE_END,       // The bit after each byte: 0 = another byte follows, 1 = end of the packet
} receiver_state_t;

/**
 * @brief Puts a DCC packet together, gets called for every received bit.
 *
 * Waits for a preamble (at least DCC_PREAMBLE_MIN_BITS 1 bits followed by a 0 bit), then collects the bytes in
 * transmission order until the packet end bit. The error detection byte isn't checked here, see error_detection().
 *
 * @param bit The received bit.
 * @param packet The packet is written to this address, it is only valid when true is returned.
 * @return true when the bit was the last one of a packet.
 */
static bool receive_bit(bool bit, dcc_packet_t *packet);

/**
 * @brief Handles reset packets and service mode packets.
 *
 * Service mode packets are only accepted after a reset packet and are executed once, as soon as two identical packets were received in a row.
 * Any other valid packet or a timeout ends service mode. Afterwards packets for the addresses 112 to 127 are ignored until a valid packet
 * for a different address is received, as leftover service mode packets could be mistaken for regular instructions.
 *
 * @note Refer to NMRA S-9.2.3 Sections C and E for more details.
 *
 * @param packet The received DCC packet, already checked for errors.
 * @return false when the packet belongs to operations mode and still needs to be evaluated.
 */
static bool service_mode_evaluation(const dcc_packet_t * packet);

/**
 * @brief Main message evaluation function
 *
 * Procedure:
 * 1. Check for errors
 * 2. Handle reset and service mode packets, see service_mode_evaluation()
 * 3. Check for matching address
 * 4. Evaluate the instruction
 *
 * @param packet The received DCC packet.
 */
static void evaluate_packet(dcc_packet_t * packet);

/*!
 * \brief Track signal rising edge interrupt callback function
 *
 * Saves timer counter value using get_absolute_time(), then disables rising edge IRQ and enables falling edge IRQ.
 *
 */
static void track_signal_rise();

/*!
 * \brief Track signal falling edge interrupt callback function
 *
 * Saves timer counter value using get_absolute_time(), then calculates time difference between rising and falling edge.
 * When the time difference is greater than 87us, this bit is interpreted as a logical 0. Otherwise, it is interpreted as a logical 1.
 * Refers to NMRA S-9.1 and RCN-210 standards
 * Passes the bit to receive_bit(). When the packet is complete, the write index of the ring buffer gets incremented.
 *
 */
static void track_signal_fall();

/*!
 * \brief Output initialization function
 *
 * Initializes all allowed GPIO outputs as outputs <br>
 * Sets PWM functionality for GPIOs configured as PWM pins CV_112 - CV_115 (see CV.h for reference) <br>
 * PWM frequency and clock divider are configured according to CV_116 - CV_171 (see CV.h for reference) <br>
 */
static void init_outputs();

/*!
 * \brief Writes the default CVs from CV.h to flash when the flash is in factory condition (CV_65 = 255).
 */
static void check_factory_condition();

/*!
 * \brief Measures the ADC offset when it hasn't been measured yet (CV_172 = 255).
 */
static void check_adc_offset();

/*!
 * \brief Function initializes motor PWM for pin specified in CMakeLists.txt
 * \param gpio GPIO pin
 */
static void init_motor_pwm(uint8_t gpio);

/*!
 * \brief Initializes ADC
 *
 * Function initializes ADC, corresponding GPIO pins specified in CMakeLists.txt, also configures ADC FIFO.
 */
static void init_adc();