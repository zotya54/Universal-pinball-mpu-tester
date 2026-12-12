    * UNIVERSAL PINBALL MPU IN-CIRCUIT TESTER (ARDUINO MEGA 2560 + LCD KEYPAD SHIELD)
 * ======================================================================================
 * Supported Architectures:
 *   1. Bally / Stern (MPU-17, MPU-35, MPU-100, MPU-200) - 6800 / 6802 / 6808
 *   2. Williams (System 3, 4, 6, 7, 9, 11, 11A, 11B, 11C) - 6800 / 6802 / 6808
 *   3. Gottlieb (System 80, 80A, 80B) - 6502 + 6532 RIOT
 *   4. Zaccaria (Gen 1 & Gen 2) - Signetics 2650 + 74LS259 Latches
 * ==============================================================================
Menü :
  "1.Select MPU Type",
  "2.Bus Short Check",
  "3.Clock Freq Test",
  "4.Full RAM Test",
  "5.Lamp Matrix Tst",
  "6.Solenoid Test",
  "7.Display Test",
  "8.Switch Matrix",
  "9.EPROM CRC32 DB",
  "10.Dump ROM to SD"


1. Bill of Materials (BOM) & Protection Resistors
Interfacing a 5V ATmega2560 directly onto vintage NMOS/CMOS buses requires 
current-limiting series resistors to prevent bus contention damage when a target
MPU has shorted RAM, stuck buffers, or dead PIAs/RIOTs.
Qty Component Value / Specification Function & Protection Role 
1 Arduino Mega 2560 ATmega2560 (16 MHz, 5V logic) Main bus 
controller, clock counter & analyzer
1 LCD Keypad Shield 16x2 HD44780 + 5-button analog (A0) Menu 
navigation & diagnostic readout
1 MicroSD Card Module SPI module (with 5V-to-3.3V level shifter)
Binary EPROM dumping (.BIN)
16 Address Bus Resistors 330 Ω (1/4W, 5% metal/carbon film) 
Current-limits A0–A15 against bus shorts (~15 mA max)
8 Data Bus Resistors 470 Ω (1/4W, 5% metal/carbon film) Protects 
D0–D7 during R/W contention (~10 mA max)
6 Control Line Resistors 330 Ω (1/4W, 5% metal/carbon film) Protects
R/W, VMA/SYNC, /RESET, /HALT, /IRQ, /NMI
2 Pull-Up Resistors 4.7 kΩ (1/4W) Pull-ups for open-drain /IRQ and
/NMI lines
1 Clock Sense Resistor 100 Ω (1/4W) Series damping for Phi2/E 
frequency measurement
1 74LS04 Hex Inverter DIP-14 IC (for Zaccaria 2650 adapter) Inverts 
active-low /RESET to active-high RESET
1 40-Pin ZIF Socket Universal 40-pin DIP ZIF Main ribbon 
cable / adapter interface
4 40-Pin DIP Headers Turned-pin male/female headers CPU adapters: 
6800, 6802/6808, 6502, 2650
1 Regulated 5V PSU
2. CPU Socket Adapters (Universal Bus -> Target CPU Socket)
text
===============================================================================
ADAPTER 1: MOTOROLA 6800 (Bally MPU-17/35, Stern MPU-100, Williams Sys 3-6)
===============================================================================
 Universal Bus 6800 Pin Universal Bus 6800 Pin
 ------------- -------- ------------- --------
 GND ------------> 1 (VSS) /RESET ---------> 40 (/RESET)
 /HALT ----------> 2 (/HALT) NC -------------> 39 (TSC)
 NC -------------> 3 (Phi1) NC -------------> 38 (NC)
 /IRQ -----------> 4 (/IRQ) CLK_IN <--------- 37 (Phi2 - MAIN CLOCK)
 VMA ------------> 5 (VMA) Tie to Pin 37 --> 36 (DBE - Data Bus En)
 /NMI -----------> 6 (/NMI) NC -------------> 35 (NC)
 +5V ------------> 7 (BA) R/W ------------> 34 (R/W)
 +5V ------------> 8 (VCC +5V) D0..D7 <--------> 33..26 (D0..D7)
 A0..A11 --------> 9..20 (A0..A11) A15..A12 -------> 25..22 (A15..A12)
 GND ------------> 21 (VSS)
