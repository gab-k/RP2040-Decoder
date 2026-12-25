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
 * @def MESSAGE_3_BYTES
 * @brief Comparison bitmask for detecting 3 byte long DCC messages/packets
 */
#define MESSAGE_3_BYTES 0b11111111110000000000000000000000000001
/**
 * @def MESSAGE_MASK_3_BYTES
 * @brief Bitmask for detecting 3 byte long DCC messages/packets, input_bit_buffer is bitwise ANDed with the mask
 */
#define MESSAGE_MASK_3_BYTES 0b11111111111000000001000000001000000001
/**
 * @def MESSAGE_4_BYTES
 * @brief Comparison bitmask for detecting 4 byte long DCC messages/packets
 */
#define MESSAGE_4_BYTES 0b11111111110000000000000000000000000000000000001
/**
 * @def MESSAGE_MASK_4_BYTES
 * @brief Bitmask for detecting 4 byte long DCC messages/packets, input_bit_buffer is bitwise ANDed with the mask
 */
#define MESSAGE_MASK_4_BYTES 0b11111111111000000001000000001000000001000000001
/**
 * @def MESSAGE_5_BYTES
 * @brief Comparison bitmask for detecting 5 byte long DCC messages/packets
 */
#define MESSAGE_5_BYTES 0b11111111110000000000000000000000000000000000000000000001
/**
 * @def MESSAGE_MASK_5_BYTES
 * @brief Bitmask for detecting 5 byte long DCC messages/packets, input_bit_buffer is bitwise ANDed with the mask
 */
#define MESSAGE_MASK_5_BYTES 0b11111111111000000001000000001000000001000000001000000001

/**
 * @def INVALID_PACKAGE
 * @brief Return value of detect_dcc_packet() when the packet is invalid, meaning no packet was detected
 */
#define INVALID_PACKAGE SIZE_MAX

/**
 * @def RING_BUFFER_PACKETS
 * @brief First dimension of dcc ring buffer array - meaning RING_BUFFER_PACKETS can be retained inside the buffer
 */
#define RING_BUFFER_PACKETS 8
/**
 * @def RING_BUFFER_BYTES
 * @brief Secoond dimension of dcc ring buffer array - meaning each packet can have a maximum size of RING_BUFFER_BYTES
 */
#define RING_BUFFER_BYTES 5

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
 * @brief Direct mode instruction types, bits 2 and 3 of the first byte (NMRA S-9.2.3 Section E).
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
        uint8_t data[RING_BUFFER_BYTES];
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
        size_t rd_idx;
} dcc_ring_buffer_t;



/**
 * @brief Increment the index of a ring buffer.
 *
 * This function increments the provided index of a ring buffer, wrapping around
 * to zero if the end of the buffer is reached.
 *
 * @param idx Pointer to the index to be incremented.
 * @param ring_buffer_length The length of the ring buffer.
 */
static void increment_ring_buffer_idx(volatile size_t * idx, uint8_t ring_buffer_length);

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
 * \brief Function for calculating the absolute value of an integer.
 *
 * This function takes an integer as input and returns its absolute value.
 *
 * \param x The input integer whose absolute value is to be calculated.
 * \return The absolute value of the input integer.
 */
static unsigned int absolute_val(int x);

/*!
 * \brief Computes the average of values in an array that deviate less than twice the standard deviation from the original average.
 *
 * This function calculates the average of the elements in the input array that are within two standard deviations of the mean of the array.
 *
 * \param arr The input array of values.
 * \param length The number of elements in the input array.
 * \return The average value of the elements that deviate less than twice the standard deviation from the original average.
 */
static uint16_t two_std_dev(const uint16_t arr[], uint32_t length);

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
 * \param cv_address CV Address
 * \param bit_val Value of bit to be verified
 * \param bit_pos Position of bit to be verified
 */
static void verify_cv_bit(uint16_t cv_address, bool bit_val, uint8_t bit_pos);

/*!
 * \brief Function for verifying a CV byte
 * 
 * This function verifies the byte of a Configuration Variable (CV) at the specified address.
 * 
 * \param cv_address The address of the CV to be verified.
 * \param cv_data The byte value to be verified against the CV.
 */
static void verify_cv_byte(uint16_t cv_address, uint8_t cv_data);

/*!
 * \brief Writes a byte to a Configuration Variable (CV).
 *
 * This function writes a byte of data to a specified CV address.
 *
 * \param cv_address The address of the CV to write to.
 * \param cv_data The data byte to write to the CV.
 */
static void write_cv_byte(uint16_t cv_address, uint8_t cv_data);

