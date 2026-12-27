// DCC packet handling in core0.c. Static functions are reached by inclusion.
#include <setjmp.h>
#define main firmware_main
#include "core0.c"
#undef main
#include "shared.c"
#include "check.h"

void core1_entry(void) {}

static const speed_step_t RUNNING = SPEED_STEP_FORWARD_015;

static void setup(void) {
    CV_ARRAY_FLASH = CV_ARRAY_DEFAULT;  // short address 3
    speed_step_target = RUNNING;
}

static void setup_long(uint16_t address) {
    setup();
    CV_ARRAY_DEFAULT[28] |= 0x20;
    CV_ARRAY_DEFAULT[16] = 0xC0 | (address >> 8);
    CV_ARRAY_DEFAULT[17] = address & 0xFF;
}

// Track signal with nominal bit timing, half a bit takes 58 us for a 1 and 100 us for a 0.
static void send_bit(bool bit) {
    const unsigned half_bit_us = bit ? 58 : 100;
    stub_time_us += half_bit_us;
    track_signal_rise();
    stub_time_us += half_bit_us;
    track_signal_fall();
}

static void send_byte(uint8_t byte) {
    send_bit(0);
    for (int bit = 7; bit >= 0; bit--) send_bit((byte >> bit) & 1);
}

// Takes bytes in transmission order, appends the checksum and sends them bit by bit.
static void transmit(const uint8_t *bytes, size_t count) {
    uint8_t checksum = 0;
    for (int i = 0; i < 20; i++) send_bit(1);
    for (size_t i = 0; i < count; i++) {
        send_byte(bytes[i]);
        checksum ^= bytes[i];
    }
    send_byte(checksum);
    send_bit(1);
}

// Sends a packet and evaluates it like the main loop does.
static void send(const uint8_t *bytes, size_t count) {
    dcc_packet_t packet;
    transmit(bytes, count);
    CHECK_EQ(get_next_packet(&packet), true);
    CHECK_EQ(packet.length, count + 1);
    evaluate_packet(&packet);
    CHECK_EQ(get_next_packet(&packet), false);  // received exactly one packet
}
#define TIMES(count) for (int i_ = 0; i_ < (count); i_++)
#define SEND(...) send((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

// Maps one function to GPIO 2 (PWM, level 100) in both directions so it can be observed.
static void map_function(unsigned number) {
    memset(&CV_ARRAY_DEFAULT[256], 0, 256);
    CV_ARRAY_DEFAULT[111 + 3] = 1u << 2;
    CV_ARRAY_DEFAULT[number * 8 + 256 + 3] = CV_ARRAY_DEFAULT[number * 8 + 260 + 3] = 1u << 2;
    level_table[2] = 100;
}

static void transmission_order(void) {
    setup();
    SEND(0xC3, 0xE8, 0x3F, 0x85);
    static const uint8_t expected[] = {0xC3, 0xE8, 0x3F, 0x85, 0xC3 ^ 0xE8 ^ 0x3F ^ 0x85};
    for (size_t i = 0; i < sizeof(expected); i++) CHECK_EQ(dcc_r_buf.packets[0].data[i], expected[i]);
}

static void transmit_speed(uint8_t speed_step) {
    const uint8_t packet[] = {3, 0x3F, speed_step};
    transmit(packet, sizeof(packet));
}

static void send_raw(int preamble, const uint8_t *bytes, int count) {
    for (int i = 0; i < preamble; i++) send_bit(1);
    for (int i = 0; i < count; i++) send_byte(bytes[i]);
    send_bit(1);
}

// Only packets with at least 10 preamble bits and 3 to 6 bytes are received.
static void preamble_and_length(void) {
    static const uint8_t bytes[] = {0xFF, 0x00, 0xA5, 0xFF, 0x3C, 0xFF, 0x81};
    setup();
    for (int length = 1; length <= 7; length++) {
        for (int preamble = 8; preamble <= 300; preamble++) {
            dcc_packet_t packet;
            TIMES(10) send_bit(0);
            send_raw(preamble, bytes, length);
            const bool received = get_next_packet(&packet);
            CHECK_EQ(received, preamble >= 10 && length >= 3 && length <= 6);
            if (received) CHECK_EQ(packet.length, length);
            if (received) CHECK_EQ(memcmp(packet.data, bytes, length), 0);
        }
    }
}

// Wherever a packet is cut off, the next ones must be received. The packet end bit counts as a preamble bit.
static void receive_after_broken_packet(void) {
    static const uint8_t bytes[] = {0x03, 0x3F, 0x80, 0xBC};
    dcc_packet_t packet;
    setup();
    for (int cut = 0; cut < 36; cut++) {
        TIMES(10) send_bit(1);
        for (int i = 0; i < cut; i++) send_bit(i % 9 == 0 ? 0 : (bytes[i / 9] >> (8 - i % 9)) & 1);
        send_raw(10, bytes, 4);
        send_raw(9, bytes, 4);
        int received = 0;
        while (get_next_packet(&packet)) {
            // The broken packet can look complete because of the following 1 bits, but its checksum is wrong
            if (!error_detection(&packet)) continue;
            CHECK_EQ(packet.length, 4);
            CHECK_EQ(memcmp(packet.data, bytes, 4), 0);
            received++;
        }
        CHECK_EQ(received, 2);
    }
}

