.. _motor_control:

Motor Control
==============================

The decoder measures the speed of the motor and adjusts the motor voltage until the speed matches the speed step sent by the command station. A locomotive therefore keeps its speed uphill, downhill and with a heavy train.

All of this runs on core 1 and is implemented in ``core1.c``. This page follows the signal from the received speed step to the motor. The formulas and default values of the controller CVs are listed under :ref:`CV47 to CV62 <motor_control_cvs>`.

Overview
------------------------------

.. figure:: ../../../svg/sw/Block_Diagram_Control_Loop.svg
   :alt: Block Diagram - Control Loop
   :align: center

   Control loop (simplified)

1. The :ref:`speed helper <speed_helper>` moves the *setpoint* towards the target speed step, at the configured acceleration or deceleration rate.
2. The :ref:`back-EMF voltage <back_emf>` of the motor is measured. It is proportional to the motor speed and is the *measurement*.
3. The motor controller calculates a new *PWM level* from the setpoint and the *error*, which is the difference between setpoint and measurement.

Two repeating timers trigger these tasks:

.. list-table::
   :header-rows: 1
   :widths: 30 20 20 30

   * - Function
     - Interval
     - Default
     - Task
   * - :c:func:`controller_general`
     - CV49
     - 5 ms
     - Steps 2 and 3
   * - :c:func:`speed_helper`
     - CV175
     - 7 ms
     - Step 1

The timers only set a flag and wake up core 1, the work is done in its main loop. Core 1 sleeps the rest of the time. The controller goes first if both are due. Core 0 only updates the watchdog when the controller has run, so the decoder restarts if motor control hangs for 5 seconds.

Units
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The controller calculates with raw values instead of volts or revolutions per minute:

- **Setpoint, measurement and error** are in ADC counts. The ADC has 12 bits, so the range is 0 to 4095.
- **PWM level** is the duty cycle on a scale from 0 (0%) to :math:`\text{PWM}_{max} = 5000` (100%), which is defined as ``MAX_LEVEL``.

:c:func:`adjust_pwm_level` converts the PWM level to the number of clock cycles needed by the PWM hardware, which depends on the system clock and the PWM frequency (CV9). The controller itself always uses the same scale, so the PID gains and the integral limits don't have to be adjusted when the PWM frequency is changed.


From speed step to setpoint
------------------------------

Speed table
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The speed table contains the setpoint for each of the 126 speed steps. Index 0 is standstill. It is calculated by :c:func:`load_controller_cvs` when the decoder starts and after CVs have changed, from three points which are connected by straight lines:

.. list-table::
   :header-rows: 1
   :widths: 25 25 50

   * - Speed step
     - Setpoint
     - Default
   * - 1
     - CV2
     - 8
   * - 63
     - 16 · CV6
     - 16 · 63 = 1008
   * - 126
     - 16 · CV5
     - 16 · 100 = 1600

.. figure:: ../../../svg/sw/speed_table.svg
   :alt: Speed Table
   :align: center

   Speed table with default values

A lower CV6 gives finer control at low speeds. Note that CV2 isn't multiplied by 16.


.. _speed_helper:

Acceleration and deceleration
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The setpoint doesn't jump to the target. Instead :c:func:`speed_helper` moves it through the speed table one step at a time, and CV3 (acceleration) and CV4 (deceleration) set how many calls it takes per step:

.. math::

   t_{step} = CV_{3} \cdot CV_{175} \, \text{ms} \qquad \text{or} \qquad t_{step} = CV_{4} \cdot CV_{175} \, \text{ms}

With CV3 = 5 and the default CV175 = 7 one step takes 35 ms, and accelerating from standstill to speed step 126 takes about 4.4 seconds. With a value of 0, the default for CV3 and CV4, the setpoint jumps to the target right away.

Two cases don't follow the normal ramp:

- **Emergency stop:** The setpoint jumps to 0, whatever CV4 is set to. This also happens when no DCC packets are received for the time configured in CV11.
- **Direction change:** The motor is switched off without a deceleration ramp. It then accelerates from zero in the new direction, using CV3.


.. _back_emf:

Back-EMF measurement
------------------------------

