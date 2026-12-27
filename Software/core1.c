//////////////////////////
//   RP2040-Decoder     //
// Gabriel Koppenstein  //
//      core1.c         //
//////////////////////////

#include "core1.h"

struct repeating_timer pid_control_timer, speed_helper_timer;
volatile bool controller_flag = false;
volatile bool speed_helper_flag = false;


// Measures Back-EMF voltage (proportional to the rotational speed of the motor) on GPIO 28 and GPIO 29 respectively (depending on direction)
float measure(uint8_t total_iterations,
              uint8_t measurement_delay_us,
              direction_t direction){
    uint32_t sum = 0;
    pwm_set_gpio_level(MOTOR_FWD_PIN, 0);
    pwm_set_gpio_level(MOTOR_REV_PIN, 0);
    // The motor is switched off when the running PWM period ends. Wait for that (the wrap sets the interrupt flag),
    // otherwise the time between switch-off and measurement would vary by up to one period.
    const uint slice = pwm_gpio_to_slice_num((direction == DIRECTION_FORWARD) ? MOTOR_FWD_PIN : MOTOR_REV_PIN);
    pwm_clear_irq(slice);
    while (!(pwm_hw->intr & (1u << slice))) {}
    if (direction == DIRECTION_FORWARD) {
        adc_select_input(FWD_V_EMF_ADC_CHANNEL);
    } else if(direction == DIRECTION_REVERSE) {
        adc_select_input(REV_V_EMF_ADC_CHANNEL);
    } else{
        set_error(INVALID_DIRECTION);
    }
    busy_wait_us(measurement_delay_us);
    adc_run(true);
    for (uint32_t i = 0; i < total_iterations; ++i) {
        sum += adc_fifo_get_blocking();
    }
    adc_run(false);
    return (float)sum / (float)total_iterations;
}

// Get speed_step_table_index depending on speed_step
uint8_t get_speed_step_table_index_of_speed_step(uint8_t speed_step) {
    // Clear direction information in bit7
    speed_step = speed_step & 0b01111111;
    // Check for Stop or Emergency Stop speed step
    if (speed_step == 0 || speed_step == 1) {
        return 0;
    }
    // In any other case i.e. speed steps 1 to 126:
    return speed_step-1;
}


// This function gets called every x milliseconds where x is CV_175.
// The purpose of this function is to implement a time delay in acceleration or deceleration
void speed_helper(controller_parameter_t * ctrl_par) {
    // Time for 1 speed step := (speed_helper timer delay)*(accel_rate) or CV_175*CV_3 or CV_175*CV_4
    const uint8_t accel_rate = CV_ARRAY_FLASH[CV_ACCELERATION_RATE];
    const uint8_t decel_rate = CV_ARRAY_FLASH[CV_DECELERATION_RATE];
    static uint8_t calls_since_last_step;
    static uint8_t speed_table_index;
    static speed_step_t previous_target;

    // Core0 can change speed_step_target at any time, only read it once
    const speed_step_t target = speed_step_target;
    const uint8_t target_index = get_speed_step_table_index_of_speed_step(target);
    const direction_t target_direction = get_direction_of_speed_step(target);
    const bool direction_changed = target_direction != ctrl_par->direction;
    const bool emergency_stop = target == SPEED_STEP_FORWARD_EMERGENCY_STOP ||
                                target == SPEED_STEP_REVERSE_EMERGENCY_STOP;

    const bool new_speed = target != previous_target && target_index != 0;
    previous_target = target;

    if (direction_changed) {
        // Always ramp up from zero in the new direction
        ctrl_par->direction = target_direction;
        reset_controller(ctrl_par);
        speed_table_index = 0;
        calls_since_last_step = 0;
    }
    else if (new_speed && ctrl_par->mode == BLOCKED_MODE) {
        // Try to start the motor again
        reset_controller(ctrl_par);
    }

    if (emergency_stop || speed_table_index == target_index) {
        // Emergency stop -> jump to index 0 without delay
        speed_table_index = target_index;
        calls_since_last_step = 0;
    }
    else {
        const bool accelerate = target_index > speed_table_index;
        const uint8_t calls_per_step = accelerate ? accel_rate : decel_rate;
        calls_since_last_step++;
        if (calls_per_step == 0) {
            // No delay configured -> jump to the target
            speed_table_index = target_index;
            calls_since_last_step = 0;
        }
        else if (calls_since_last_step >= calls_per_step) {
            if (accelerate) speed_table_index++;
            else speed_table_index--;
            calls_since_last_step = 0;
        }
    }
    ctrl_par->setpoint = ctrl_par->speed_table[speed_table_index];
}