// Core 0 is busy while packets arrive. If not all of them fit, the most recent ones must be kept.
static void ring_buffer_overflow(void) {
    static const int received[] = {0, 1, 7, 8, 9, 12, 16, 17};
    setup();
    for (size_t i = 0; i < sizeof(received) / sizeof(received[0]); i++) {
        for (int number = 1; number <= received[i]; number++) transmit_speed(number);
        dcc_packet_t packet;
        for (int number = received[i] < 7 ? 1 : received[i] - 6; number <= received[i]; number++) {
            CHECK_EQ(get_next_packet(&packet), true);
            CHECK_EQ(packet.length, 4);
            CHECK_EQ(packet.data[2], number);
        }
        CHECK_EQ(get_next_packet(&packet), false);
    }
}

// Packets which arrive while another one is evaluated must not change it.
static void ring_buffer_packet_is_copied(void) {
    setup();
    dcc_packet_t packet;
    transmit_speed(42);
    CHECK_EQ(get_next_packet(&packet), true);
    for (int number = 100; number < 120; number++) transmit_speed(number);
    CHECK_EQ(packet.length, 4);
    CHECK_EQ(packet.data[2], 42);
    CHECK_EQ(get_next_packet(&packet), true);
    CHECK_EQ(packet.data[2], 113);
}

static void speed_short(void) {
    setup();
    SEND(3, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
}

static void speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
}

static void long_address_low_byte_255(void) {
    setup_long(1023);
    SEND(0xC3, 0xFF, 0x3F, 0x85);  // must not be mistaken for an idle packet
    CHECK_EQ(speed_step_target, 0x85);
}

static void truncated_speed_short(void) {
    setup();
    SEND(3, 0x3F);  // the checksum 0x3C must not become the speed
    CHECK_EQ(speed_step_target, RUNNING);
}

static void truncated_speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F);
    CHECK_EQ(speed_step_target, RUNNING);
}

static void long_address_only(void) {
    setup_long(255);
    SEND(0xC0, 0xFF);  // checksum 0x3F looks like a speed instruction
    CHECK_EQ(speed_step_target, RUNNING);
}

// Switches every function on and off, one at a time. Another function must not switch the output.
static void all_functions(void) {
    static const uint8_t f0_f4[] = {0x90, 0x81, 0x82, 0x84, 0x88};
    setup();
    for (unsigned number = 0; number < 32; number++) {
        map_function(number);
        for (unsigned sent = 0; sent < 32; sent++) {
            if (sent < 5) SEND(3, f0_f4[sent]);
            else if (sent < 9) SEND(3, 0xB0 | 1 << (sent - 5));
            else if (sent < 13) SEND(3, 0xA0 | 1 << (sent - 9));
            else if (sent < 21) SEND(3, 0xDE, 1 << (sent - 13));
            else if (sent < 29) SEND(3, 0xDF, 1 << (sent - 21));
            else SEND(3, 0xD8, 1 << (sent - 29));
            CHECK_EQ(stub_pwm_level[2], sent == number ? 100 : 0);
            SEND(3, 0x80); SEND(3, 0xB0); SEND(3, 0xA0);
            SEND(3, 0xDE, 0); SEND(3, 0xDF, 0); SEND(3, 0xD8, 0);
            CHECK_EQ(stub_pwm_level[2], 0);
        }
    }
}

// One output per function group, all of them must be off after a reset packet.
static void reset_disables_all_functions(void) {
    static const unsigned numbers[] = {4, 8, 12, 20, 28, 31};
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
        setup();
        map_function(numbers[i]);
        SEND(3, 0x88); SEND(3, 0xB8); SEND(3, 0xA8);
        SEND(3, 0xDE, 0x80); SEND(3, 0xDF, 0x80); SEND(3, 0xD8, 0x04);
        CHECK_EQ(stub_pwm_level[2], 100);
        SEND(0, 0);
        CHECK_EQ(stub_pwm_level[2], 0);
        // A function command for another group must not bring the old state back
        if (numbers[i] == 4) SEND(3, 0xB1);
        else SEND(3, 0x81);
        CHECK_EQ(stub_pwm_level[2], 0);
    }
}

