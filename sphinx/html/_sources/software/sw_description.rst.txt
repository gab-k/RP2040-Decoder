Software Description
==============================

Overview
------------------------------

Software files high level overview:

- **core0.c / core0.h**

   - DCC packet detection & decoding
   - Programming mode (Modify and read CVs on programming track)
   - ADC-Offset measurement

- **core1.c / core1.h**

   - Motor controller, see :ref:`motor_control`
   - Acceleration and deceleration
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

Motor control
------------------------------

Core 1 controls the motor speed with a PID controller, using the back-EMF voltage of the motor as feedback. This is explained in detail on a separate page: :ref:`motor_control`.

DCC signal decoding
------------------------------

The detection of the DCC signal works by looking at every rising and falling edge and calculating the time between them. When the time between rising and falling edge is greater than 87μs, then this is equivalent to "0"; otherwise, "1". After a preamble of at least 10 "1" bits, the following bits are collected byte by byte until the end of the packet. Complete packets are stored in a ring buffer.

Decoding is done in the main loop as soon as a packet is complete. It starts with an error detection, which, when not passed, dismisses the received command. Then the address will be decoded and compared to the address stored in the configuration. If the address matches, the command/instruction will be decoded.

Only a few instructions are currently implemented; only 128 speed step instructions are supported.

**Implemented instructions:**

- ``0011-1111`` - (128 Speed Step Control) - 2 Byte length
- ``10XX-XXXX`` - (Function Group Instruction) (F0 - F12)
- ``110X-XXXX`` - Expansion Instruction  (F13 - F31)
- ``1110-GGVV`` - CV Access Instruction, long form (writing bytes and bits), see :ref:`pom`

All DCC instructions can be found in Section 9.2, 9.2.1, and 9.2.1.1 of the `NMRA Communications Standard <https://www.nmra.org/index-nmra-standards-and-recommended-practices>`_.
