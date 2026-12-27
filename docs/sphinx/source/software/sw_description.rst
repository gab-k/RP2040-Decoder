Software Description
==============================

Overview
------------------------------

Software files high level overview:

- **core0.c / core0.h**

   - DCC packet detection & decoding
   - Programming mode (Modify and read CVs on programming track)
   - ADC-Offset measurement

- **core1.c / core0.h**

   - PID motor controller
   - Back-EMF voltage measurement

- **shared.c / shared.h** (used by both cores)

   - Error handling
   - Helper functions for retrieving CV's

- **CV.h**
  
   - Default configuration variables

- **CMakeLists.txt**

   - CMake version, SDK version, C standard version
   - Board definitions
   - Compile/Build options
   - Sources files, header files
   - Debug logging configuration (via stdio using UART/USB)
   - Linked libraries

- **RP2040-Decoder-board-USB.h / RP2040-Decoder-board-Legacy.h**
   
   - Flash Size
   - Pin definitions

      - LED pin when available
      - UART_TX/UART_RX pins when used for logging
      - DCC input pin
      - Motor Control PWM pins
      - ADC pins

- **post_build.cmake**
   
   - Post build script for checking whether the size of the binary is within the limits of the flash size minus one sector (used for storing CVs).

- **pico_sdk_import.cmake**
   
   - Helps to locate and import the Pico SDK

The `Raspberry Pi Pico SDK <https://datasheets.raspberrypi.com/pico/raspberry-pi-pico-c-sdk.pdf>`_ is a dependency of the decoder software. The SDK provides abstraction to a higher level, so hopefully, in combination with the comments included in header and source files, the code is easy enough to understand.

Control Loop & Digital Controller
------------------------------------

.. figure:: ../../../svg/sw/Block_Diagram_Control_Loop.svg
   :alt: Block Diagram - Control Loop
   :align: center

   Control Loop - Block diagram

The block diagram above shows the (simplified) control loop. The actual digital controller block is explained below.

The *Speed Helper* block effectively sets the setpoint of the controller according to the CV configured acceleration and deceleration rates and actual target speedstep.

For feedback the back EMF voltage *V_EMF* is measured via voltage divider and ADC. *V_EMF* is proportional to the motor speed.


While the central component is the PID controller, there is an additional block called `Feed-forward <https://en.wikipedia.org/wiki/Feed_forward_(control)>`_ that has an impact on the control output variable. The Feed-forward block adds an additional offset to the output depending on the setpoint; this is done to achieve better control. A more detailed explanation regarding Feed-forward can be found below. The speed helper block corresponds to the :c:func:`speed_helper()` function, which delays changing the setpoint according to the configured deceleration/acceleration rates.

.. figure:: ../../../svg/sw/Block_Diagram_Digital_Controller.svg
   :alt: Block Diagram - Digital Controller
   :align: center

   Digital Controller - Block diagram

The controller is divided into two parts, depending on whether the motor is stationary or in motion.
Either the startup controller or the PID controller is active, unless the motor is stopped or blocked.

The startup controller handles overcoming friction of the motor, and finding a base PWM level for overcoming friction.
The base PWM level is equivalent to a certain PWM duty cycle.
The base level gets saved and added to the output of the PID controller which handles motor control when the motor is in motion.
This means the actual output of the PID controller is the sum of the PID output, the base PWM level and a value which depends on the setpoint, see :ref:`feed forward <feed_forward>`.
The benefit of doing this is that the PID controller does not have to work in the non linear friction region of the motor, improving control performance.


Speed Table Initialization
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The speed table is a crucial component of the motor control system, as it translates the 128 speed steps received from the DCC controller into specific setpoints for the PID controller. This table is initialized once at startup in the :c:func:`init_controller` function. The shape of the speed curve can be configured using three CV values: `V_min` (CV2), `V_mid` (CV6), and `V_max` (CV5).

- **V_min (CV2):** Defines the starting voltage (setpoint) for the first speed step.
- **V_mid (CV6):** Sets the voltage at the midpoint of the speed range (speed step 63).
- **V_max (CV5):** Determines the maximum voltage at the highest speed step (126).

The speed table is calculated with two linear interpolations: one from `V_min` to `V_mid` and another from `V_mid` to `V_max`. This creates a two-segment linear speed curve, which allows for a non-linear relationship between the speed step and the motor voltage. For example, you can have a gentle acceleration at low speeds and a more aggressive one at higher speeds.