// CV 112 to 115 and the function mapping may contain any pin, but only the allowed ones may change.
static void other_pins_stay_untouched(void) {
    const uint32_t allowed = GPIO_ALLOWED_OUTPUTS;
    setup();
    memset(&CV_ARRAY_DEFAULT[112 - 1], 0xFF, 4);            // PWM for every GPIO
    memset(&CV_ARRAY_DEFAULT[257 - 1], 0xFF, 8);            // F0 switches every GPIO
    for (int gpio = 0; gpio < 32; gpio++) {
        stub_pwm_level[gpio] = 1234;                        // for example the motor
        level_table[gpio] = 100;
    }
    SEND(3, 0x90);
    for (int gpio = 0; gpio < 32; gpio++) CHECK_EQ(stub_pwm_level[gpio], allowed >> gpio & 1 ? 100 : 1234);
    SEND(3, 0x80);
    for (int gpio = 0; gpio < 32; gpio++) CHECK_EQ(stub_pwm_level[gpio], allowed >> gpio & 1 ? 0 : 1234);
    memset(&CV_ARRAY_DEFAULT[112 - 1], 0, 4);               // no PWM
    SEND(3, 0x90);
    CHECK_EQ(stub_gpio_output, allowed);
    SEND(3, 0x80);
    CHECK_EQ(stub_gpio_output, 0);
}

// F0 switches GPIO 2 (PWM) and 24, F1 switches GPIO 3 (PWM) and 24.
static void mixed_outputs(void) {
    setup();
    memset(&CV_ARRAY_DEFAULT[257 - 1], 0, 256);
    CV_ARRAY_DEFAULT[115 - 1] = 1u << 2 | 1u << 3;
    CV_ARRAY_DEFAULT[257 - 1] = CV_ARRAY_DEFAULT[265 - 1] = 1u << (24 - 24);
    CV_ARRAY_DEFAULT[260 - 1] = 1u << 2;
    CV_ARRAY_DEFAULT[268 - 1] = 1u << 3;
    level_table[2] = 100;
    level_table[3] = 200;
    static const struct { uint8_t command; int level_2, level_3; bool gpio_24; } steps[] = {
        {0x90, 100, 0, true}, {0x91, 100, 200, true}, {0x81, 0, 200, true}, {0x80, 0, 0, false},
    };
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        SEND(3, steps[i].command);
        CHECK_EQ(stub_pwm_level[2], steps[i].level_2);
        CHECK_EQ(stub_pwm_level[3], steps[i].level_3);
        CHECK_EQ(stub_gpio_output, (uint32_t)steps[i].gpio_24 << 24);
    }
}

static void function_output_depends_on_direction(void) {
    setup();  // moving forward
    map_function(1);
    CV_ARRAY_DEFAULT[261 + 1 * 8 - 1 + 3] = 0;  // F1 reverse, CV 269 to 272
    SEND(3, 0x81);
    CHECK_EQ(stub_pwm_level[2], 100);
    SEND(3, 0x3F, SPEED_STEP_REVERSE_015);
    CHECK_EQ(stub_pwm_level[2], 0);
    SEND(3, 0x3F, SPEED_STEP_FORWARD_015);
    CHECK_EQ(stub_pwm_level[2], 100);
}

static void motor_pwm_max_level(void) {
    setup();
    CHECK_EQ(get_motor_pwm_max_level(), 5000);  // default CV 9 = 150, 25 kHz
    CV_ARRAY_DEFAULT[9 - 1] = 0;
    CHECK_EQ(get_motor_pwm_max_level(), 12500);
    CV_ARRAY_DEFAULT[9 - 1] = 255;
    CHECK_EQ(get_motor_pwm_max_level(), 3521);
    CV_ARRAY_DEFAULT[9 - 1] = 150;
    stub_clock_hz = 24000000;
    CHECK_EQ(get_motor_pwm_max_level(), 960);
}

static void function_long_address(void) {
    setup_long(1000);
    map_function(21);
    SEND(0xC3, 0xE8, 0xDF, 0x01);
    CHECK_EQ(stub_pwm_level[2], 100);
}

static void other_addresses(void) {
    setup();
    SEND(4, 0x3F, 0x85);
    SEND(0xC0, 0x03, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, RUNNING);
    setup_long(1000);
    SEND(0xC3, 0xE9, 0x3F, 0x85);
    SEND(0xC2, 0xE8, 0x3F, 0x85);
    SEND(3, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, RUNNING);
}

static void truncated_function(void) {
    setup();
    map_function(13);
    SEND(3, 0xDE);  // checksum 0xDD has bit 0 set and would enable F13
    CHECK_EQ(stub_pwm_level[2], 0);
}

static void function_one_byte(void) {
    setup();
    memset(&CV_ARRAY_DEFAULT[256], 0, 256);
    CV_ARRAY_DEFAULT[111 + 3] = 1u << 2;
    CV_ARRAY_DEFAULT[256 + 3] = CV_ARRAY_DEFAULT[260 + 3] = 1u << 2;
    level_table[2] = 100;
    SEND(3, 0x90);  // F0 on is a complete three byte packet
    CHECK_EQ(stub_pwm_level[2], 100);
}