A turning motor generates a voltage which is proportional to its speed, the `back-EMF voltage <https://en.wikipedia.org/wiki/Counter-electromotive_force>`_. It can only be measured while the motor isn't powered, so every controller run begins with a short break. :c:func:`measure` does the following:

1. Set the PWM level to 0 and wait for the end of the running PWM period (up to 40 µs at 25 kHz).
2. Wait for the delay set in CV62 (default 200 µs), so that the voltage caused by switching off the motor can decay.
3. Take the number of samples set in CV61 (default 50, about 2 µs each) and return their average. The direction determines which side of the motor is measured.

:c:func:`controller_general` then subtracts the ADC offset (CV172), the value which is measured at standstill.

The motor is unpowered for 0.3 ms to 0.35 ms per measurement. With a measurement every 5 ms this limits the effective duty cycle to about 93% to 94%. A longer delay, more samples or a shorter sampling time (CV49) reduce it further.


Operating modes
------------------------------

.. figure:: ../../../svg/sw/Controller_Modes.svg
   :alt: State diagram of the controller modes
   :align: center

   Controller modes

A motor needs a higher PWM level to start than to keep moving, because static friction is higher than sliding friction. The controller therefore uses separate modes for starting and for driving. Whenever the setpoint is 0, the motor is off and the controller is reset, so every start begins in startup mode.

Startup mode
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

:c:func:`controller_startup_mode` increases the PWM level until the motor moves:

1. **Initial level:** The levels of the last 16 successful starts are kept in RAM, and the ramp begins at 2/3 of their average. After a power cycle there are none and the ramp begins at 0.
2. **Ramp:** The level rises by 1/250 of the maximum level with every controller run. From 0 to 100% this takes 1.25 seconds with default settings.
3. **Movement:** The motor is considered to be moving when the measurement is at least 7.5 ADC counts above the offset. The level which got it moving is stored for future starts and determines the :ref:`base level <feed_forward>`. PID mode takes over in the same controller run, so that the motor stays powered.

If the motor is still turning when startup mode begins, for example when it is started again while coasting, PID mode takes over immediately. The base level is then calculated from the initial level and nothing is stored.

Blocked mode
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

If the ramp reaches the maximum level without movement, the start has failed. The next attempt begins at half of the initial level. After three failed starts (up to about 4 seconds with default settings) the motor is probably blocked and is switched off, so that it doesn't overheat.

The motor stays off until the decoder receives a different speed step or direction. Command stations repeat the current speed step all the time, these repeated packets don't start the motor again.

PID mode
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

:c:func:`controller_pid_mode` controls the speed of the moving motor, see the next section.


Speed control in PID mode
------------------------------

.. figure:: ../../../svg/sw/Block_Diagram_PID.svg
   :alt: Block diagram of the output calculation in PID mode
   :align: center

   Calculation of the PWM level in PID mode

The PWM level is the sum of five parts, limited to the range from 0 to the maximum level:

.. math::

   \text{output}_n = \underbrace{b + \text{ff}_n}_{\text{estimate}} + \underbrace{p_n + i_n + d_n}_{\text{correction}}

Base level and feed-forward estimate the level needed for the setpoint. The PID controller corrects the rest, which depends on the load, the track voltage and the motor.


.. _feed_forward:

Base level and feed-forward
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. figure:: ../../../svg/sw/feed_forward.svg
   :alt: Base level and feed-forward over the setpoint
   :align: center

   Base level and feed-forward with default values, for a motor which started moving at a level of 1200

The base level :math:`b` covers friction. It is calculated from the level at which the motor started moving. Since less is needed to keep it moving, that level is multiplied by :math:`K_{FF} = CV_{47} / 255`:

.. math::

   b = K_{FF} \cdot \text{level}_{start}

The `feed-forward <https://en.wikipedia.org/wiki/Feed_forward_(control)>`_ value :math:`\text{ff}` covers the speed. It rises linearly with the setpoint :math:`r`, so that both together reach the maximum level at the setpoint of the highest speed step :math:`r_{126}`:

.. math::

   \text{ff}_n = \left(\text{PWM}_{max} - b\right) \cdot \frac{r_n}{r_{126}}

The base level stays the same until the next start, the feed-forward value follows the setpoint.


PID controller
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Each part of the PID controller reacts to a deviation in a different way:

