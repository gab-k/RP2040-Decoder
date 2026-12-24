// DCC packet handling in core0.c. Static functions are reached by inclusion.
#define main firmware_main
#include "core0.c"
#undef main
#include "shared.c"
#include "check.h"

void core1_entry(void) {}

static const speed_step_t RUNNING = SPEED_STEP_FORWARD_015;

static void setup(void) {
    CV_ARRAY_FLASH = CV_ARRAY_DEFAULT;  // short address 3
    speed_step_target = speed_step_target_prev = RUNNING;
}

static void setup_long(uint16_t address) {
    setup();
    CV_ARRAY_DEFAULT[28] |= 0x20;
    CV_ARRAY_DEFAULT[16] = 0xC0 | (address >> 8);
    CV_ARRAY_DEFAULT[17] = address & 0xFF;
}

// Takes bytes in transmission order and appends the checksum.
static void send(const uint8_t *bytes, size_t count) {
    dcc_packet_t packet = {.length = count + 1};
    uint8_t checksum = 0;
    for (size_t i = 0; i < count; i++) {
        packet.data[count - i] = bytes[i];
        checksum ^= bytes[i];
    }
    packet.data[0] = checksum;
    stub_time_us += 8000;  // typical packet duration
    evaluate_packet(&packet);
}
#define SEND(...) send((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

// Maps F13 to GPIO 2 (PWM, level 100) in both directions so it can be observed.
static void map_f13(void) {
    memset(&CV_ARRAY_DEFAULT[256], 0, 256);
    CV_ARRAY_DEFAULT[111 + 3] = 1u << 2;
    CV_ARRAY_DEFAULT[13 * 8 + 256 + 3] = CV_ARRAY_DEFAULT[13 * 8 + 260 + 3] = 1u << 2;
    level_table[2] = 100;
}

static void speed_short(void) {
    setup();
    SEND(3, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
}

static void truncated_speed_short(void) {
    setup();
    SEND(3, 0x3F);  // the checksum 0x3C must not become the speed
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void truncated_speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F);
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void long_address_only(void) {
    setup_long(255);
    SEND(0xC0, 0xFF);  // checksum 0x3F looks like a speed instruction
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void function_f13(void) {
    setup();
    map_f13();
    SEND(3, 0xDE, 0x01);
    CHECK_EQ(stub_pwm_level[2], 100);
    SEND(3, 0xDE, 0x00);
    CHECK_EQ(stub_pwm_level[2], 0);
}

static void truncated_function(void) {
    setup();
    map_f13();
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

// Service mode, NMRA S-9.2.3 sections C and E

static uint8_t cv_sector[FLASH_SECTOR_SIZE];

static void setup_service(void) {
    memset(cv_sector, 0xFF, sizeof(cv_sector));
    memcpy(cv_sector, CV_ARRAY_DEFAULT, sizeof(CV_ARRAY_DEFAULT));
    stub_flash_sector = cv_sector;
    CV_ARRAY_FLASH = cv_sector;
    speed_step_target = speed_step_target_prev = RUNNING;
}

#define CV(number) cv_sector[(number) - 1]
#define RESET() SEND(0, 0)
#define IDLE() SEND(0xFF, 0)
#define WRITE_CV(number, value) SEND(0x7C | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)
#define VERIFY_CV(number, value) SEND(0x74 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, value)
#define VERIFY_BIT(number, bit, value) \
    SEND(0x78 | ((number) - 1) >> 8, ((number) - 1) & 0xFF, 0xE0 | (value) << 3 | (bit))
#define TIMES(count) for (int i_ = 0; i_ < (count); i_++)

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
        {"speed_short", speed_short}, {"speed_long", speed_long},
        {"truncated_speed_short", truncated_speed_short},
        {"truncated_speed_long", truncated_speed_long},
        {"long_address_only", long_address_only},
        {"function_f13", function_f13}, {"truncated_function", truncated_function},
        {"function_one_byte", function_one_byte},
        {"direct_write", direct_write}, {"direct_verify", direct_verify},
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