// Core 0 is alive here, the watchdog must also depend on the motor controller on core 1.
static void watchdog_needs_controller(void) {
    update_watchdog();
    CHECK_EQ(stub_watchdog_updates, 0);
    motor_control_ran = true;
    TIMES(3) update_watchdog();
    CHECK_EQ(stub_watchdog_updates, 1);
    motor_control_ran = true;
    update_watchdog();
    CHECK_EQ(stub_watchdog_updates, 2);
}

// Service mode, NMRA S-9.2.3 sections C and E

static uint8_t cv_sector[FLASH_SECTOR_SIZE];

static void setup_service(void) {
    memset(cv_sector, 0xFF, sizeof(cv_sector));
    memcpy(cv_sector, CV_ARRAY_DEFAULT, sizeof(CV_ARRAY_DEFAULT));
    stub_flash_sector = cv_sector;
    CV_ARRAY_FLASH = cv_sector;
    speed_step_target = RUNNING;
}

#define CV(number) cv_sector[(number) - 1]
#define RESET() SEND(0, 0)
#define IDLE() SEND(0xFF, 0)
#define WRITE_CV(number, value) SEND(0x7C | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)
#define VERIFY_CV(number, value) SEND(0x74 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)
#define VERIFY_BIT(number, bit, value) \
    SEND(0x78 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, 0xE0 | (value) << 3 | (bit))
#define WRITE_BIT(number, bit, value) \
    SEND(0x78 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, 0xF0 | (value) << 3 | (bit))

static void direct_write(void) {
    setup_service();
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(3, 42);
    CHECK_EQ(CV(3), 42);
    CHECK_EQ(stub_flash_writes, 1);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 1);
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(300, 7);
    CHECK_EQ(CV(300), 7);
    CHECK_EQ(CV(3), 42);
    CHECK_EQ(stub_flash_writes, 2);
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(300, 7);  // same value: acknowledged, but not written again
    CHECK_EQ(stub_flash_writes, 2);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 3);
}

static void direct_verify(void) {
    setup_service();
    TIMES(2) {
        TIMES(3) RESET();
        TIMES(5) VERIFY_CV(8, 13);
    }
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 2);
    TIMES(3) RESET();
    TIMES(5) VERIFY_CV(8, 14);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 2);
    TIMES(3) RESET();
    TIMES(5) VERIFY_BIT(8, 0, 1);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 3);
    TIMES(3) RESET();
    TIMES(5) VERIFY_BIT(8, 0, 0);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 3);
    CHECK_EQ(stub_flash_writes, 0);
}

// Every bit is set and cleared once, the other bits of the CV and other CVs must stay the same.
static void bit_write(void) {
    setup_service();
    int writes = 0;
    for (int bit = 0; bit < 8; bit++) {
        for (int value = 0; value < 2; value++) {
            const uint8_t before = value ? 0x00 : 0xFF;
            CV(300) = before;
            TIMES(3) RESET();
            TIMES(5) WRITE_BIT(300, bit, value);
            CHECK_EQ(CV(300), before ^ 1 << bit);
            writes++;
            CHECK_EQ(stub_flash_writes, writes);
            CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], writes);
        }
    }
    for (int number = 1; number <= CV_ARRAY_SIZE; number++) {
        if (number != 300) CHECK_EQ(CV(number), CV_ARRAY_DEFAULT[number - 1]);
    }
}

// Single bits follow the same rules as whole bytes.
static void bit_write_invalid_value(void) {
    setup_service();
    CV(1) = 1;
    TIMES(3) RESET();
    TIMES(5) WRITE_BIT(1, 0, 0);  // would be address 0
    TIMES(3) RESET();
    TIMES(5) WRITE_BIT(1, 7, 1);  // would be address 129
    CHECK_EQ(CV(1), 1);
    CHECK_EQ(stub_flash_writes, 0);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 0);
}

// Only writing the whole byte may start the ADC calibration or the factory reset.
static void bit_write_read_only(void) {
    setup_service();
    CV(3) = 42;
    CV(7) = 6;
    CV(8) = 9;
    TIMES(3) RESET();
    TIMES(5) WRITE_BIT(7, 0, 1);  // would be 7
    TIMES(3) RESET();
    TIMES(5) WRITE_BIT(8, 0, 0);  // would be 8
    CHECK_EQ(CV(3), 42);
    CHECK_EQ(CV(7), 6);
    CHECK_EQ(CV(8), 9);
    CHECK_EQ(stub_flash_writes, 0);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 0);
}