// Helper function to adjust pwm level/duty cycle.
void adjust_pwm_level(const uint16_t level, const direction_t direction) {
    const uint16_t pwm_level = (uint32_t) level * get_motor_pwm_max_level() / MAX_LEVEL;
    if (direction == DIRECTION_FORWARD) {
        // Forward
        pwm_set_gpio_level(MOTOR_REV_PIN, 0);
        pwm_set_gpio_level(MOTOR_FWD_PIN, pwm_level);
    }
    else if (direction == DIRECTION_REVERSE){
        // Reverse
        pwm_set_gpio_level(MOTOR_FWD_PIN, 0);
        pwm_set_gpio_level(MOTOR_REV_PIN, pwm_level);
    }
}


// Returns proportional gain value corresponding to current setpoint
float get_kp(const controller_parameter_t *const ctrl_par) {
    const float sp = (float) ctrl_par->setpoint;
    if (sp < ctrl_par->pid.k_p_x_1) {
        return ctrl_par->pid.k_p_m_1 * sp + ctrl_par->pid.k_p_y_0;
    }
    return ctrl_par->pid.k_p_m_2 * (sp - ctrl_par->pid.k_p_x_1) + ctrl_par->pid.k_p_y_1;
}


// Returns the feed forward value corresponding to the current setpoint, it is added to the base level
float get_feed_fwd(const controller_parameter_t *const ctrl_par) {
    const float slope = (ctrl_par->pid.max_output - ctrl_par->base_level) / (float) ctrl_par->speed_table[126];
    return slope * (float) ctrl_par->setpoint;
}


uint16_t get_initial_level(controller_parameter_t *const ctrl_par){
    uint32_t sum = 0;
    uint32_t count = 0;
    // Entries equal to zero are unused
    for (uint32_t i = 0; i < BASE_PWM_ARR_LEN; i++) {
        if (ctrl_par->startup.base_pwm_arr[i] > 0) {
            sum += ctrl_par->startup.base_pwm_arr[i];
            count++;
        }
    }
    // No previous start available -> begin at zero and let the startup controller ramp up
    if (count == 0) {
        return 0;
    }
    return  ((sum / count)*2)/3;
}

// Controller - Startup mode
void controller_startup_mode(controller_parameter_t *const ctrl_par) {
    // startup.level is the level which was applied until this measurement, 0 if there was none yet
    const bool motor_is_moving = ctrl_par->measurement_corrected >= 7.5f;
    const bool first_call = ctrl_par->startup.level == 0;
    if (first_call) {
        ctrl_par->startup.level = get_initial_level(ctrl_par);
    }

    if (!motor_is_moving) {
        ctrl_par->startup.level += MAX_LEVEL / 250;
        if (ctrl_par->startup.level > MAX_LEVEL) {
            ctrl_par->startup.failed_starts++;
            if (ctrl_par->startup.failed_starts >= MAX_FAILED_STARTS) {
                // The motor is probably blocked, switch it off before it overheats
                LOG(1, "Motor doesn't move, switched off until the next speed command\n");
                ctrl_par->mode = BLOCKED_MODE;
                adjust_pwm_level(0, ctrl_par->direction);
                return;
            }
            // Try again with half value...
            ctrl_par->startup.level = get_initial_level(ctrl_par)/2;
        }
        adjust_pwm_level(ctrl_par->startup.level, ctrl_par->direction);
        return;
    }

    if (!first_call) {
        // Save the level which got the motor moving. On the first call the motor was still moving from before.
        ctrl_par->startup.base_pwm_arr[ctrl_par->startup.base_pwm_arr_i] = ctrl_par->startup.level;
        ctrl_par->startup.base_pwm_arr_i = (ctrl_par->startup.base_pwm_arr_i+1)%BASE_PWM_ARR_LEN;
    }
    // Keeping the motor moving takes less than starting it, k_ff accounts for that
    ctrl_par->base_level = ctrl_par->startup.k_ff * (float)ctrl_par->startup.level;
    // The motor is switched off for the measurement, continue in PID mode right away to keep it moving
    ctrl_par->mode = PID_MODE;
    ctrl_par->measurement_prev = ctrl_par->measurement;
    controller_pid_mode(ctrl_par);
}

