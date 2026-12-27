Configuration Variables (CV)
============================


.. note:: 
   
   - ``CV.h`` contains default values for every CV. When your board is still "factory new" these values are automatically written into flash. ``CV_65 == 255`` indicates a factory condition and resets all CVs to default.
   
   - Index 0 in the CV array corresponds with ``CV_1``, index 1 corresponds with ``CV_2`` and so forth.

Reset all CVs
------------------------

To reset all CVs to default, a value of ``8`` can be written to ``CV8``. Alternatively write a value of ``255`` to ``CV_65`` this will also reset all CVs to default, but only after power cycling the decoder.

Invalid values
--------------

The decoder ignores and does not acknowledge a write if the motor controller can't work with the value:

* ``CV_5``, ``CV_48``, ``CV_49``, ``CV_61`` and ``CV_175`` must not be ``0``.
* ``CV_60`` must not be ``255``.

.. _pom:

Programming on the main track (POM)
-----------------------------------

CVs can also be written on the main track, even while the locomotive is running. Reading CVs isn't possible and writing isn't acknowledged. The following CVs can only be written on the programming track:

* ``CV_1``, ``CV_17``, ``CV_18`` and ``CV_29``, because the locomotive could keep running without listening to its address anymore.
* ``CV_7`` (ADC offset adjustment) and ``CV_8`` (reset to default).

.. note::

   Most changes take effect immediately, including the speed table and the motor controller settings, so the controller can be tuned while driving. Only the timer intervals (``CV_49`` and ``CV_175``), the PWM clock divider of the motor (``CV_174``) and the PWM settings of the function outputs (``CV_112`` to ``CV_171``) take effect after power cycling the decoder. The base level factor (``CV_47``) is used the next time the motor starts.

   The proportional factors consist of two CVs each (``CV_54`` to ``CV_59``). After writing the first one, a mixture of the old and the new value is used until the second one is written, which can make the motor jerk.

Speed step configuration
------------------------

.. figure:: ../../../svg/sw/speed_table.svg
   :alt: Speed Table
   :align: center

   Speed Table

* :math:`v_{min} = CV_{2}`
* :math:`v_{mid} = 16 \cdot CV_{6}`
* :math:`v_{max} = 16 \cdot CV_{5}`

The figure above shows the speed table with the default values. :math:`v_{min}` is always at speed step 1, :math:`v_{mid}` at speed step 63 and :math:`v_{max}` at speed step 126. The setpoints in between are interpolated linearly.

CV List
-------

:math:`CV_{1}` - Basic address
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Short DCC address

:math:`CV_{2}` - :math:`v_{min}`
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Min motor voltage/speed is: :math:`v_{min} = CV_{2}`

:math:`CV_{3}` - Acceleration rate
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
The time for one discrete acceleration time step can be calculated as :math:`CV_{3} \cdot CV_{175}`.

.. note:: Base speed steps are always 128/126 steps.

:math:`CV_{4}` - Deceleration rate
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
The time for one discrete deceleration time step can be calculated as :math:`CV_{4} \cdot CV_{175}`.

.. note:: Base speed steps are always 128/126 steps.

:math:`CV_{5}` - :math:`v_{max}`
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Max motor voltage/speed is calculated as: :math:`v_{max} = 16 \cdot CV_{5}`

:math:`CV_{6}` - :math:`v_{mid}`
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Mid motor voltage/speed is calculated as: :math:`v_{mid} = 16 \cdot CV_{6}`

:math:`CV_{7}` - Version No. (Read-Only)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Writing a value of ``7`` triggers an ADC offset adjustment.

:math:`CV_{8}` - Manufacturer (Read-Only)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Default = ``13`` = Public Domain & Do-It-Yourself Decoders

Even though :math:`CV_{8}` is defined as a Read-only CV, writing a value of ``8`` resets all CV values to the default values in ``CV.h``.

:math:`CV_{9}` - Motor PWM Frequency
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
:math:`f_{PWM_{MOTOR}} = (CV_9 \cdot 100 + 10000) \, Hz`

:math:`CV_{11}` - Packet timeout
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
If no packet is received for :math:`x = CV_{11}` seconds the decoder will automatically stop the motor (Emergency Stop). Packets for other addresses count as well. The default is 5 seconds, a value of ``0`` disables the timeout.

:math:`CV_{12}` - Permitted operating modes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Currently, DCC Digital mode is the only supported mode.

:math:`CV_{17}` & :math:`CV_{18}` - 14-Bit extended/long address
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Address is only used if bit5 of :math:`CV_{29}` has a value of ``1``.

.. image:: ../../../svg/sw/Long_address.svg
   :alt: Long Address
   :align: center