// Writing CV 1 also selects the short address and clears the consist address.
static void short_address_write(void) {
    setup_service();
    CV(17) = 0xC3;
    CV(18) = 0xE8;
    CV(19) = 5;
    CV(29) = 0xFF;
    uint8_t expected[CV_ARRAY_SIZE];
    memcpy(expected, cv_sector, sizeof(expected));
    expected[1 - 1] = 42;
    expected[19 - 1] = 0;
    expected[29 - 1] = 0xDF;
    SEND(42, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, RUNNING);
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(1, 42);
    for (int number = 1; number <= CV_ARRAY_SIZE; number++) CHECK_EQ(CV(number), expected[number - 1]);
    CHECK_EQ(stub_flash_writes, 1);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 1);
    stub_time_us += 20000;
    IDLE();
    SEND(42, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
}

// An address which isn't allowed must not change the other two CVs either.
static void short_address_invalid(void) {
    setup_service();
    CV(1) = 3;
    CV(19) = 5;
    CV(29) = 0x20;
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(1, 0);
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(1, 128);
    CHECK_EQ(CV(1), 3);
    CHECK_EQ(CV(19), 5);
    CHECK_EQ(CV(29), 0x20);
    CHECK_EQ(stub_flash_writes, 0);
}

// CV access on the main track (POM) for the short address 3 and the long address 1000
#define POM_WRITE(number, value) SEND(3, 0xEC | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)
#define POM_WRITE_BIT(number, bit, value) \
    SEND(3, 0xE8 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, 0xF0 | (value) << 3 | (bit))
#define POM_WRITE_LONG(number, value) SEND(0xC3, 0xE8, 0xEC | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)

// The motor may be running, so there must be no acknowledgment and the speed must stay the same.
static void check_pom(int writes) {
    CHECK_EQ(stub_flash_writes, writes);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], 0);
    CHECK_EQ(stub_pwm_pulses[MOTOR_REV_PIN], 0);
    CHECK_EQ(speed_step_target, RUNNING);
}

static void pom_write(void) {
    setup_service();
    POM_WRITE(3, 42);
    CHECK_EQ(CV(3), 0);
    check_pom(0);
    CHECK_EQ(cvs_changed, false);
    TIMES(4) POM_WRITE(3, 42);
    CHECK_EQ(CV(3), 42);
    CHECK_EQ(cvs_changed, true);  // tells core 1 to load the new values
    check_pom(1);  // repeated packets must not wear out the flash
    TIMES(5) POM_WRITE(300, 7);
    TIMES(5) POM_WRITE(1024, 9);
    check_pom(3);
    for (int number = 1; number <= CV_ARRAY_SIZE; number++) {
        const int expected = number == 3 ? 42 : number == 300 ? 7 : number == 1024 ? 9 : CV_ARRAY_DEFAULT[number - 1];
        CHECK_EQ(CV(number), expected);
    }
}

static void pom_write_bit(void) {
    setup_service();
    CV(3) = 0b00001111;
    TIMES(5) POM_WRITE_BIT(3, 7, 1);
    CHECK_EQ(CV(3), 0b10001111);
    TIMES(5) POM_WRITE_BIT(3, 0, 0);
    CHECK_EQ(CV(3), 0b10001110);
    check_pom(2);
}

static void pom_long_address(void) {
    setup_long(1000);
    setup_service();
    TIMES(5) POM_WRITE(3, 42);               // the short address isn't active
    TIMES(5) SEND(0xC3, 0xE9, 0xEC, 2, 42);  // address 1001
    CHECK_EQ(CV(3), 0);
    check_pom(0);
    TIMES(5) POM_WRITE_LONG(3, 42);
    TIMES(5) POM_WRITE_LONG(300, 7);
    CHECK_EQ(CV(3), 42);
    CHECK_EQ(CV(300), 7);
    check_pom(2);
}

// Two identical packets are required. DCC-EX sends the speed of the same locomotive in between.
static void pom_repetition(void) {
    setup_service();
    POM_WRITE(3, 42); POM_WRITE(3, 43); POM_WRITE(3, 42); POM_WRITE(4, 42);
    check_pom(0);
    SEND(3, 0x3F, RUNNING); SEND(3, 0x90); SEND(4, 0x3F, 0x85); SEND(4, 0xEC, 2, 50); IDLE();
    POM_WRITE(4, 42);
    CHECK_EQ(CV(4), 42);
    CHECK_EQ(CV(3), 0);
    check_pom(1);
}

static void pom_other_instructions(void) {
    setup_service();
    TIMES(5) SEND(4, 0xEC, 2, 42);     // other locomotive
    TIMES(5) SEND(0, 0xEC, 2, 42);     // to all decoders
    TIMES(5) SEND(3, 0xE4, 2, 42);     // verify byte
    TIMES(5) SEND(3, 0xE4, 2, 0);
    TIMES(5) SEND(3, 0xE8, 2, 0xE8);   // verify bit
    TIMES(5) SEND(3, 0xE8, 2, 0xE0);
    TIMES(5) SEND(3, 0xE0, 2, 42);     // reserved
    TIMES(5) SEND(3, 0xEC, 2);         // too short
    TIMES(5) SEND(3, 0xEC, 2, 42, 0);  // too long
    CHECK_EQ(CV(3), 0);
    check_pom(0);
}