===============================================================================
ADAPTER 2: MOTOROLA 6802 / 6808 (Stern MPU-200, Williams Sys 7 - Sys 11C)
===============================================================================
 Universal Bus 6802 Pin Universal Bus 6802 Pin
 ------------- -------- ------------- --------
 GND ------------> 1 (VSS) /RESET ---------> 40 (/RESET)
 /HALT ----------> 2 (/HALT) NC -------------> 39 (XTAL)
 Tie +5V --------> 3 (MR) CLK_OUT --------> 38 (EXTAL - 1MHz Aux)
 /IRQ -----------> 4 (/IRQ) CLK_IN <--------- 37 (E - MAIN CLOCK)
 VMA ------------> 5 (VMA) Tie +5V --------> 36 (RE - RAM Enable)
 /NMI -----------> 6 (/NMI) Tie +5V --------> 35 (VCC Standby)
 NC -------------> 7 (BA) R/W ------------> 34 (R/W)
 +5V ------------> 8 (VCC +5V) D0..D7 <--------> 33..26 (D0..D7)
 A0..A11 --------> 9..20 (A0..A11) A15..A12 -------> 25..22 (A15..A12)
 GND ------------> 21 (VSS)
===============================================================================
ADAPTER 3: MOS 6502 (Gottlieb System 80 / 80A / 80B)
===============================================================================
 Universal Bus 6502 Pin Universal Bus 6502 Pin
 ------------- -------- ------------- --------
 GND ------------> 1 (VSS) /RESET ---------> 40 (/RESET)
 Tie +5V --------> 2 (RDY) NC -------------> 39 (Phi2 OUT)
 NC -------------> 3 (Phi1 OUT) Tie +5V --------> 38 (SO)
 /IRQ -----------> 4 (/IRQ) CLK_IN <--------- 37 (Phi0 IN - CLOCK)
 NC -------------> 5 (NC) NC -------------> 36 (NC)
 /NMI -----------> 6 (/NMI) NC -------------> 35 (NC)
 VMA ------------> 7 (SYNC) R/W ------------> 34 (R/W)
 +5V ------------> 8 (VCC +5V) D0..D7 <--------> 33..26 (D0..D7)
 A0..A11 --------> 9..20 (A0..A11) A15..A12 -------> 25..22 (A15..A12)
 GND ------------> 21 (VSS)
===============================================================================
ADAPTER 4: SIGNETICS 2650 (Zaccaria Gen 1 & Gen 2)
===============================================================================
 Universal Bus 2650 Pin Universal Bus 2650 Pin
 ------------- -------- ------------- --------
 Tie GND --------> 1 (SENSE) A12 ------------> 40 (ADR12)
 A13 (M/IO) -----> 2 (ADR13) A11 ------------> 39 (ADR11)
 A14 (E/NE) -----> 3 (ADR14) CLK_IN <--------- 38 (CLOCK - On-board)
 /IRQ -----------> 4 (/INTREQ) /HALT ----------> 37 (/PAUSE)
 NC -------------> 5 (RUN/WAIT) NC -------------> 36 (/INTACK)
 VMA ------------> 6 (OPREQ) NC -------------> 35 (WRP)
 R/W ------------> 7 (R/W) +5V ------------> 34 (VCC +5V)
 D7..D0 <--------> 8..15 (DBUS7..0) A10..A0 --------> 33..23 (ADR10..0)
 /RESET -[74LS04]> 16 (RESET Act.HI) Tie +5V --------> 22 (/DBEN)
 NC -------------> 17 (OPACK) GND ------------> 21 (GND)
 NC -------------> 18 (FLAG) Tie +5V --------> 20 (/CS)
 Tie +5V --------> 19 (/ADEN)