- **Proportional (P)** reacts to the current error.
- **Integral (I)** adds up the error over time and removes the deviation which remains otherwise. It is limited by CV52 and CV53, so that it can't grow without bounds while the motor is unable to reach the setpoint.
- **Derivative (D)** counteracts fast speed changes. A low-pass filter with the time constant :math:`\tau` (CV48) reduces measurement noise.

The controller calculates them as follows, with the error :math:`e_n`, the measurement :math:`y_n` and the sampling time :math:`T_s` (CV49):

.. math::

   e_n &= r_n - (y_n - \text{offset}) \\
   p_n &= K_P(r_n) \cdot e_n \\
   i_n &= i_{n-1} + \frac{K_I \cdot T_s}{2} \cdot \left(e_n + e_{n-1}\right) \\
   d_n &= \frac{\left(2 \tau - T_s\right) \cdot d_{n-1} - 2 K_D \cdot \left(y_n - y_{n-1}\right)}{2 \tau + T_s}

The derivative part uses the measurement instead of the error. Otherwise every change of the setpoint would cause a jump in the output.

.. admonition:: Where the equations come from

   In the s-domain the controller, with the derivative on measurement, is

   .. math::

      \text{PID}(s) = \left(K_P + \frac{K_I}{s}\right) \cdot E(s) - \frac{K_D \cdot s}{\tau s + 1} \cdot Y(s)

   The `bilinear transform <https://en.wikipedia.org/wiki/Bilinear_transform>`_ :math:`s = \frac{2 \cdot (z - 1)}{T_s \cdot (z + 1)}` turns this into the difference equations above. The constant factors ``ci_0``, ``cd_0`` and ``cd_1`` are calculated in :c:func:`load_controller_cvs`.


Gain scheduling
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. figure:: ../../../svg/sw/adaptive_kp.svg
   :alt: Proportional gain over the setpoint
   :align: center

   Proportional gain with default values

At low speeds a higher proportional gain often gives better results, at high speeds the same gain would be too much. :math:`K_P` therefore depends on the setpoint (`gain scheduling <https://en.wikipedia.org/wiki/Gain_scheduling>`_). :c:func:`get_kp` interpolates linearly between three points:

.. list-table::
   :header-rows: 1
   :widths: 15 50 35

   * - Point
     - Setpoint
     - :math:`K_P`
   * - :math:`x_0`
     - 0
     - CV54 / CV55
   * - :math:`x_1`
     - :math:`r_{126} \cdot CV_{60} / 255`
     - CV56 / CV57
   * - :math:`x_2`
     - :math:`r_{126}`
     - CV58 / CV59


.. _controller_tuning:

Tuning
------------------------------

Try the default values first. If the motor doesn't run well, change one thing at a time and write down the old value. Changes take effect immediately, also while driving (see :ref:`pom`). CV47 is used the next time the motor starts, CV49 and CV175 only after the decoder has been restarted.

A useful order is: speed range (CV2, CV5, CV6), then base level (CV47), then the PID gains. The following list contains starting points, the best values depend on the motor.

**Highest speed step is too fast or too slow**
   Change CV5. If the motor already runs at the maximum PWM level, a higher value doesn't make it faster.

**Jumps forward when starting, then slows down**
   Lower CV47, the base level is too high.

**Stops again right after starting**
   Raise CV47, the base level is too low. Raise CV2 if this only happens at the lowest speed steps.

**Jerks or oscillates at low speed**
   Lower :math:`K_P` at :math:`x_0` (CV54/55) and :math:`x_1` (CV56/57).

**Oscillates at high speed**
   Lower :math:`K_P` at :math:`x_2` (CV58/59).

**Speed swings slowly around the target**
   Lower :math:`K_I` (CV50).

**Slows down under load and recovers slowly**
   Raise :math:`K_I` (CV50) or :math:`K_P`.

**Slows down under load and doesn't recover**
   Raise the positive integral limit (CV52). This doesn't help if the PWM level is already at its maximum.

**Startup mode ends although the motor doesn't move**
   Repeat the ADC offset measurement by writing ``7`` to CV7, with the motor standing still.

With logging enabled, the decoder regularly prints the current error and PWM level in PID mode, see :ref:`logging`.