// The locomotive must always stay reachable, and invalid values are rejected as on the programming track.
static void pom_not_allowed(void) {
    static const uint8_t writes[][2] = {{1, 5}, {7, 7}, {8, 8}, {17, 0xC5}, {18, 5}, {29, 0x20}, {5, 0}, {49, 0}, {60, 255}};
    setup_service();
    CV(3) = 42;  // a reset would change this
    uint8_t before[CV_ARRAY_SIZE];
    memcpy(before, cv_sector, sizeof(before));
    for (size_t i = 0; i < sizeof(writes) / sizeof(writes[0]); i++) TIMES(5) POM_WRITE(writes[i][0], writes[i][1]);
    TIMES(5) POM_WRITE_BIT(29, 5, 1);
    TIMES(5) POM_WRITE_BIT(1, 2, 1);
    CHECK_EQ(memcmp(before, cv_sector, sizeof(before)), 0);
    check_pom(0);
}

// Short address 124: the packets look like service mode packets.
static void pom_own_address_124(void) {
    setup_service();
    CV(1) = 124;
    TIMES(5) SEND(124, 0xEC, 2, 42);
    CHECK_EQ(CV(3), 42);
    check_pom(1);
}

static void check_write(int number, uint8_t value, bool allowed) {
    const uint8_t before = CV(number);
    const int writes = stub_flash_writes, pulses = stub_pwm_pulses[MOTOR_FWD_PIN];
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(number, value);
    CHECK_EQ(CV(number), allowed ? value : before);
    CHECK_EQ(stub_flash_writes, writes + allowed);
    CHECK_EQ(stub_pwm_pulses[MOTOR_FWD_PIN], pulses + allowed);
}

// The motor controller would divide by zero with these values.
static void motor_control_limits(void) {
    static const int not_zero[] = {5, 48, 49, 175};
    setup_service();
    for (size_t i = 0; i < sizeof(not_zero) / sizeof(not_zero[0]); i++) {
        check_write(not_zero[i], 0, false);
        check_write(not_zero[i], 1, true);
        check_write(not_zero[i], 255, true);
    }
    check_write(60, 255, false);
    check_write(60, 254, true);
    check_write(60, 0, true);
}

static void emf_measurement_limits(void) {
    setup_service();
    check_write(61, 0, false);
    check_write(61, 1, true);
}

// ADC offset adjustment

static uint16_t adc_noise(void) {
    static unsigned count;
    // Average 20.5 in forward direction and 22.5 in reverse direction
    return (stub_adc_channel == FWD_V_EMF_ADC_CHANNEL ? 20 : 22) + count++ % 2;
}

static uint16_t adc_spikes(void) {
    static unsigned count;
    return count++ % 4096 == 0 ? 1000 : 20;
}

static void adc_offset(void) {
    setup_service();
    stub_adc = adc_noise;
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(7, 7);
    CHECK_EQ(CV(172), 22);  // 21.5 rounded
    CHECK_EQ(CV(7), CV_ARRAY_DEFAULT[7 - 1]);
    CHECK_EQ(stub_flash_writes, 1);
}

static void adc_offset_spikes(void) {
    setup_service();
    stub_adc = adc_spikes;
    adc_offset_adjustment(ADC_CALIBRATION_ITERATIONS);
    CHECK_EQ(CV(172), 20);
}

// 255 would start a new measurement after every power cycle, higher values don't fit into a CV.
static void adc_offset_limit(void) {
    static const uint16_t values[] = {0, 254, 255, 300, 4095};
    setup_service();
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        stub_adc_value = values[i];
        adc_offset_adjustment(ADC_CALIBRATION_ITERATIONS);
        CHECK_EQ(CV(172), values[i] < 254 ? values[i] : 254);
    }
}

static jmp_buf startup_done;
static void stop_main(void) { longjmp(startup_done, 1); }

static uint16_t adc_during_startup(void) {
    CHECK_EQ(stub_gpio_function[MOTOR_FWD_PIN], GPIO_FUNC_PWM);  // motor must be switched off
    CHECK_EQ(stub_gpio_function[MOTOR_REV_PIN], GPIO_FUNC_PWM);
    CHECK_EQ(cv_setup_check_done, false);                        // core 1 must not use the ADC yet
    return 21;
}

static void start_main(void) {
    stub_adc = adc_during_startup;
    stub_startup_done = stop_main;
    flash_safe_execute_core_init_done = true;
    if (!setjmp(startup_done)) firmware_main();
    CHECK_EQ(cv_setup_check_done, true);
}