The :c:func:`speed_helper` function then uses this table to gradually adjust the setpoint based on the configured acceleration and deceleration rates.


Startup Controller
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The startup controller is used when the motor is stationary to find the minimum PWM level required to overcome static friction. This process is not retained on a power cycle.

The initial PWM level for the startup sequence is determined as follows:

- If previous successful startup levels are saved in memory, the controller calculates their average, :math:`\bar{b}`, and sets the initial PWM level to :math:`\frac{2}{3} \cdot \bar{b}`.
- If no previous levels are saved, the initial PWM level is 0.

The ramp-up begins one step above the initial level.

From this starting point, the controller progressively ramps up the duty cycle until motor movement is detected. The ramp-up is not smooth but occurs in steps, with the step size determined by the maximum PWM level (which is a function of the PWM frequency).

If the PWM level reaches its maximum without motor movement, the controller reduces the starting level by half and retries.

After three failed starts (up to about 4 seconds with default settings) the motor is probably blocked and gets switched off, so that it doesn't overheat. It stays off until the decoder receives a different speed step or direction. Repeated packets with the same speed step don't start it again.

Once movement is detected (via back-EMF voltage), the PWM `level` which got the motor moving is saved as a new base value for future startups. This value is also multiplied by `K_FF` (from CV47) and used as the base level of the :ref:`feed forward <feed_forward>` block. The PID controller takes over immediately, so that the motor stays powered.

If the motor is still moving when the startup controller begins, no new base value is saved and the initial PWM level is used for the feed-forward block.



PID Controller
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. figure:: ../../../svg/sw/Block_Diagram_PID.svg
   :alt: PID Controller figure
   :align: center

   PID Controller

The block diagram above shows the PID controller in the s-domain. The derivative part contains an additional digital low-pass filter used to filter out high-frequency noise.

.. math::

   \text{Output} &= E \cdot \left(K_P + \frac{K_I}{s} + \frac{K_D \cdot s}{s \tau + 1}\right) = P + I + D \\
   P &= E \cdot K_P \\
   I &= E \cdot \frac{K_I}{s} \\
   D &= E \cdot \frac{K_D \cdot s}{s \tau + 1}

With :math:`T_s` being the sampling time / controller update rate / time step of the discrete system.
And :math:`\tau` being the filter time constant of the digital filter

The continuous-time system representation can now be transformed into a discrete-time representation using `bilinear transform <https://en.wikipedia.org/wiki/Bilinear_transform>`_ :math:`s = \frac{2 \cdot (z - 1)}{T_s \cdot (z + 1)}`.

This results in the following difference equations which are then implemented in software:

.. math::
   
   p_n &= K_P \cdot e_n \\
   i_n &= \frac{K_I \cdot T_s}{2} \cdot \left(e_n + e_{n-1}\right) + i_{n-1} \\
   d_n &= \frac{-2 K_D \cdot \left(y_n - y_{n-1}\right) + \left(2 \tau - T_s\right) \cdot d_{n-1}}{2 \tau + T_s} \\
   \text{output}_n &= p_n + i_n + d_n

With :math:`e_n` being the error (setpoint - measurement) and :math:`y_n` being the measurement.

.. note::
   - Instead of using the derivative of error like in the block diagram, the derivative on measurement is used, which is why :math:`d_n` contains :math:`-\left(y_n - y_{n-1}\right)` instead of :math:`e_n - e_{n-1}`. This is done to prevent a high derivative part in the event of a large change in setpoint.
   - The base level and the :ref:`feed forward <feed_forward>` value are added to the actual output as well, meaning the formula above only shows the actual PID control part without feed forward. 


Gain Scheduling
^^^^^^^^^^^^^^^^^^^^

.. figure:: ../../../svg/sw/adaptive_kp.svg
   :alt: Gain Scheduling figure
   :align: center
   
   Gain Scheduling

Another aspect to consider is the implementation of `gain scheduling <https://en.wikipedia.org/wiki/Gain_scheduling>`_. K\ :sub:`P` is a function of the current setpoint. Often it is favorable to have a higher proportional gain K\ :sub:`P` for slow speeds, achieving better control results. The illustration above shows the default setting for K\ :sub:`P`. CV_54 & CV_55 are used to set K\ :sub:`P` @ x\ :sub:`0`, CV_56 & CV_57 for K\ :sub:`P` @ x\ :sub:`1`, and CV_58 & CV_59 for K\ :sub:`P` @ x\ :sub:`2`. Additionally, CV_60 is used to shift x\ :sub:`1` from the leftmost point (0% = 0/255) to the rightmost point (100% = 255/255).