// Controller - PID control mode
void controller_pid_mode(controller_parameter_t *const ctrl_par) {
    ctrl_par->pid.k_p = get_kp(ctrl_par);
    // Proportional part, integral part and derivative part (including digital low-pass-filter with time constant tau)
    float p = ctrl_par->pid.k_p * ctrl_par->pid.e;
    float i = ctrl_par->pid.ci_0 * (ctrl_par->pid.e + ctrl_par->pid.e_prev) + ctrl_par->pid.i_prev;
    float d = ctrl_par->pid.cd_0 * (ctrl_par->measurement - ctrl_par->measurement_prev) + ctrl_par->pid.cd_1 * ctrl_par->pid.d_prev;

    // Check for limits on the integral part
    if (i > ctrl_par->pid.int_lim_max) {
        i = ctrl_par->pid.int_lim_max;
    }
    else if (i < ctrl_par->pid.int_lim_min) {
        i = ctrl_par->pid.int_lim_min;
    }

    // Sum base level (friction) + feed forward (speed) + all controller terms (p+i+d). Limit Output from 0% to 100% duty cycle
    float output_f = ctrl_par->base_level + get_feed_fwd(ctrl_par) + p + i + d;
    if (output_f < 0) {
        output_f = 0.0f;
    }
    else if (output_f > ctrl_par->pid.max_output) {
        output_f = ctrl_par->pid.max_output;
    }

    if (LOGLEVEL >= 1) {
        static int counter = 0;
        counter++;
        if (counter > 200) {
            LOG(1, "ctrl_par error(%f) output(%f)\n", ctrl_par->pid.e, output_f);
            counter = 0;
        }
    }

    // Set PWM Level and discard results in adc fifo
    adjust_pwm_level((uint16_t) output_f, ctrl_par->direction);
    // Save previous error, integrator, differentiator values
    ctrl_par->pid.e_prev = ctrl_par->pid.e;
    ctrl_par->pid.i_prev = i;
    ctrl_par->pid.d_prev = d;
}

void reset_controller(controller_parameter_t * ctrl_par) {
    ctrl_par->pid.d_prev = 0.0f;
    ctrl_par->pid.i_prev = 0.0f;
    ctrl_par->pid.e_prev = 0.0f;
    ctrl_par->mode = STARTUP_MODE;
    ctrl_par->startup.level = 0;
    ctrl_par->startup.failed_starts = 0;
    adjust_pwm_level(0, ctrl_par->direction);
}

// General controller function gets called every x milliseconds where x is CV_49 i.e. sampling time (pid->t)
void controller_general(controller_parameter_t * ctrl_par) {
    // When setpoint == 0 there is nothing to control
    if (!ctrl_par->setpoint) {
        reset_controller(ctrl_par);
        return;
    }

    // Measure BEMF voltage and compute error
    ctrl_par->measurement = measure(ctrl_par->msr_total_iterations,
                                    ctrl_par->msr_delay_in_us,
                                    ctrl_par->direction);
    ctrl_par->measurement_corrected = ctrl_par->measurement - ctrl_par->adc_offset;
    ctrl_par->pid.e = (float) ctrl_par->setpoint - ctrl_par->measurement_corrected;

    switch (ctrl_par->mode){
        case STARTUP_MODE:
            controller_startup_mode(ctrl_par);
            break;
        case PID_MODE:
            controller_pid_mode(ctrl_par);
            break;
        case BLOCKED_MODE:
            adjust_pwm_level(0, ctrl_par->direction);
            break;
    }

    adc_fifo_drain();

    // Save measurement value
    ctrl_par->measurement_prev = ctrl_par->measurement;
}