/*!
 * \brief Writes a single bit of a CV, the other bits stay the same.
 *
 * The same rules as for writing the whole byte apply, see write_cv_handler(). CV_7 and CV_8 are ignored, because
 * ADC offset adjustment and factory reset shall only be triggered by writing the whole byte.
 *
 * \param cv_address CV Address
 * \param bit_val New value of the bit
 * \param bit_pos Position of the bit
 */
static void write_cv_bit(uint16_t cv_address, bool bit_val, uint8_t bit_pos);

/*!
 * \brief Writes the short address (CV_1) and switches from the long to the short address.
 *
 * NMRA S-9.2.3 requires that writing CV_1 also clears bit 5 of CV_29 and the consist address (CV_19).
 *
 * \param address New short address
 */
static void write_short_address(uint8_t address);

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
 */
static void write_cv_handler(uint16_t cv_index, uint8_t cv_data);

/*!
 * \brief Updates the watchdog if the motor controller on core1 has run since the last update.
 *
 * This is the only place where the watchdog gets updated, so the decoder resets itself when either core hangs.
 */
static void update_watchdog();

/*!
 * \brief CV Programming mode function
 * 
 * This function is used to enter programming mode in order to write CV values to persistent flash memory or verify/read bits/bytes from flash memory.
 * 
 * Procedure:
 * 1. Checks for a valid programming command.
 * 2. Evaluates the type of programming instruction (Write byte / Verify byte / Write bit / Verify bit) and runs the corresponding function. See write_cv_handler(), verify_cv_byte(), write_cv_bit() and verify_cv_bit().
 *
 * @param number_of_bytes The number of bytes in the array.
 * @param byte_array A pointer to the byte array.
 * 
 * @note Refer to NMRA Standard 9.2.3 ("Service Mode Programming") or RCN-216 for more details.
 */
static void program_mode(size_t number_of_bytes, const uint8_t *const byte_array);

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
 * @brief Detect errors in the byte array using exor of all bytes.
 * 
 * Exor of all bytes is expected to be "0b00000000".
 *
 * @param number_of_bytes Number of bytes in the array.
 * @param byte_array Pointer to the byte array.
 * @return true if no error is detected, false otherwise.
 */
static bool error_detection(size_t number_of_bytes, const uint8_t *byte_array);

/**
 * @brief Check if the address is a long address.
 *
 * @param byte_array Pointer to the byte array.
 * @return true if it is a long address, false otherwise.
 */
static bool is_long_address(const uint8_t byte_array[]);

/**
 * @brief Evaluate the address of the message.
 *
 * @param byte_array Pointer to the byte array.
 * @return true if the address is correct, false otherwise.
 */
static bool address_evaluation(const uint8_t byte_array[]);

/**
 * @brief Evaluate the instruction of the message.
 *
 * @param number_of_bytes Number of bytes in the array.
 * @param byte_array Pointer to the byte array.
 */
static void instruction_evaluation(size_t  number_of_bytes, const uint8_t byte_array[]);

/**
 * @brief Check for reset message - When reset message is found, stop the motor and disable all functions.
 *
 * @return Number of bytes if valid reset message bit-pattern is found. Otherwise -1 is returned.
 */
static bool reset_message_check(size_t number_of_bytes, const uint8_t *const byte_array);

/**
 * @brief Verify DCC message
 *
 * Procedure:
 * 1. Check for valid preamble using bitmasks
 * 2. Return number of bytes if valid bit-pattern is found. Otherwise -1 is returned.
 *
 * \return Number of bytes if valid bit-pattern is found. Otherwise return -1.
 */
static size_t detect_dcc_packet();

/**
 * @brief Convert sequence of bits to byte array
 *
 * For each byte in the byte array, save the lowest 8 bits and shift a copy of the input bit buffer by 9 bits.
 * Bytes are stored in transmission order:
 * Start of transmission -> data[0] (address byte) -> ... -> data[length - 1] (error detection byte) -> end of transmission
 * 
 * \param packet Pointer to dcc packet struct which contains data and length of packet.
 */
static void bits_to_dcc_packet_data(dcc_packet_t * packet);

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
 * Puts the latest bit value into 64 bit unsigned integer "buffer", then checks if the buffer contains a valid DCC packet.
 * When a valid packet is found, it is written into the ring buffer, and the write index gets incremented.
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
 * \brief Checks various CV values in order to detect factory condition or pending calibrations
 *
 * Procedure:
 * 1. Check for flash memory factory condition when found write default values specified in CV.h to flash memory
 * 2. Check for existing ADC offset setup when not found write 7 to read-only CV_7 in order to trigger a ADC offset measurement/calibration
 * 3. Check for base PWM configuration/calibration, run calibration when none is found
 */
static void cv_setup_check();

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