The :c:func:`get_kp()` function implements this gain scheduling. It calculates the proportional gain `K_p` based on the current setpoint `sp`. The function uses two different linear equations to determine `K_p`, depending on whether the setpoint is above or below the `k_p_x_1` threshold. This creates a piecewise linear function for `K_p`, allowing for different gain characteristics at different speed ranges.

The parameters for these linear equations (`k_p_m_1`, `k_p_m_2`, `k_p_y_0`, `k_p_y_1`) are pre-calculated in the :c:func:`init_controller` function based on the corresponding CV values.


.. _feed_forward:

Feed-forward
^^^^^^^^^^^^^^^^^^

As previously mentioned, to achieve better control, `Feed-forward <https://en.wikipedia.org/wiki/Feed_forward_(control)>`_ is used.
In essence this means that the output of the PID controller is not only the sum of the proportional, integral, and derivative parts, but also the base PWM level and the feed-forward value.
The base level :math:`b` covers friction. The feed-forward value :math:`\text{ff}` covers the additional PWM level the motor needs for the current setpoint :math:`r`. Together they form a line from the base level at standstill to the maximum PWM level at the highest speed step, so that the PID controller only has to correct the remaining difference in either direction:

.. math::

   b = K_{FF} \cdot \text{level} \qquad \text{ff} = \left(\text{PWM}_{max} - b\right) \cdot \frac{r}{r_{126}}

The startup controller provides the `level` at which the motor started moving. Keeping a motor moving takes less than starting it, `K_FF` (CV_47 / 255) accounts for that.


Speed Helper
^^^^^^^^^^^^^^^^^^

The :c:func:`speed_helper` function is responsible for implementing smooth acceleration and deceleration. It is called by a repeating timer, with the interval configured by CV175. This function acts as a temporal filter for the speed setpoint.

Instead of instantly changing the motor's setpoint to the new target speed step, the :c:func:`speed_helper` function gradually increments or decrements the current setpoint based on the acceleration (CV3) and deceleration (CV4) rates. These CVs determine how many calls to :c:func:`speed_helper` are needed for a single speed step change. For example, if the acceleration rate is set to 5, the :c:func:`speed_helper` must be called 5 times before the setpoint is incremented to the next speed step. This creates a time-based acceleration/deceleration curve.

The function also handles direction changes. If a direction change is detected, the motor is switched off and accelerates from zero in the new direction with the configured acceleration rate.


Back-EMF voltage measurement
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

To provide a feedback signal proportional to the motor speed, the ADC is used to measure the `Back-EMF voltage <https://en.wikipedia.org/wiki/Counter-electromotive_force>`_. The measurement works by setting the PWM duty cycle to 0%, waiting for the running PWM period to end and then for a certain delay time (CV_62), and then measuring x times (x = CV_61). The ADC input channel is selected based on the motor's direction (forward or reverse). The average of all measured values is fed back into the control algorithm. Considering default settings (200us delay, 50 samples, ~2µs sampling time), the complete measurement run, including averaging, takes about 0.3ms to 0.35ms, which effectively reduces the maximum possible duty cycle to about 93% to 94%.

DCC signal decoding
------------------------------

The detection of the DCC signal works by looking at every rising and falling edge and calculating the time between them. When the time between rising and falling edge is greater than 87μs, then this is equivalent to "0"; otherwise, "1". After a preamble of at least 10 "1" bits, the following bits are collected byte by byte until the end of the packet. Complete packets are stored in a ring buffer.

Decoding is done in the main loop as soon as a packet is complete. It starts with an error detection, which, when not passed, dismisses the received command. Then the address will be decoded and compared to the address stored in the configuration. If the address matches, the command/instruction will be decoded.

Only a few instructions are currently implemented; only 128 speed step instructions are supported.

**Implemented instructions:**

- ``0011-1111`` - (128 Speed Step Control) - 2 Byte length
- ``10XX-XXXX`` - (Function Group Instruction) (F0 - F12)
- ``110X-XXXX`` - Expansion Instruction  (F13 - F31)

All DCC instructions can be found in Section 9.2, 9.2.1, and 9.2.1.1 of the `NMRA Communications Standard <https://www.nmra.org/index-nmra-standards-and-recommended-practices>`_.