// PID controller and measurement parameter, and speed_table initialization
void init_controller(controller_parameter_t *const ctrl_par) {
    LOG(1, "Motor controller initialization...\n")
    // General controller variables
    ctrl_par->mode = STARTUP_MODE;
    ctrl_par->measurement = 0.0f;
    ctrl_par->measurement_prev = 0.0f;
    ctrl_par->measurement_corrected = 0.0f;
    ctrl_par->setpoint = 0;
    ctrl_par->direction = get_direction_of_speed_step(speed_step_target);
    ctrl_par->base_level = 0;

    // Startup controller variables
    ctrl_par->startup.level = 0;
    ctrl_par->startup.failed_starts = 0;
    ctrl_par->startup.base_pwm_arr_i = 0;
    for (int i = 0; i < BASE_PWM_ARR_LEN; ++i) {
        ctrl_par->startup.base_pwm_arr[i] = 0;
    }

    // PID controller variables
    ctrl_par->pid.e_prev = 0.0f;
    ctrl_par->pid.i_prev = 0.0f;
    ctrl_par->pid.d_prev = 0.0f;
    ctrl_par->pid.max_output = (float) MAX_LEVEL;
    // Has to match the timer of the controller, which is only set up once
    ctrl_par->pid.t = (float) CV_ARRAY_FLASH[CV_PID_SAMPLING_TIME] / 1000;

    load_controller_cvs(ctrl_par);

    LOG(1, "Motor controller initialization done!\n")
}

void load_controller_cvs(controller_parameter_t *const ctrl_par) {
    // Motor PWM frequency
    const uint16_t wrap_counter = get_motor_pwm_max_level() - 1;
    pwm_set_wrap(pwm_gpio_to_slice_num(MOTOR_FWD_PIN), wrap_counter);
    pwm_set_wrap(pwm_gpio_to_slice_num(MOTOR_REV_PIN), wrap_counter);

    // Startup controller
    ctrl_par->startup.k_ff = (float) CV_ARRAY_FLASH[CV_FEED_FORWARD]/255;

    // Measurement variables
    ctrl_par->adc_offset = (float) CV_ARRAY_FLASH[CV_ADC_OFFSET];
    ctrl_par->msr_total_iterations = CV_ARRAY_FLASH[CV_EMF_ITERATIONS];
    ctrl_par->msr_delay_in_us = CV_ARRAY_FLASH[CV_EMF_DELAY];

    // Speed table
    // Calculate speed setpoint table according to V_min, V_max and V_mid CVs
    const double v_min = (double) CV_ARRAY_FLASH[CV_V_MIN];
    const double v_mid = (double) CV_ARRAY_FLASH[CV_V_MID] * 16;
    const double v_max = (double) CV_ARRAY_FLASH[CV_V_MAX] * 16;

    // V_min is reached at speed step 1, V_mid at 63 and V_max at 126
    const double m_1 = (v_mid - v_min) / (63 - 1);
    const double m_2 = (v_max - v_mid) / (126 - 63);
    ctrl_par->speed_table[0] = 0;
    for (uint8_t i = 1; i < 64; ++i) {
        ctrl_par->speed_table[i] = (uint16_t) lround(m_1 * (i - 1) + v_min);
    }
    for (uint8_t i = 64; i < 127; ++i) {
        ctrl_par->speed_table[i] = (uint16_t) lround(m_2 * (i - 63) + v_mid);
    }

    // PID controller
    ctrl_par->pid.k_i = (float) CV_ARRAY_FLASH[CV_PID_I_FACTOR] / 10;
    ctrl_par->pid.k_d = (float) CV_ARRAY_FLASH[CV_PID_D_FACTOR] / 10000;
    ctrl_par->pid.tau = (float) CV_ARRAY_FLASH[CV_PID_TAU] / 1000;
    ctrl_par->pid.ci_0 = (ctrl_par->pid.k_i * ctrl_par->pid.t) / 2;
    ctrl_par->pid.cd_0 = -(2 * ctrl_par->pid.k_d) / (2 * ctrl_par->pid.tau + ctrl_par->pid.t);
    ctrl_par->pid.cd_1 = (2 * ctrl_par->pid.tau - ctrl_par->pid.t) / (2 * ctrl_par->pid.tau + ctrl_par->pid.t);
    ctrl_par->pid.int_lim_max = 10 * (float) CV_ARRAY_FLASH[CV_PID_INTEGRAL_LIMIT_POS];
    ctrl_par->pid.int_lim_min = -10 * (float) CV_ARRAY_FLASH[CV_PID_INTEGRAL_LIMIT_NEG];
    ctrl_par->pid.k_p_x_1_shift = (float) CV_ARRAY_FLASH[CV_PID_KP_X1_SHIFT] / 255.0f;
    ctrl_par->pid.k_p_x_1 = (float) ctrl_par->speed_table[126] * ctrl_par->pid.k_p_x_1_shift;
    ctrl_par->pid.k_p_x_2 = (float) ctrl_par->speed_table[126] * (1.0f - ctrl_par->pid.k_p_x_1_shift);
    ctrl_par->pid.k_p_y_0 = (float) get_16bit_CV(CV_PID_KP_X0) / 100.0f;
    ctrl_par->pid.k_p_y_1 = (float) get_16bit_CV(CV_PID_KP_X1) / 100.0f;
    ctrl_par->pid.k_p_y_2 = (float) get_16bit_CV(CV_PID_KP_X2) / 100.0f;
    ctrl_par->pid.k_p_m_1 = (ctrl_par->pid.k_p_y_1 - ctrl_par->pid.k_p_y_0) / ctrl_par->pid.k_p_x_1;
    ctrl_par->pid.k_p_m_2 = (ctrl_par->pid.k_p_y_2 - ctrl_par->pid.k_p_y_1) / ctrl_par->pid.k_p_x_2;
}