Bit15 and bit14 which correspond to bit7 and bit6 of :math:`CV_{17}` are always ``1``. :math:`CV_{17} = 192` & :math:`CV_{18} = 0` is also not a valid address.
Otherwise, the valid value range of :math:`CV_{17}` ranges from ``192`` to ``231`` and ``0`` to ``255`` for :math:`CV_{18}` respectively.

:math:`CV_{29}` - Decoder Configuration
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Bit0 is can be used to reverse motor direction, i.e., ``0`` = normal, ``1`` = reverse.  
Bit5 switches between basic and extended addressing modes, i.e., ``0`` = basic address, ``1`` = extended address.
The other 6 bits are currently not in use and therefore irrelevant.

:math:`CV_{31}` & :math:`CV_{32}` - Extended CV pointer (Read-Only)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Not in use.

.. _motor_control_cvs:

:math:`CV_{47}` to :math:`CV_{62}` - Motor control
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
These CVs configure the motor controller. They are explained under :ref:`motor_control`, which also contains hints for :ref:`tuning <controller_tuning>`. Changes take effect immediately, except for :math:`CV_{47}` (the next time the motor starts) and :math:`CV_{49}` (after the decoder has been restarted).

.. list-table::
   :header-rows: 1
   :widths: 10 40 30 20

   * - CV
     - Meaning
     - Value
     - Default
   * - 47
     - Base level factor :math:`K_{FF}`
     - CV47 / 255
     - 166 (0.651)
   * - 48
     - Low-pass time constant :math:`\tau`
     - CV48 ms
     - 10 (10 ms)
   * - 49
     - Sampling time :math:`T_s`
     - CV49 ms
     - 5 (5 ms)
   * - 50
     - Integral gain :math:`K_I`
     - CV50 / 10
     - 25 (2.5)
   * - 51
     - Derivative gain :math:`K_D`
     - CV51 / 10000
     - 50 (0.005)
   * - 52
     - Upper limit of the integral part
     - 10 · CV52
     - 100 (1000)
   * - 53
     - Lower limit of the integral part
     - -10 · CV53
     - 100 (-1000)
   * - 54, 55
     - Gain :math:`K_P` at :math:`x_0`
     - 16 bit / 100
     - 7, 208 (20)
   * - 56, 57
     - Gain :math:`K_P` at :math:`x_1`
     - 16 bit / 100
     - 0, 250 (2.5)
   * - 58, 59
     - Gain :math:`K_P` at :math:`x_2`
     - 16 bit / 100
     - 0, 150 (1.5)
   * - 60
     - Position of :math:`x_1`
     - CV60 / 255
     - 13 (5.1%)
   * - 61
     - Back-EMF samples
     - CV61
     - 50
   * - 62
     - Back-EMF delay
     - CV62 µs
     - 200 (200 µs)

The proportional gains are 16-bit values, the first CV contains the high byte: :math:`K_P(x_0) = (256 \cdot CV_{54} + CV_{55}) / 100`

:math:`CV_{116}` to :math:`CV_{171}` - PWM Slice configuration
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
.. image:: ../../../svg/sw/GPIO_slices.svg
   :alt: GPIO Slices
   :align: center

Every slice controls two independent output channels, duty cycle from 0% to 100% inclusive, and can be configured with several parameters:

* Wrap (16Bit): Sets the slice time period of x cycles - effectively determining the frequency
* Clock Divider: Additional clock divider
* Level Channel A / Level Channel B (16Bit each): Determining how many of the x cycles the signal is at a high level - effectively determining the duty cycle

To see which CVs correspond to which slice and channel, it is advisable to use ``CV.h`` as a reference.

The PWM frequency is calculated as follows: :math:`f_{PWM} = \frac{48 \, \text{MHz}}{(CV_{\text{clk\_div}} + 1) \cdot (CV_{\text{wrap}} + 1)}`

The duty-cycle can be calculated as follows: :math:`D = \frac{CV_{\text{Level}}}{CV_{\text{wrap}} + 1}`


A more detailed explanation regarding PWM can be found in the `RP2040-Datasheet - Chapter 4.5 <https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf>`_.

:math:`CV_{172}` - ADC offset
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
ADC value at standstill, it is subtracted from every back-EMF measurement. A value of ``255`` (default) triggers a new measurement when the decoder starts, which then replaces the value. The measurement can also be started by writing ``7`` to :math:`CV_{7}`.

:math:`CV_{174}` - Motor PWM clock divider
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Additional clock divider for the motor PWM. The default of ``1`` results in the frequency set by :math:`CV_{9}`, higher values divide it further.

:math:`CV_{175}` - Speed helper interval
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Interval in ms at which the speed is adjusted during acceleration and deceleration, see :ref:`speed_helper`. The default is 7 ms. Changes take effect after the decoder has been restarted.