// The default CVs must be in use right away, without another power cycle.
static void first_boot(void) {
    setup_service();
    memset(cv_sector, 0xFF, sizeof(cv_sector));
    start_main();
    for (int number = 1; number <= CV_ARRAY_SIZE; number++) {
        CHECK_EQ(CV(number), number == 172 ? 21 : CV_ARRAY_DEFAULT[number - 1]);
    }
    CHECK_EQ(stub_flash_writes, 2);
    for (int gpio = 0; gpio < 32; gpio++) {
        const bool motor = gpio == MOTOR_FWD_PIN || gpio == MOTOR_REV_PIN;
        CHECK_EQ(stub_gpio_function[gpio], motor ? GPIO_FUNC_PWM : 0);
    }
    const uint slice = pwm_gpio_to_slice_num(MOTOR_FWD_PIN);
    CHECK_EQ(stub_pwm_wrap[slice], 1920 - 1);  // 25 kHz at 48 MHz
    CHECK_EQ(stub_pwm_divider[slice], CV_ARRAY_DEFAULT[174 - 1]);
}

static void normal_boot(void) {
    setup_service();
    CV(172) = 30;
    CV(9) = 0;    // 10 kHz
    start_main();
    CHECK_EQ(CV(172), 30);
    CHECK_EQ(stub_flash_writes, 0);
    CHECK_EQ(stub_pwm_wrap[pwm_gpio_to_slice_num(MOTOR_FWD_PIN)], 4800 - 1);
}

// Packet timeout, CV 11

static uint32_t main_loop_delay_ms;
static void enter_main_loop(void) {
    stub_time_us += main_loop_delay_ms * 1000ull;
    motor_control_ran = true;
}

// Runs main() until the first watchdog update in its endless loop.
static void run_main_loop_once(uint8_t timeout, uint32_t delay_ms) {
    setup_service();
    CV(11) = timeout;
    CV(172) = 30;
    main_loop_delay_ms = delay_ms;
    stub_startup_done = enter_main_loop;
    stub_watchdog_updated = stop_main;
    flash_safe_execute_core_init_done = true;
    transmit_speed(SPEED_STEP_FORWARD_015);
    if (!setjmp(startup_done)) firmware_main();
}

static void packet_timeout(void) {
    run_main_loop_once(2, 0);
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    speed_step_target = SPEED_STEP_FORWARD_015;
    stub_startup_done = NULL;
    // Packets for other locomotives also show that the signal is still there
    TIMES(5) {
        stub_time_us += 1900000;
        SEND(4, 0x3F, 0x85);
        check_packet_timeout();
        CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    }
    stub_time_us += 1900000;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    stub_time_us += 200000;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
    SEND(3, 0x3F, SPEED_STEP_REVERSE_015);
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_REVERSE_015);
    stub_time_us += 2100000;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_REVERSE_EMERGENCY_STOP);
}

static void packet_timeout_limits(void) {
    setup_service();
    CV(11) = 0;  // disabled
    SEND(3, 0x3F, SPEED_STEP_FORWARD_015);
    stub_time_us += 3600 * 1000000ull;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    CV(11) = 255;
    SEND(3, 0x3F, SPEED_STEP_FORWARD_015);
    stub_time_us += 254 * 1000000ull;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    stub_time_us += 2 * 1000000ull;
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
}

// Noise on the track must not keep the locomotive running.
static void packet_timeout_invalid_packets(void) {
    setup_service();
    CV(11) = 1;
    SEND(3, 0x3F, SPEED_STEP_FORWARD_015);
    stub_time_us += 1100000;
    dcc_packet_t packet = {.length = 3, .data = {3, 0x90, 0}};  // wrong checksum
    evaluate_packet(&packet);
    check_packet_timeout();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
}

static void main_loop_checks_packet_timeout(void) {
    run_main_loop_once(2, 0);
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_015);
    stub_time_us += 3000000;
    main_loop_delay_ms = 3000;
    if (!setjmp(startup_done)) firmware_main();
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
}

static void factory_reset(void) {
    setup_service();
    CV(3) = 42;
    TIMES(3) RESET();
    TIMES(5) WRITE_CV(8, 8);
    CHECK_EQ(CV(3), 0);
    CHECK_EQ(stub_flash_writes, 1);
}

static void page_preset_ignored(void) {
    setup_service();
    const uint8_t before = CV(258);
    TIMES(3) RESET();
    TIMES(5) SEND(0x7D, 0x01);
    CHECK_EQ(CV(258), before);
    CHECK_EQ(stub_flash_writes, 0);
}