bool controller_timer_callback(__unused struct repeating_timer *t) {
    controller_flag = true;
    __sev();    // The timer interrupt runs on core0, wake up core1
    return true;
}

bool speed_helper_timer_callback(__unused struct repeating_timer *t) {
    speed_helper_flag = true;
    __sev();
    return true;
}


void core1_entry() {
    LOG(1, "core1 Initialization...\n");

    flash_safe_execute_core_init_done = flash_safe_execute_core_init();
    if (flash_safe_execute_core_init_done != true){
        set_error(FLASH_SAFE_EXECUTE_CORE_INIT_FAILURE);
        panic("Error calling flash_safe_execute_core_init() on core1!");
        return;
    }

    // Wait for core0 to finish CV check (see main() in core0.c)
    LOG(1, "Waiting for CV check flag...\n");
    while(!cv_setup_check_done){
        tight_loop_contents();
    }

    controller_parameter_t control_parameter;
    controller_parameter_t *ctrl_par = &control_parameter;
    init_controller(ctrl_par);
    
    struct repeating_timer timer_controller, timer_speed_helper;
    add_repeating_timer_ms(-CV_ARRAY_FLASH[CV_PID_SAMPLING_TIME], controller_timer_callback, NULL, &timer_controller);
    add_repeating_timer_ms(-CV_ARRAY_FLASH[CV_SPEED_HELPER_DELAY], speed_helper_timer_callback, NULL, &timer_speed_helper);

    LOG(1, "core1 initialization done!\n");

    // Endless loop
    while (true) {
        // The flags are cleared first, so that a timer which expires during processing isn't missed
        if (controller_flag) {
            controller_flag = false;
            if (cvs_changed) {
                cvs_changed = false;
                load_controller_cvs(ctrl_par);
            }
            controller_general(ctrl_par);
            motor_control_ran = true;  // Core0 only updates the watchdog when this is set
        }
        else if (speed_helper_flag) {
            speed_helper_flag = false;
            speed_helper(ctrl_par);
        }
        else {
            // Sleep until a timer sets one of the flags. If that happened since the checks above, this returns immediately.
            __wfe();
        }
    }
}