static void single_packet_ignored(void) {
    setup_service();
    TIMES(3) RESET();
    WRITE_CV(3, 42);
    WRITE_CV(3, 43);
    WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

static void write_without_reset(void) {
    setup_service();
    TIMES(5) WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

static void idle_ends_service_mode(void) {
    setup_service();
    TIMES(3) RESET();
    IDLE();
    TIMES(5) WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

static void repetition_interrupted(void) {
    setup_service();
    RESET();
    WRITE_CV(3, 42);
    RESET();
    WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

static void timeout_ends_service_mode(void) {
    setup_service();
    TIMES(3) RESET();
    stub_time_us += 20000;
    TIMES(5) WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

// The speed packet 7C 3F 85 for locomotive 124 equals a write of 0x85 to CV 64.
static void other_locomotive_124(void) {
    setup_service();
    TIMES(3) RESET();
    SEND(5, 0x3F, 0x85);
    TIMES(5) SEND(124, 0x3F, 0x85);
    CHECK_EQ(stub_flash_writes, 0);
}

static void own_address_124(void) {
    setup_service();
    CV(1) = 124;
    SEND(124, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
    TIMES(3) RESET();
    TIMES(5) SEND(124, 0x3F, 0x90);  // now a write to CV 64
    CHECK_EQ(CV(64), 0x90);
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
    stub_time_us += 20000;  // left service mode, but not yet back in operations mode
    SEND(124, 0x3F, 0x90);
    CHECK_EQ(speed_step_target, SPEED_STEP_FORWARD_EMERGENCY_STOP);
    IDLE();
    SEND(124, 0x3F, 0x90);
    CHECK_EQ(speed_step_target, 0x90);
    CHECK_EQ(stub_flash_writes, 1);
}

static void long_broadcast_is_no_reset(void) {
    setup_service();
    SEND(0, 0, 0);
    CHECK_EQ(speed_step_target, RUNNING);
    TIMES(5) WRITE_CV(3, 42);
    CHECK_EQ(stub_flash_writes, 0);
}

int main(int argc, char **argv) {
    static const unit_test_t tests[] = {
        {"transmission_order", transmission_order},
        {"preamble_and_length", preamble_and_length},
        {"receive_after_broken_packet", receive_after_broken_packet},
        {"ring_buffer_overflow", ring_buffer_overflow},
        {"ring_buffer_packet_is_copied", ring_buffer_packet_is_copied},
        {"speed_short", speed_short}, {"speed_long", speed_long},
        {"long_address_low_byte_255", long_address_low_byte_255},
        {"truncated_speed_short", truncated_speed_short},
        {"truncated_speed_long", truncated_speed_long},
        {"long_address_only", long_address_only},
        {"all_functions", all_functions},
        {"reset_disables_all_functions", reset_disables_all_functions},
        {"other_pins_stay_untouched", other_pins_stay_untouched}, {"mixed_outputs", mixed_outputs},
        {"function_output_depends_on_direction", function_output_depends_on_direction},
        {"motor_pwm_max_level", motor_pwm_max_level},
        {"function_long_address", function_long_address}, {"other_addresses", other_addresses},
        {"truncated_function", truncated_function},
        {"function_one_byte", function_one_byte},
        {"watchdog_needs_controller", watchdog_needs_controller},
        {"pom_write", pom_write},
        {"pom_write_bit", pom_write_bit},
        {"pom_long_address", pom_long_address},
        {"pom_repetition", pom_repetition},
        {"pom_other_instructions", pom_other_instructions},
        {"pom_not_allowed", pom_not_allowed},
        {"pom_own_address_124", pom_own_address_124},
        {"direct_write", direct_write}, {"direct_verify", direct_verify},
        {"bit_write", bit_write}, {"bit_write_invalid_value", bit_write_invalid_value},
        {"bit_write_read_only", bit_write_read_only},
        {"short_address_write", short_address_write}, {"short_address_invalid", short_address_invalid},
        {"motor_control_limits", motor_control_limits},
        {"emf_measurement_limits", emf_measurement_limits},
        {"adc_offset", adc_offset}, {"adc_offset_spikes", adc_offset_spikes},
        {"adc_offset_limit", adc_offset_limit}, {"first_boot", first_boot},
        {"normal_boot", normal_boot},
        {"packet_timeout", packet_timeout}, {"packet_timeout_limits", packet_timeout_limits},
        {"packet_timeout_invalid_packets", packet_timeout_invalid_packets},
        {"main_loop_checks_packet_timeout", main_loop_checks_packet_timeout},
        {"factory_reset", factory_reset}, {"page_preset_ignored", page_preset_ignored},
        {"single_packet_ignored", single_packet_ignored},
        {"write_without_reset", write_without_reset},
        {"idle_ends_service_mode", idle_ends_service_mode},
        {"repetition_interrupted", repetition_interrupted},
        {"timeout_ends_service_mode", timeout_ends_service_mode},
        {"other_locomotive_124", other_locomotive_124}, {"own_address_124", own_address_124},
        {"long_broadcast_is_no_reset", long_broadcast_is_no_reset},
    };
    return run_tests(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
