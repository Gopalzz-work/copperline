#include "recognise_cases.h"
#include <stddef.h>

/* Own designs. No case comes from a benchmark. */

#define BUCK \
    "U1|Package_TO_SOT_SMD:SOT-23-6|LMR0001|s1|0|0|0\n" \
    ".1|BST|passive|BST\n.2|GND|power_in|GND\n.3|FB|input|FB\n" \
    ".4|EN|input|VIN\n.5|VIN|power_in|VIN\n.6|SW|power_out|SW1\n" \
    "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SW1\n.2||passive|+3V3\n" \
    "C1|Capacitor_SMD:C_0805|10u|s1|0|3000|0\n.1||passive|VIN\n.2||passive|GND\n" \
    "C2|Capacitor_SMD:C_0805|22u|s1|8000|0|0\n.1||passive|+3V3\n.2||passive|GND\n" \
    "C3|Capacitor_SMD:C_0402|100n|s1|2000|0|0\n.1||passive|BST\n.2||passive|SW1\n" \
    "R1|Resistor_SMD:R_0402|31k6|s1|2000|2000|0\n.1||passive|+3V3\n.2||passive|FB\n" \
    "R2|Resistor_SMD:R_0402|10k|s1|2000|3000|0\n.1||passive|FB\n.2||passive|GND\n"

#define MCU_POWER \
    ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n"

#define MCU_CAP \
    "C9|Capacitor_SMD:C_0402|100n|s2|1000|1000|0\n.1||passive|+3V3\n.2||passive|GND\n"

#define USB_PORT \
    "J1|Connector_USB:USB_C_Receptacle|USB_C|s3|0|0|0\n" \
    ".A6|D+|bidirectional|USB_DP\n.A7|D-|bidirectional|USB_DN\n.A1|GND|passive|GND\n"

const RecogniseCase recognise_circuits[] = {
    {"buck converter", BUCK, "converter U1;decoupling U1;"},
    {"boost converter with a diode",
     "U1|Package_TO_SOT_SMD:SOT-23-5|TPS0002|s1|0|0|0\n"
     ".1|SW|passive|Net-(D1-A)\n.2|GND|power_in|GND\n.3|FB|input|FB\n.5|VIN|power_in|+5V\n"
     "L1|Inductor_SMD:L_1210|10u|s1|5000|0|0\n.1||passive|+5V\n.2||passive|Net-(D1-A)\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|8000|0|0\n.1|K|passive|+12V\n.2|A|passive|Net-(D1-A)\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|3000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|3000|0\n.1||passive|+12V\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"buck-boost converter with two switch nodes",
     "U1|Package_DFN_QFN:QFN-14|TPS0003|s1|0|0|0\n"
     ".1|L1|passive|/LX1\n.2|L2|passive|/LX2\n.3|VIN|power_in|VBAT\n.4|VOUT|power_out|+3V3\n"
     ".5|GND|power_in|GND\n"
     "L1|Inductor_SMD:L_1210|1u5|s1|5000|0|0\n.1||passive|/LX1\n.2||passive|/LX2\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|3000|0\n.1||passive|VBAT\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|22u|s1|9000|3000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"half bridge with a gate driver and a shunt",
     "U1|Package_SO:SOIC-8|IR0004|s1|0|0|0\n.1|VCC|power_in|+12V\n.2|IN|input|PWM\n"
     ".3|COM|passive|GND\n.4|LO|output|LO\n.5|VS|passive|PHASE\n.6|HO|output|HO\n"
     ".7|VB|passive|BOOT\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|5000|0|0\n.1|S|passive|PHASE\n.4|G|input|GH1\n"
     ".5|D|passive|+48V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|5000|5000|0\n.1|S|passive|SHUNT\n.4|G|input|GL1\n"
     ".5|D|passive|PHASE\n"
     "R1|Resistor_SMD:R_0603|10R|s1|3000|0|0\n.1||passive|HO\n.2||passive|GH1\n"
     "R2|Resistor_SMD:R_0603|10R|s1|3000|5000|0\n.1||passive|LO\n.2||passive|GL1\n"
     "R3|Resistor_SMD:R_2512|5m|s1|5000|9000|0\n.1||passive|SHUNT\n.2||passive|GND\n"
     "L1|Inductor_SMD:L_1210|22u|s1|9000|0|0\n.1||passive|PHASE\n.2||passive|+24V\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|6000|2000|0\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_1210|10u|s1|9000|9000|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0402|1u|s1|0|2000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "U2|Package_TO_SOT_SMD:SOT-23-5|INA0005|s1|8000|9000|0\n.1|OUT|output|IMEAS\n"
     ".2|GND|power_in|GND\n.3|IN+|input|SHUNT\n.4|IN-|input|GND\n.5|V+|power_in|+12V\n"
     "J8|Conn|IN\n.1||passive|PWM\n"
     "C91|C|100n\n.1||passive|BOOT\n.2||passive|PHASE\n",
     "converter L1;gate_driver U1;gate_driver U1;sense_resistor R3;decoupling U1;decoupling U2;"},
    {"half bridge for a motor",
     "Q1|Package_SO:PowerPAK|NMOS|s1|0|0|0\n.1|S|passive|PHASE\n.4|G|input|GH1\n.5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|0|5000|0\n.1|S|passive|GND\n.4|G|input|GL1\n.5|D|passive|PHASE\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|5000|0|0\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n",
     "?converter PHASE;"},
    {"half bridge in one dual transistor",
     "Q1|Package_SO:SO-8|DUAL|s1|0|0|0\n.1|S1|passive|GND\n.2|G1|input|GL1\n.3|S2/D1|passive|PHASE\n"
     ".4|G2|input|GH1\n.5|D2|passive|+24V\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|5000|0|0\n.1||passive|+24V\n.2||passive|GND\n",
     "?converter PHASE;"},
    {"crystal with load capacitors",
     "U1|Package_QFP:LQFP-32|MCU|s2|0|0|0\n" MCU_POWER
     ".5|PH0-OSC_IN|bidirectional|XI\n.6|PH1-OSC_OUT|bidirectional|XO\n" MCU_CAP
     "Y1|Crystal:Crystal_SMD_3225-4Pin|16MHz|s2|8000|0|0\n"
     ".1|1|passive|XI\n.2|2|passive|GND\n.3|3|passive|XO\n.4|4|passive|GND\n"
     "C1|Capacitor_SMD:C_0402|12p|s2|8000|3000|0\n.1||passive|XI\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0402|12p|s2|9000|3000|0\n.1||passive|XO\n.2||passive|GND\n",
     "crystal Y1;decoupling U1;"},
    {"crystal with a drive resistor",
     "U1|Package_QFP:LQFP-32|MCU|s2|0|0|0\n" MCU_POWER
     ".5|XIN|input|XI\n.6|XOUT|output|XO\n" MCU_CAP
     "R1|Resistor_SMD:R_0402|1k|s2|6000|0|0\n.1||passive|XO\n.2||passive|XOR\n"
     "Y1|Crystal:Crystal_SMD_3215-2Pin|12MHz|s2|8000|0|0\n.1|1|passive|XI\n.2|2|passive|XOR\n"
     "C1|Capacitor_SMD:C_0402|12p|s2|8000|3000|0\n.1||passive|XI\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0402|12p|s2|9000|3000|0\n.1||passive|XOR\n.2||passive|GND\n",
     "crystal Y1;decoupling U1;"},
    {"oscillator module",
     "U1|Package_QFP:LQFP-32|MCU|s2|0|0|0\n" MCU_POWER ".5|XTAL_IN|input|MCLK\n" MCU_CAP
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz|s2|8000|0|0\n"
     ".1|EN|input|OSC_EN\n.2|GND|power_in|GND\n.3|OUT|output|MCLK\n.4|VDD|power_in|+3V3\n",
     "crystal X1;decoupling U1;"},
    {"USB pair with series resistors and protection",
     USB_PORT
     "U1|Package_QFP:LQFP-32|MCU|s3|20000|0|0\n" MCU_POWER
     ".7|PA12/USB_DP|bidirectional|MCU_DP\n.8|PA11/USB_DM|bidirectional|MCU_DM\n" MCU_CAP
     "R1|Resistor_SMD:R_0402|22|s3|9000|0|0\n.1||passive|USB_DP\n.2||passive|MCU_DP\n"
     "R2|Resistor_SMD:R_0402|22|s3|9000|2000|0\n.1||passive|USB_DN\n.2||passive|MCU_DM\n"
     "U2|Package_TO_SOT_SMD:SOT-23-6|USBLC6-2SC6|s3|4000|0|0\n"
     ".1|I/O1|passive|USB_DP\n.2|GND|passive|GND\n.3|I/O2|passive|USB_DN\n",
     "pair MCU_DP;protection U2;decoupling U1;"},
    {"CAN pair with a choke",
     "U1|Package_SO:SOIC-8|TJA0006|s4|0|0|0\n"
     ".1|TXD|input|TXD\n.2|GND|power_in|GND\n.3|VCC|power_in|+5V\n.6|CANL|bidirectional|CAN_L_IC\n"
     ".7|CANH|bidirectional|CAN_H_IC\n"
     "C1|Capacitor_SMD:C_0402|100n|s4|1000|1000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "L1|Inductor_SMD:L_CommonMode_ACT45B|51u|s4|8000|0|0\n"
     ".1|1|passive|CAN_H_IC\n.2|2|passive|CANH\n.3|3|passive|CAN_L_IC\n.4|4|passive|CANL\n"
     "J1|Connector:Conn_01x03|CAN|s4|20000|0|0\n.1|1|passive|CANH\n.2|2|passive|CANL\n.3|3|passive|GND\n",
     "pair CANH;protection L1;decoupling U1;"},
    {"thermal pad",
     "U1|Package_DFN_QFN:QFN-8-1EP_3x3mm|DRV0007|s5|0|0|0\n"
     ".1|A1|input|A1|-1400|-600|600|300\n.2|A2|input|A2|-1400|600|600|300\n"
     ".3|B1|output|B1|1400|-600|600|300\n.4|B2|output|B2|1400|600|600|300\n"
     ".9|EP|passive|GND|0|0|1800|1800\n",
     "thermal_pad U1;"},
    {"clock and reset",
     "U1|Package_QFP:LQFP-32|MCU|s6|0|0|0\n" MCU_POWER
     ".5|SPI1_SCK|output|SCK\n.6|NRST|input|NRST\n" MCU_CAP
     "J1|Connector:Conn_01x04|CONN|s6|9000|0|0\n.1|1|passive|SCK\n.2|2|passive|NRST\n.3|3|passive|GND\n",
     "clock SCK;reset NRST;decoupling U1;"},
    {"optocoupler",
     "U1|Package_DIP:SMDIP-4|PC817|s7|0|0|0\n"
     ".1|A|passive|IN_A|-4000|-1270\n.2|K|passive|IN_K|-4000|1270\n"
     ".3|E|passive|GND|4000|1270\n.4|C|passive|OPTO|4000|-1270\n"
     "R1|Resistor_SMD:R_0402|1k|s7|9000|0|0\n.1||passive|+3V3\n.2||passive|OPTO\n"
     "R2|Resistor_SMD:R_0402|1k|s7|-9000|0|0\n.1||passive|IN_A\n.2||passive|24V_IN\n"
     "J1|Connector:Conn_01x02|IN|s7|-15000|0|0\n.1|1|passive|24V_IN\n.2|2|passive|IN_K\n"
     "J2|Connector:Conn_01x03|OUT|s7|15000|0|0\n.1|1|passive|OPTO\n.2|2|passive|GND\n.3|3|passive|+3V3\n",
     "isolation U1;"},
    {"digital isolator with two grounds",
     "U1|Package_SO:SOIC-8W_7.5x5.9mm|ISO0008|s7|0|0|0\n"
     ".1|VCC1|power_in|+3V3|-4700|-1905\n.2|INA|input|TX|-4700|-635\n.3|OUTB|output|RX|-4700|635\n"
     ".4|GND1|power_in|GND|-4700|1905\n.5|GND2|power_in|GNDISO|4700|1905\n"
     ".6|INB|input|RXI|4700|635\n.7|OUTA|output|TXI|4700|-635\n.8|VCC2|power_in|+5V_ISO|4700|-1905\n"
     "C1|Capacitor_SMD:C_0402|100n|s7|-6000|0|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0402|100n|s7|6000|0|0\n.1||passive|+5V_ISO\n.2||passive|GNDISO\n",
     "isolation U1;decoupling U1;decoupling U1;"},
    {"converter with three channels",
     "U1|Package_DFN_QFN:QFN-20|TRIPLE|s1|0|0|0\n.1|GND3|power_in|GND\n.2|FB3|input|FB_C\n.3|FB2|input|FB_B\n"
     ".5|GND2|power_in|GND\n.6|LX2|output|LX_B\n.7|VIN2|power_in|+5V\n.10|VIN1|power_in|+5V\n"
     ".11|LX1|output|LX_A\n.12|GND1|power_in|GND\n.14|FB1|input|FB_A\n.19|VIN3|power_in|+5V\n"
     ".20|LX3|output|LX_C\n"
     "L1|Inductor_SMD:L_1210|2u2|s1|5000|0|0\n.1||passive|LX_A\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|22u|s1|9000|0|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|0|9000|0\n.1||passive|+3V3\n.2||passive|FB_A\n"
     "R2|Resistor_SMD:R_0402|22k|s1|3000|9000|0\n.1||passive|FB_A\n.2||passive|GND\n"
     "L2|Inductor_SMD:L_1210|2u2|s1|5000|5000|0\n.1||passive|LX_B\n.2||passive|+1V8\n"
     "C2|Capacitor_SMD:C_0805|22u|s1|9000|5000|0\n.1||passive|+1V8\n.2||passive|GND\n"
     "R3|Resistor_SMD:R_0402|100k|s1|0|10000|0\n.1||passive|+1V8\n.2||passive|FB_B\n"
     "R4|Resistor_SMD:R_0402|22k|s1|3000|10000|0\n.1||passive|FB_B\n.2||passive|GND\n"
     "L3|Inductor_SMD:L_1210|2u2|s1|5000|10000|0\n.1||passive|LX_C\n.2||passive|+1V2\n"
     "C3|Capacitor_SMD:C_0805|22u|s1|9000|10000|0\n.1||passive|+1V2\n.2||passive|GND\n"
     "R5|Resistor_SMD:R_0402|100k|s1|0|11000|0\n.1||passive|+1V2\n.2||passive|FB_C\n"
     "R6|Resistor_SMD:R_0402|22k|s1|3000|11000|0\n.1||passive|FB_C\n.2||passive|GND\n"
     "C4|Capacitor_SMD:C_0805|10u|s1|-2000|0|0\n.1||passive|+5V\n.2||passive|GND\n",
     "converter U1;converter U1;converter U1;decoupling U1;"},
    {"converter with quiet and power pins",
     "U1|Package_DFN_QFN:QFN-16|BUCK|s1|0|0|0\n.1|SW|output|SW1\n.2|FB|input|FB\n.5|EN|input|+12V\n"
     ".6|AGND|power_in|GND\n.7|MODE|input|GND\n.10|AVIN|power_in|+12V\n.11|PVIN|power_in|+12V\n"
     ".12|PVIN|power_in|+12V\n.15|PGND|power_in|GND\n.16|PGND|power_in|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SW1\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|6000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|22u|s1|9000|0|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|5000|5000|0\n.1||passive|+3V3\n.2||passive|FB\n"
     "R2|Resistor_SMD:R_0402|22k|s1|5000|7000|0\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"two current monitors on one supply",
     "U1|Package_TO_SOT_SMD:SOT-23-6|INA0219|s1|0|0|0\n.1|IN+|input|+5V\n.2|IN-|input|+5V_A\n"
     ".3|GND|power_in|GND\n.4|VS|power_in|+3V3\n"
     "U2|Package_TO_SOT_SMD:SOT-23-6|INA0219|s1|0|9000|0\n.1|IN+|input|+5V\n.2|IN-|input|+5V_B\n"
     ".3|GND|power_in|GND\n.4|VS|power_in|+3V3\n"
     "R1|Resistor_SMD:R_2512|10m|s1|5000|0|0\n.1||passive|+5V\n.2||passive|+5V_A\n"
     "R2|Resistor_SMD:R_2512|10 mOhm|s1|5000|9000|0\n.1||passive|+5V\n.2||passive|+5V_B\n"
     "C1|Capacitor_SMD:C_0805|100n|s1|0|4000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;decoupling U1;decoupling U2;"},
    {"low-side shunt and another IC with a grounded select pin",
     "U1|Package_SO:SOIC-8|FLASH|s1|0|0|0\n.1|CS|input|GND\n.4|GND|power_in|GND\n"
     "U2|Package_SO:SOIC-8|PWM0001|s1|9000|0|0\n.1|CS|input|ISNS\n.2|GND|power_in|GND\n.3|COMP|passive|COMP\n"
     "R1|Resistor_SMD:R_2512|10m|s1|15000|0|0\n.1||passive|ISNS\n.2||passive|GND\n",
     "sense_resistor R1;"},
    {"isolator with an isolated supply module",
     "PS1|Converter_DCDC:Converter_DCDC_SIP-4_THT|ISOLATED-5V|s1|0|0|0\n.1|VIN|power_in|+5V|0|0|1500|1500|t\n"
     ".2|GND|power_in|GND|2540|0|1500|1500|t\n.3|-VOUT|power_out|GND_ISO|5080|0|1500|1500|t\n"
     ".4|+VOUT|power_out|+5V_ISO|7620|0|1500|1500|t\n"
     "U1|Package_SO:SOIC-8|ADUM0001|s1|0|9000|0\n.1|VDD1|power_in|+5V|0|0\n.2|VIA|input|TX|0|1270\n"
     ".4|GND1|power_in|GND|0|3810\n.8|VDD2|power_in|+5V_ISO|5400|0\n.7|VOA|output|TX_ISO|5400|1270\n"
     ".5|GND2|power_in|GND_ISO|5400|3810\n"
     "C1|Capacitor_SMD:C_0805|100n|s1|0|15000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|100n|s1|6000|15000|0\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n",
     "isolation PS1;isolation U1;decoupling U1;decoupling U1;"},
    {"dual transistor with a gate driver",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n.1|VDD|power_in|+12V\n.2|HI|input|PWMH\n"
     ".3|LO|output|GL1\n.4|GND|power_in|GND\n.5|PGND|power_in|GND\n.6|HS|passive|PHASE\n"
     ".7|HO|output|GH1\n.91|BST|passive|BOOT_X1\n"
     "Q1|Package_SO:SO-8|DUAL|s1|6000|0|0\n.1|S1|passive|GND\n.2|G1|input|GL1\n"
     ".3|S2|passive|PHASE\n.4|G2|input|GH1\n.5|D2|passive|+24V\n.7|D1|passive|PHASE\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|9000|0|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|1u|s1|0|5000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWMH\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHASE\n",
     "converter PHASE;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"memory with a mask pin that has a second name",
     "U1|Package_BGA:BGA-78|DDR|s1|0|0|0\n.20|DM/TDQS|bidirectional|/DM\n.21|DQS|bidirectional|/DQS_P\n"
     ".22|DQS#|bidirectional|/DQS_N\n.1|DQ0|bidirectional|/D0\n.2|DQ1|bidirectional|/D1\n"
     ".3|DQ2|bidirectional|/D2\n.4|DQ3|bidirectional|/D3\n.5|DQ4|bidirectional|/D4\n.6|DQ5|bidirectional|/D5\n"
     ".7|DQ6|bidirectional|/D6\n.8|DQ7|bidirectional|/D7\n"
     "U2|Package_BGA:BGA-256|SOC|s1|20000|0|0\n.20|DM0|output|/DM\n.21|DQS0_P|bidirectional|/DQS_P\n"
     ".22|DQS0_N|bidirectional|/DQS_N\n.1|DQ0|bidirectional|/D0\n.2|DQ1|bidirectional|/D1\n"
     ".3|DQ2|bidirectional|/D2\n.4|DQ3|bidirectional|/D3\n.5|DQ4|bidirectional|/D4\n.6|DQ5|bidirectional|/D5\n"
     ".7|DQ6|bidirectional|/D6\n.8|DQ7|bidirectional|/D7\n.30|VSS|power_in|GND\n",
     "memory_lane U2;pair /DQS_P;"},
    {"regulator with a tab",
     "U1|Package_TO_SOT_SMD:SOT-223-3_TabPin2|LDO|s1|0|0|0\n.1|GND|power_in|GND|0|0|2000|1500\n"
     ".2|VO|power_out|+3V3|0|2300|2000|1500\n.3|VI|power_in|+5V|0|4600|2000|1500\n"
     ".2|VO|power_out|+3V3|6300|2300|2000|3800\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n",
     "thermal_pad U1;decoupling U1;"},
    {"two transistors in one part with a pin that has two names",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n.1|VDD|power_in|+12V\n.2|HI|input|PWMH\n"
     ".3|LO|output|GL1\n.4|COM|power_in|GND\n.6|VS|passive|PHASE\n.7|HO|output|GH1\n"
     ".91|BST|passive|BOOT_X1\n"
     "Q1|Package_TO_SOT_THT:TO-220-5|DUAL|s1|6000|0|0\n.1|S2|passive|GND\n.2|G2|input|GL1\n"
     ".3|S1/D2|passive|PHASE\n.4|G1|input|GH1\n.5|D1|passive|+48V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|+48V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWMH\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHASE\n"
     "C86|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter PHASE;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"two transistors in one part with the joined pin first",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n.1|VDD|power_in|+12V\n.2|HI|input|PWMH\n"
     ".3|LO|output|GL1\n.4|COM|power_in|GND\n.6|VS|passive|PHASE\n.7|HO|output|GH1\n"
     ".91|BST|passive|BOOT_X1\n"
     "Q1|Package_DFN_QFN:DFN-8|DUAL|s1|6000|0|0\n.1|S1/D2|passive|PHASE\n.2|G1|input|GH1\n"
     ".3|D1|passive|+48V\n.4|G2|input|GL1\n.5|S2|passive|GND\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|+48V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWMH\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHASE\n"
     "C86|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter PHASE;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"one monitor for three shunts at one supply",
     "U1|Package_DFN_QFN:QFN-16|PMON0001|s1|0|0|0\n" ".1|SENSE1-|input|LOAD1\n.2|SENSE2-|input|LOAD2\n.7|SENSE3-|input|LOAD3\n.8|SENSE3+|input|VSUP_IN\n.11|SENSE1+|input|VSUP_IN\n.13|SENSE2+|input|VSUP_IN\n.14|GND|power_in|GND\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|VSUP_IN\n.2||passive|LOAD1\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|VSUP_IN\n.2||passive|LOAD2\n"
     "R3|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|VSUP_IN\n.2||passive|LOAD3\n",
     "sense_resistor R1;sense_resistor R2;sense_resistor R3;"},
    {"one monitor for two shunts at ground",
     "U1|Package_DFN_QFN:QFN-16|PMON0002|s1|0|0|0\n" ".1|CSN2|input|GND\n.2|CSP2|input|FOOT2\n.3|CSN1|input|GND\n.4|CSP1|input|FOOT1\n.5|GND|power_in|GND\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT1\n.2||passive|GND\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT2\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;"},
    {"converter with a fixed output",
     "U1|Package_TO_SOT_SMD:TSOT-23-6|FIX0001|s1|0|0|0\n" ".1|FB|input|+3V3\n.2|EN|input|VIN\n.3|VIN|power_in|VIN\n.4|GND|power_in|GND\n.5|SW|output|SW1\n.6|BST|passive|BST\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VIN\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"converter with an output pin and a diode",
     "U1|Package_TO_SOT_SMD:TO-263-5_TabPin3|BUCK0002|s1|0|0|0\n" ".1|VIN|power_in|+24V\n.2|OUT|output|SWOUT\n.3|GND|power_in|GND\n.4|FB|input|FBN\n.5|ON/OFF|input|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SWOUT\n.2|A|passive|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SWOUT\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|3k|s1|2000|5000|0\n" ".1||passive|+5V\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|1k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"converter in a controller with other supply pins",
     "U1|Package_QFP:LQFP-100|MCU0002|s1|0|0|0\n" ".1|VDD|power_in|+3V3|0|0\n.2|VSS|power_in|GND|0|500\n.50|VSSSMPS|power_in|GND|9000|9000\n.51|VLXSMPS|power_out|LXN|9000|9500\n.52|VDDSMPS|power_in|+3V3|9000|10000\n.53|VFBSMPS|input|VCORE|9000|10500\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|LXN\n.2||passive|VCORE\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|VCORE\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"converter with the name of a voltage regulator",
     "U1|Package_DFN_QFN:QFN-60|MCU0003|s1|0|0|0\n" ".1|IOVDD|power_in|+3V3\n.48|VREG_LX|power_out|LXN\n.49|VREG_PGND|power_in|GND\n.50|VREG_VIN|power_in|+3V3\n.51|VREG_FB|input|+1V1\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|LXN\n.2||passive|+1V1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+1V1\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"buck-boost converter with the inductor in the other direction",
     "U1|Package_DFN_QFN:QFN-14|TPS0003|s1|0|0|0\n" ".1|L1|passive|/LX1\n.2|L2|passive|/LX2\n.3|VIN|power_in|VBAT\n.4|VOUT|power_out|+3V3\n.5|GND|power_in|GND\n.6|FB|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|/LX2\n.2||passive|/LX1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VBAT\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|+3V3\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|10k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"buck-boost converter with four transistors",
     "U1|Package_DFN_QFN:QFN-28|CTRL0001|s1|0|0|0\n.1|SW1|passive|/SWA\n.2|SW2|passive|/SWB\n"
     ".3|GND|power_in|GND\n.4|HDRV1|output|G1\n.5|LDRV1|output|G2\n.6|HDRV2|output|G3\n"
     ".7|LDRV2|output|G4\n.8|VCC|power_in|VDR\n.9|BST1|passive|B1\n.10|BST2|passive|B2\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|/SWA\n.4|G|input|G1\n"
     ".5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|GND\n.4|G|input|G2\n"
     ".5|D|passive|/SWA\n"
     "Q3|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|/SWB\n.4|G|input|G3\n"
     ".5|D|passive|+12V\n"
     "Q4|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|GND\n.4|G|input|G4\n"
     ".5|D|passive|/SWB\n"
     "C3|Capacitor_SMD:C_0805|1u|s1|0|0|0\n.1||passive|VDR\n.2||passive|GND\n"
     "C4|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.1||passive|B1\n.2||passive|/SWA\n"
     "C5|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.1||passive|B2\n.2||passive|/SWB\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|/SWB\n.2||passive|/SWA\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|+12V\n.2||passive|GND\n",
     "converter U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"two channels and one input without a capacitor",
     "U1|Package_DFN_QFN:QFN-16|DUAL0001|s1|0|0|0\n.1|VIN1|power_in|VINA\n.2|LX1|output|LXA\n"
     ".3|VIN2|power_in|VINB\n.4|LX2|output|LXB\n.5|GND|power_in|GND\n.6|FB1|input|+3V3\n"
     ".7|FB2|input|+5V\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|LXA\n.2||passive|+3V3\n"
     "L2|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|LXB\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|VINB\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|+5V\n.2||passive|GND\n",
     "?converter U1;converter U1;decoupling U1;"},
    {"input of the third channel and a logic supply",
     "U1|Package_DFN_QFN:QFN-56|PMIC0001|s1|0|0|0\n.1|VIN_A|power_in|+12V\n"
     ".8|PHASE_C|passive|LXC\n.12|VIN_C|power_in|+12V\n.20|VDDIO|power_in|+3V3\n"
     ".40|PGND|power_in|GND\n.41|FB_C|input|+1V2\n"
     "L1|Inductor_SMD:L_1210|1u|s1|5000|0|0\n.1||passive|LXC\n.2||passive|+1V2\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|3000|9000|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0805|22u|s1|9000|9000|0\n.1||passive|+1V2\n.2||passive|GND\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"oscillator that can also use a pair",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz|s1|0|0|0\n.2|GND|power_in|GND\n.3|OUT|output|OSC_A\n"
     ".4|VDD|power_in|+3V3\nR1|Resistor_SMD:R_0402|0R|s1|3000|0|0\n.1||passive|OSC_A\n.2||passive|REFCLK_P\n"
     "U1|Package_BGA:BGA-256|FPGA|s1|9000|0|0\n.D5|IO_1|bidirectional|REFCLK_P\n.E5|IO_2|bidirectional|REFCLK_N\n"
     "U2|Package_DFN_QFN:QFN-44|CLKGEN|s1|9000|9000|0\n.19|OUT0+|output|REFCLK_P\n.20|OUT0-|output|REFCLK_N\n",
     "?crystal X1;pair REFCLK_P;"},
    {"oscillator module with a series resistor",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n" ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.5|XTAL_IN|input|CLKR\n"
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz|s1|8000|0|0\n" ".2|GND|power_in|GND\n.3|OUT|output|MOUT\n.4|VDD|power_in|+3V3\n"
     "R1|Resistor_SMD:R_0402|22|s1|2000|5000|0\n" ".1||passive|MOUT\n.2||passive|CLKR\n",
     "crystal X1;clock CLKR;?decoupling U1;"},
    {"clock through a series resistor",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n" ".5|CLKOUT|output|CKA\n"
     "U2|Package_SO:SOIC-8|CODEC|s1|9000|0|0\n" ".3|MCLK|input|CKB\n"
     "R1|Resistor_SMD:R_0402|33|s1|2000|5000|0\n" ".1||passive|CKA\n.2||passive|CKB\n",
     "clock CKA;clock CKB;"},
    {"supply module with a hyphen in its value",
     "PS1|Module:SIP-4|DC-DC 5V|s1|0|0|0\n" ".1|VIN|power_in|+5V|0|0|1500|1500|t\n.2|GND|power_in|GND|2540|0|1500|1500|t\n.3|-VOUT|power_out|GND_ISO|5080|0|1500|1500|t\n.4|+VOUT|power_out|+5V_ISO|7620|0|1500|1500|t\n",
     "isolation PS1;"},
    {"converter with a feedback pin and an output sense pin",
     "U1|Package_SO:MSOP-8|BUCK0003|s1|0|0|0\n" ".1|PGND|power_in|GND\n.2|VIN|power_in|VIN\n.5|FB|input|FBN|6000|1950\n.6|VOS|input|+3V3|6000|1300\n.7|SW|output|SW1|6000|650\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VIN\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|+3V3\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|10k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"converter with the output sense pin first",
     "U1|Package_SO:MSOP-8|BUCK0003|s1|0|0|0\n" ".1|PGND|power_in|GND\n.2|VIN|power_in|VIN\n.5|VOS|input|+3V3|6000|1950\n.6|FB|input|FBN|6000|1300\n.7|SW|output|SW1|6000|650\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VIN\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|+3V3\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|10k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"two amplifiers with the same pin names and two shunts at ground",
     "U1|Package_SO:SOIC-8|LM0358|s1|0|0|0\n" ".1||output|OUT1\n.2|-|input|INV1\n.3|+|input|FOOT1\n.4|V-|power_in|GND\n.5|+|input|FOOT2\n.6|-|input|INV2\n.7||output|OUT2\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT1\n.2||passive|GND\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT2\n.2||passive|GND\n"
     "R3|Resistor_SMD:R_0402|1k|s1|2000|5000|0\n" ".1||passive|INV1\n.2||passive|GND\n"
     "R4|Resistor_SMD:R_0402|1k|s1|2000|5000|0\n" ".1||passive|INV2\n.2||passive|GND\n"
     "R5|Resistor_SMD:R_0402|47k|s1|2000|5000|0\n" ".1||passive|INV1\n.2||passive|OUT1\n"
     "R6|Resistor_SMD:R_0402|47k|s1|2000|5000|0\n" ".1||passive|INV2\n.2||passive|OUT2\n",
     "?sense_resistor R1;?sense_resistor R2;"},
    {"two amplifiers with the same pin names directly at two shunts",
     "U1|Package_SO:VSSOP-8|INA0002|s1|0|0|0\n" ".2|-|input|GND\n.3|+|input|FOOT1\n.5|+|input|FOOT2\n.6|-|input|GND\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT1\n.2||passive|GND\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT2\n.2||passive|GND\n",
     "?sense_resistor R1;?sense_resistor R2;"},
    {"monitor with the channel number after the sign",
     "U1|Package_DFN_QFN:VQFN-16|INA0003|s1|0|0|0\n" ".1|IN-3|input|+5V_C\n.2|IN+3|input|+5V\n.3|GND|power_in|GND\n.11|IN-1|input|+5V_A\n.12|IN+1|input|+5V\n.14|IN-2|input|+5V_B\n.15|IN+2|input|+5V\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|+5V\n.2||passive|+5V_A\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|+5V\n.2||passive|+5V_B\n"
     "R3|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|+5V\n.2||passive|+5V_C\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V_A\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|3000|9000|0\n" ".1||passive|+5V_B\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0805|10u|s1|6000|9000|0\n" ".1||passive|+5V_C\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;sense_resistor R3;"},
    {"boost converter with a battery pin",
     "U1|Package_DFN_QFN:QFN-16|BOOST0002|s1|0|0|0\n" ".1|VOUT|power_out|+5V\n.3|SW|input|SW1\n.5|PGND|power_in|GND\n.8|VBAT|power_in|VBAT\n.14|FB|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|VBAT\n.2||passive|SW1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VBAT\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|1M|s1|2000|5000|0\n" ".1||passive|+5V\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"boost converter with three pins",
     "U1|Package_TO_SOT_SMD:SOT-23|BOOST0003|s1|0|0|0\n" ".1|VOUT|power_out|+5V\n.2|SW|input|SW1\n.3|GND|power_in|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|VBAT\n.2||passive|SW1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VBAT\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n",
     "converter U1;"},
    {"boost converter with the switch pin L",
     "U1|Package_TO_SOT_SMD:SOT-363|BOOST0004|s1|0|0|0\n" ".1|VIN|power_in|VBAT\n.2|FB|input|FBN\n.3|GND|power_in|GND\n.4|VOUT|power_out|+3V3\n.5|L|input|SW1\n.6|EN|input|VBAT\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|VBAT\n.2||passive|SW1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VBAT\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|+3V3\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|10k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down converter with an emitter pin",
     "U1|Package_SO:SOIC-8|MC0063|s1|0|0|0\n" ".1|SwC|open_collector|+12V\n.2|SwE|open_emitter|SW1\n.3|TC|passive|TC\n.4|GND|power_in|GND\n.5|Vfb|input|FBN\n.6|Vcc|power_in|+12V\n.7|Ipk|input|+12V\n.8|DC|open_collector|+12V\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SW1\n.2|A|passive|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+12V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|+3V3\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|10k|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-up converter with a collector pin",
     "U1|Package_SO:SOIC-8|MC0063|s1|0|0|0\n" ".1|SwC|open_collector|SW1\n.2|SwE|open_emitter|GND\n.3|TC|passive|TC\n.4|GND|power_in|GND\n.5|Vfb|input|FBN\n.6|Vcc|power_in|+12V\n.7|Ipk|input|+12V\n.8|DC|open_collector|+12V\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|+28V\n.2|A|passive|SW1\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|+12V\n.2||passive|SW1\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+12V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+28V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|47k|s1|2000|5000|0\n" ".1||passive|+28V\n.2||passive|FBN\n"
     "R2|Resistor_SMD:R_0402|2k2|s1|2000|5000|0\n" ".1||passive|FBN\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down converter with a source pin",
     "U1|Package_SO:SOIC-8|OFF0001|s1|0|0|0\n" ".1|BP|passive|BPN\n.2|FB|input|FBN\n.4|D|passive|+HV\n.5|S|passive|SW1\n.6|S|passive|SW1\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SW1\n.2|A|passive|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+12V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+HV\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+12V\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0805|10u|s1|2000|9000|0\n" ".1||passive|BPN\n.2||passive|SW1\n",
     "?converter U1;"},
    {"inverting converter in one IC",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n" ".1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n.3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SWN\n.2|A|passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|-15V\n.2||passive|FBN\n",
     "converter U1;decoupling U1;"},
    {"full-bridge driver with letters before the output names",
     "U1|Package_SO:SOIC-20|DRV0081|s1|0|0|0\n.4|VSS|power_in|GND\n.11|AHO|output|GA\n"
     ".12|AHS|passive|PHA\n.13|ALO|output|GB\n.14|ALS|passive|GND|6000|2540\n"
     ".91|BSTA|passive|BOOT_X1\n.99|VCC|power_in|+12V\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|PHA\n.4|G|input|GA\n"
     ".5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n.1|S|passive|GND\n.4|G|input|GB\n"
     ".5|D|passive|PHA\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHA\n"
     "C99|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter PHA;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"clock between two parts with an analog and a digital ground",
     "U1|Package_QFP:LQFP-32|CODEC|s1|0|0|0\n" ".1|AGND|power_in|AGND\n.2|DGND|power_in|GND\n.3|DGND|power_in|GND\n.5|BCLK|output|BCLK\n"
     "J1|Connector:Conn_01x04|CONN|s1|9000|0|0\n" ".1|1|passive|BCLK\n.2|2|passive|GND\n",
     "clock BCLK;"},
    {"crystal on a board with a connector that has another reference",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n" ".1|VSS|power_in|GND\n.5|XIN|input|XI\n.6|XOUT|output|XO\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz|s1|5000|0|0\n" ".1|1|passive|XI\n.2|2|passive|XO\n"
     "J1|Connector:Conn_01x04|CONN|s1|9000|0|0\n" ".1|1|passive|N1\n.2|2|passive|N2\n.3|3|passive|N3\n"
     "USB1|Connector_USB:USB_C_Receptacle|USB_C|s1|20000|0|0\n" ".1|1|passive|N4\n.2|2|passive|N5\n.3|3|passive|N6\n"
     "X1|Connector:Conn_01x04|CONN|s1|30000|0|0\n" ".1|1|passive|N7\n.2|2|passive|N8\n.3|3|passive|N9\n",
     "crystal Y1;"},
    {"two optocouplers and a capacitor across one barrier",
     "U2|Package_DIP:DIP-4|PC817|s1|0|9000|0\n" ".1|A|passive|IN2\n.4|C|passive|OUT2\n.2|K|passive|EARTH\n.3|E|passive|GND\n"
     "U1|Package_DIP:DIP-4|PC817|s1|0|0|0\n" ".1|A|passive|IN1\n.4|C|passive|OUT1\n.2|K|passive|EARTH\n.3|E|passive|GND\n"
     "U3|Package_QFP:LQFP-32|MCU|s1|20000|0|0\n" ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA1|input|OUT1\n.4|PA2|input|OUT2\n"
     "C1|Capacitor_SMD:C_1812|1n/250VAC|s1|5000|9000|0\n" ".1||passive|EARTH\n.2||passive|GND\n"
     "U4|Package_QFP:LQFP-32|PLC|s1|-20000|0|0\n" ".1|VDD|power_in|+24V\n.2|VSS|power_in|EARTH\n.3|Q1|output|IN1\n.4|Q2|output|IN2\n",
     "isolation U1;isolation U2;?decoupling U3;?decoupling U4;"},
    {"two optocouplers with their inputs on one connector",
     "U1|Package_DIP:DIP-4|PC817|s1|0|0|0\n" ".1|A|passive|IN1\n.4|C|passive|OUT1\n.2|K|passive|RET\n.3|E|passive|GND\n"
     "U2|Package_DIP:DIP-4|PC817|s1|0|9000|0\n" ".1|A|passive|IN2\n.4|C|passive|OUT2\n.2|K|passive|RET2\n.3|E|passive|GND\n"
     "U3|Package_QFP:LQFP-32|MCU|s1|20000|0|0\n" ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA1|input|OUT1\n.4|PA2|input|OUT2\n"
     "J1|Connector:Conn_01x04|CONN|s1|-20000|0|0\n" ".1|1|passive|IN1\n.2|2|passive|RET\n.3|3|passive|IN2\n.4|4|passive|RET2\n",
     "isolation U1;isolation U2;?decoupling U3;"},
    {"two memories with their number in the pin names",
     "U1|Package_BGA:BGA-900|SOC|s1|0|0|0\n.A1|DDR0_DQ0|bidirectional|/DDR0_DQ0\n"
     ".A2|DDR0_DQ1|bidirectional|/DDR0_DQ1\n.A3|DDR0_DQ2|bidirectional|/DDR0_DQ2\n"
     ".A4|DDR0_DQ3|bidirectional|/DDR0_DQ3\n.A5|DDR0_DQ4|bidirectional|/DDR0_DQ4\n"
     ".A6|DDR0_DQ5|bidirectional|/DDR0_DQ5\n.A7|DDR0_DQ6|bidirectional|/DDR0_DQ6\n"
     ".A8|DDR0_DQ7|bidirectional|/DDR0_DQ7\n.A9|DDR0_DQS0_P|bidirectional|/DDR0_DQS0_P\n"
     ".A10|DDR0_DQS0_N|bidirectional|/DDR0_DQS0_N\n.A11|DDR0_DM0|bidirectional|/DDR0_DM0\n"
     ".A12|DDR1_DQ0|bidirectional|/DDR1_DQ0\n.A13|DDR1_DQ1|bidirectional|/DDR1_DQ1\n"
     ".A14|DDR1_DQ2|bidirectional|/DDR1_DQ2\n.A15|DDR1_DQ3|bidirectional|/DDR1_DQ3\n"
     ".A16|DDR1_DQ4|bidirectional|/DDR1_DQ4\n.A17|DDR1_DQ5|bidirectional|/DDR1_DQ5\n"
     ".A18|DDR1_DQ6|bidirectional|/DDR1_DQ6\n.A19|DDR1_DQ7|bidirectional|/DDR1_DQ7\n"
     ".A20|DDR1_DQS0_P|bidirectional|/DDR1_DQS0_P\n.A21|DDR1_DQS0_N|bidirectional|/DDR1_DQS0_N\n"
     ".A22|DDR1_DM0|bidirectional|/DDR1_DM0\n.Z1|VSS|power_in|GND\n"
     "U2|Package_BGA:FBGA-78|DDR3|s1|20000|0|0\n.B0|DQ0|bidirectional|/DDR0_DQ0\n"
     ".B1|DQ1|bidirectional|/DDR0_DQ1\n.B2|DQ2|bidirectional|/DDR0_DQ2\n"
     ".B3|DQ3|bidirectional|/DDR0_DQ3\n.B4|DQ4|bidirectional|/DDR0_DQ4\n"
     ".B5|DQ5|bidirectional|/DDR0_DQ5\n.B6|DQ6|bidirectional|/DDR0_DQ6\n"
     ".B7|DQ7|bidirectional|/DDR0_DQ7\n.C1|DQS|bidirectional|/DDR0_DQS0_P\n"
     ".C2|~{DQS}|bidirectional|/DDR0_DQS0_N\n.C3|DM/TDQS|bidirectional|/DDR0_DM0\n"
     ".C4|VSS|power_in|GND\nU3|Package_BGA:FBGA-78|DDR3|s1|20001|0|0\n"
     ".B0|DQ0|bidirectional|/DDR1_DQ0\n.B1|DQ1|bidirectional|/DDR1_DQ1\n"
     ".B2|DQ2|bidirectional|/DDR1_DQ2\n.B3|DQ3|bidirectional|/DDR1_DQ3\n"
     ".B4|DQ4|bidirectional|/DDR1_DQ4\n.B5|DQ5|bidirectional|/DDR1_DQ5\n"
     ".B6|DQ6|bidirectional|/DDR1_DQ6\n.B7|DQ7|bidirectional|/DDR1_DQ7\n"
     ".C1|DQS|bidirectional|/DDR1_DQS0_P\n.C2|~{DQS}|bidirectional|/DDR1_DQS0_N\n"
     ".C3|DM/TDQS|bidirectional|/DDR1_DM0\n.C4|VSS|power_in|GND\n",
     "memory_lane U1;memory_lane U1;pair /DDR0_DQS0_P;pair /DDR1_DQS0_P;"},
    {"two memories on an FPGA",
     "U1|Package_BGA:BGA-900|SOC|s1|0|0|0\n.A1|IO_L1P|bidirectional|/DDR0_DQ0\n"
     ".A2|IO_L2P|bidirectional|/DDR0_DQ1\n.A3|IO_L3P|bidirectional|/DDR0_DQ2\n"
     ".A4|IO_L4P|bidirectional|/DDR0_DQ3\n.A5|IO_L5P|bidirectional|/DDR0_DQ4\n"
     ".A6|IO_L6P|bidirectional|/DDR0_DQ5\n.A7|IO_L7P|bidirectional|/DDR0_DQ6\n"
     ".A8|IO_L8P|bidirectional|/DDR0_DQ7\n.A9|IO_L3P_T0_DQS_34|bidirectional|/DDR0_DQS0_P\n"
     ".A10|IO_L3N_T0_DQS_34|bidirectional|/DDR0_DQS0_N\n.A11|IO_L11N|bidirectional|/DDR0_DM0\n"
     ".A12|IO_L12P|bidirectional|/DDR1_DQ0\n.A13|IO_L13P|bidirectional|/DDR1_DQ1\n"
     ".A14|IO_L14P|bidirectional|/DDR1_DQ2\n.A15|IO_L15P|bidirectional|/DDR1_DQ3\n"
     ".A16|IO_L16P|bidirectional|/DDR1_DQ4\n.A17|IO_L17P|bidirectional|/DDR1_DQ5\n"
     ".A18|IO_L18P|bidirectional|/DDR1_DQ6\n.A19|IO_L19P|bidirectional|/DDR1_DQ7\n"
     ".A20|IO_L20N|bidirectional|/DDR1_DQS0_P\n.A21|IO_L21N|bidirectional|/DDR1_DQS0_N\n"
     ".A22|IO_L22N|bidirectional|/DDR1_DM0\n.Z1|VSS|power_in|GND\n"
     "U2|Package_BGA:FBGA-78|DDR3|s1|20000|0|0\n.B0|DQ0|bidirectional|/DDR0_DQ0\n"
     ".B1|DQ1|bidirectional|/DDR0_DQ1\n.B2|DQ2|bidirectional|/DDR0_DQ2\n"
     ".B3|DQ3|bidirectional|/DDR0_DQ3\n.B4|DQ4|bidirectional|/DDR0_DQ4\n"
     ".B5|DQ5|bidirectional|/DDR0_DQ5\n.B6|DQ6|bidirectional|/DDR0_DQ6\n"
     ".B7|DQ7|bidirectional|/DDR0_DQ7\n.C1|DQS|bidirectional|/DDR0_DQS0_P\n"
     ".C2|~{DQS}|bidirectional|/DDR0_DQS0_N\n.C3|DM/TDQS|bidirectional|/DDR0_DM0\n"
     ".C4|VSS|power_in|GND\nU3|Package_BGA:FBGA-78|DDR3|s1|20001|0|0\n"
     ".B0|DQ0|bidirectional|/DDR1_DQ0\n.B1|DQ1|bidirectional|/DDR1_DQ1\n"
     ".B2|DQ2|bidirectional|/DDR1_DQ2\n.B3|DQ3|bidirectional|/DDR1_DQ3\n"
     ".B4|DQ4|bidirectional|/DDR1_DQ4\n.B5|DQ5|bidirectional|/DDR1_DQ5\n"
     ".B6|DQ6|bidirectional|/DDR1_DQ6\n.B7|DQ7|bidirectional|/DDR1_DQ7\n"
     ".C1|DQS|bidirectional|/DDR1_DQS0_P\n.C2|~{DQS}|bidirectional|/DDR1_DQS0_N\n"
     ".C3|DM/TDQS|bidirectional|/DDR1_DM0\n.C4|VSS|power_in|GND\n",
     "memory_lane U1;memory_lane U1;pair /DDR0_DQS0_P;pair /DDR1_DQS0_P;"},
    {"charger with the input of its switches on PMID",
     "U1|Package_DFN_QFN:WQFN-24-1EP_4x4mm|CHG0001|s1|0|0|0\n.1|VBUS|power_in|VBUS\n"
     ".13|BAT|passive|+BATT\n.14|BAT|passive|+BATT\n.15|SYS|passive|VSYS\n.16|SYS|passive|VSYS\n"
     ".17|PGND|power_in|GND\n.18|PGND|passive|GND\n.19|SW|power_out|Net-(U1-SW-Pad19)\n"
     ".20|SW|passive|Net-(U1-SW-Pad19)\n.21|BTST|passive|Net-(U1-BTST)\n"
     ".22|REGN|power_out|Net-(U1-REGN)\n.23|PMID|power_out|Net-(U1-PMID)\n"
     ".24|VFB|input|VSYS\n"
     "L1|Inductor_SMD:L_Taiyo-Yuden_MD-5050|2.2uH|s1|5000|0|0\n.1||passive|Net-(U1-SW-Pad19)\n"
     ".2||passive|VSYS\nC1|Capacitor_SMD:C_0603|1uF|s1|-5000|0|0\n.1||passive|VBUS\n"
     ".2||passive|GND\nC2|Capacitor_SMD:C_0805|10uF|s1|-1000|-3000|0\n.1||passive|Net-(U1-PMID)\n"
     ".2||passive|GND\nC3|Capacitor_SMD:C_0805|22uF|s1|9000|0|0\n.1||passive|VSYS\n"
     ".2||passive|GND\nC4|Capacitor_SMD:C_0805|10uF|s1|9000|5000|0\n.1||passive|+BATT\n"
     ".2||passive|GND\nC5|Capacitor_SMD:C_0402|47nF|s1|3000|-3000|0\n.1||passive|Net-(U1-BTST)\n"
     ".2||passive|Net-(U1-SW-Pad19)\nC6|Capacitor_SMD:C_0603|4.7uF|s1|3000|-6000|0\n"
     ".1||passive|Net-(U1-REGN)\n.2||passive|GND\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"converter with BVIN beside the USB input",
     "U1|Package_DFN_QFN:QFN-20|PMIC0002|s1|0|0|0\n.7|FB|input|FBN\n.12|BVIN|power_in|VSYS\n"
     ".13|SW|power_out|SW1\n.17|BAT|passive|+BATT\n.18|VOUT|power_out|VSYS\n"
     ".20|VBUS|power_in|VBUS\n.21|GND|power_in|GND\nL1|Inductor_SMD:L_1210|10u|s1|5000|0|0\n"
     ".1||passive|SW1\n.2||passive|+1V8\nC1|Capacitor_SMD:C_0805|10u|s1|0|5000|0\n"
     ".1||passive|VSYS\n.2||passive|GND\nC2|Capacitor_SMD:C_0805|10u|s1|5000|5000|0\n"
     ".1||passive|+1V8\n.2||passive|GND\nC3|Capacitor_SMD:C_0805|10u|s1|9000|5000|0\n"
     ".1||passive|VBUS\n.2||passive|GND\nR1|Resistor_SMD:R_0402|100k|s1|9000|9000|0\n"
     ".1||passive|+1V8\n.2||passive|FBN\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"step-up converter with a filter at VIN",
     "U1|Package_DFN_QFN:VQFN-20|TPS0004|s1|0|0|0\n.1|VCC|power_out|Net-(U1-VCC)\n"
     ".9|VIN|power_in|Net-(U1-VIN)\n.4|SW|passive|SW\n.5|SW|passive|SW\n.14|VOUT|power_out|+9V\n"
     ".17|FB|input|FBN\n.21|PGND|power_in|GND\nR1|Resistor_SMD:R_0402|10|s1|-3000|0|0\n"
     ".1||passive|VBAT\n.2||passive|Net-(U1-VIN)\nC1|Capacitor_SMD:C_0402|1u|s1|-2000|3000|0\n"
     ".1||passive|Net-(U1-VIN)\n.2||passive|GND\nL1|Inductor_SMD:L_7.3x7.3|1.2u|s1|5000|-8000|0\n"
     ".1||passive|VBAT\n.2||passive|SW\nC2|Capacitor_SMD:C_0805|22u|s1|9000|0|0\n.1||passive|+9V\n"
     ".2||passive|GND\nC3|Capacitor_SMD:C_0805|10u|s1|9000|-9000|0\n.1||passive|VBAT\n"
     ".2||passive|GND\nC4|Capacitor_SMD:C_0805|2u2|s1|-9000|-9000|0\n.1||passive|Net-(U1-VCC)\n"
     ".2||passive|GND\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"step-down converter with a current limit resistor at its transistor",
     "U1|Package_SO:SOIC-8_3.9x4.9mm_P1.27mm|CONV0002|s1|0|0|0\n"
     ".1|SwC|open_collector|Net-(U1-Ipk)\n.2|SwE|open_emitter|Net-(D1-K)\n"
     ".3|TC|passive|Net-(U1-TC)\n.4|GND|power_in|GND\n.5|Vfb|input|Net-(U1-Vfb)\n"
     ".6|Vin|power_in|+24V\n.7|Ipk|input|Net-(U1-Ipk)\n.8|DC|open_collector|Net-(U1-Ipk)\n"
     "R1|Resistor_SMD:R_1206|0R33|s1|5000|0|0\n.1||passive|+24V\n.2||passive|Net-(U1-Ipk)\n"
     "D1|Diode_SMD:D_SMA|SS14|s1|8000|0|0\n.1|K|passive|Net-(D1-K)\n.2|A|passive|GND\n"
     "L1|Inductor_SMD:L_12x12mm_H8mm|220uH|s1|12000|0|0\n.1||passive|Net-(D1-K)\n.2||passive|+5V\n"
     "C1|Capacitor_THT:CP_Radial_D8.0mm_P3.50mm|100u|s1|0|9000|0\n.1||passive|+24V\n"
     ".2||passive|GND\nC2|Capacitor_THT:CP_Radial_D8.0mm_P3.50mm|470u|s1|12000|9000|0\n"
     ".1||passive|+5V\n.2||passive|GND\nC3|Capacitor_SMD:C_0603|470p|s1|0|15000|0\n"
     ".1||passive|Net-(U1-TC)\n.2||passive|GND\nR2|Resistor_SMD:R_0603|3k6|s1|15000|0|0\n"
     ".1||passive|+5V\n.2||passive|Net-(U1-Vfb)\nR3|Resistor_SMD:R_0603|1k2|s1|15000|3000|0\n"
     ".1||passive|Net-(U1-Vfb)\n.2||passive|GND\n",
     "converter U1;?sense_resistor R1;decoupling U1;"},
    {"converter with a sense resistor behind the inductor",
     "U1|Package_DFN_QFN:QFN-32-1EP_5x5mm|CTRL0002|s1|0|0|0\n.1|SENSE1-|input|+5V\n"
     ".32|SENSE1+|input|Net-(L1-Pad2)\n.31|VFB1|input|FB1\n.19|INTVcc|power_out|INTVCC\n"
     ".21|PGND|power_in|GND\n.22|Vin|power_in|+24V\n.23|BG1|output|BG1\n.26|SW1|output|SW1\n"
     ".27|TG1|output|TG1\n.91|BST1|passive|BOOT_X1\n"
     "Q1|Package_SO:PowerPAK_SO-8_Single|N|s1|6000|0|0\n.1|S|passive|SW1\n.4|G|input|TG1\n"
     ".5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK_SO-8_Single|N|s1|6000|9000|0\n.1|S|passive|GND\n.4|G|input|BG1\n"
     ".5|D|passive|SW1\n"
     "L1|Inductor_SMD:L_12x12mm_H8mm|4.7uH|s1|12000|0|0\n.1||passive|SW1\n"
     ".2||passive|Net-(L1-Pad2)\n"
     "R1|Resistor_SMD:R_2512|5m|s1|18000|0|0\n.1||passive|Net-(L1-Pad2)\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_1206|10u|s1|0|5000|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_1206|47u|s1|20000|5000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0603|4u7|s1|0|8000|0\n.1||passive|INTVCC\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|SW1\n",
     "converter U1;gate_driver U1;gate_driver U1;sense_resistor R1;decoupling U1;"},
    {"USB with the choke footprint of KiCad",
     "U1|Package_QFP:LQFP-48|MCU|s1|0|0|0\n.1|USB_DP|bidirectional|/USB_DP\n"
     ".2|USB_DM|bidirectional|/USB_DM\n.3|VSS|power_in|GND\n"
     "L1|Inductor_SMD:L_CommonModeChoke_Coilcraft_0805USB|CHOKE|s1|5000|0|0\n.1||passive|/USB_DP\n"
     ".2||passive|/USB_DM\n.3||passive|/CONN_DM\n.4||passive|/CONN_DP\n"
     "J1|Connector_USB:USB_A|USB_A|s1|10000|0|0\n.2|D-|bidirectional|/CONN_DM\n"
     ".3|D+|bidirectional|/CONN_DP\n.4|GND|passive|GND\n",
     "pair /CONN_DP;protection L1;"},
    {"oscillator with a bead in its supply",
     "X1|Oscillator:Oscillator_SMD_Abracon_ASE-4Pin_3.2x2.5mm|25.000MHZ|s1|0|0|0\n"
     ".1|EN|input|Net-(X1-Vdd)\n.2|GND|power_in|GND\n.3|OUT|output|CLK_25M\n"
     ".4|Vdd|power_in|Net-(X1-Vdd)\nFB1|Inductor_SMD:L_0603|600R|s1|-5000|0|0\n.1||passive|+3V3\n"
     ".2||passive|Net-(X1-Vdd)\nC1|Capacitor_SMD:C_0402|100n|s1|-2000|0|0\n"
     ".1||passive|Net-(X1-Vdd)\n.2||passive|GND\nU1|Package_QFP:LQFP-48|PHY|s1|9000|0|0\n"
     ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.5|XI|input|CLK_25M\n"
     "C2|Capacitor_SMD:C_0402|100n|s1|8000|3000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "crystal X1;decoupling U1;"},
    {"oscillator with a differential output",
     "X1|Oscillator:Oscillator_SMD_SiTime_SiT9121-6Pin_3.2x2.5mm|100MHz|s1|0|0|0\n"
     ".1|OE|input|+2V5\n.3|GND|power_in|GND\n.4|OUT|output|CLK100_P\n.5|~{OUT}|output|CLK100_N\n"
     ".6|VDD|power_in|+2V5\nU1|Package_BGA:BGA-256|FPGA|s1|9000|0|0\n"
     ".A1|IO_L12P_MRCC|input|CLK100_P\n.A2|IO_L12N_MRCC|input|CLK100_N\n.A3|GND|power_in|GND\n",
     "crystal X1;pair CLK100_P;"},
    {"three-phase driver with SPA and SNA",
     "U1|Package_DFN_QFN:VQFN-40-1EP_6x6mm|DRV0003|s1|0|0|0\n.6|GHA|output|GHA\n"
     ".7|SHA|input|PHA\n.8|GLA|output|GLA\n.9|SPA|input|SPA\n.10|SNA|input|SNA\n"
     ".20|VM|power_in|+24V\n.21|AGND|power_in|GND\n.41|PGND|power_in|GND\n"
     ".91|BSTA|passive|BOOT_X1\n"
     "Q1|Package_SO:PowerPAK_SO-8|N|s1|9000|0|0\n.1|S|passive|PHA\n.4|G|input|GHA\n"
     ".5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK_SO-8|N|s1|9000|9000|0\n.1|S|passive|SPA\n.4|G|input|GLA\n"
     ".5|D|passive|PHA\n"
     "R1|Resistor_SMD:R_2512|1m|s1|9000|15000|0\n.1||passive|SPA\n.2||passive|GND\n"
     "C1|Capacitor_SMD:C_1206|10u|s1|15000|0|0\n.1||passive|+24V\n.2||passive|GND\n"
     "NT1|NetTie:NetTie-2|NT|s1|15000|20000|0\n.1|1|passive|SNA\n.2|2|passive|GND\n"
     "J1|Connector:Conn_01x03|MOTOR|s1|25000|0|0\n.1|1|passive|PHA\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHA\n",
     "converter PHA;gate_driver U1;gate_driver U1;sense_resistor R1;decoupling U1;"},
    {"optocoupler without pin names beside an isolator",
     "U3|Package_SO:SOIC-8_7.5x5.85mm_P1.27mm|ISO7721|s1|0|30000|0\n"
     ".1|VCC1|power_in|+3V3|-4700|-1905\n.2|OUTA|output|DOUT|-4700|-635\n"
     ".3|INB|input|TX|-4700|635\n.4|GND1|power_in|GND|-4700|1905\n"
     ".5|GND2|power_in|GND_ISO|4700|1905\n.6|OUTB|output|TX_ISO|4700|635\n"
     ".7|INA|input|RX_ISO|4700|-635\n.8|VCC2|power_in|+5V_ISO|4700|-1905\n"
     "U2|Package_SO:SOIC-8|MCU|s1|30000|0|0\n.1|VDD|power_in|+3V3\n.2|RX|input|DOUT\n"
     ".3|VSS|power_in|GND\n.4|TX|output|TX\n.5|PB1|output|EN\n"
     "U4|Package_SO:SOIC-8|RS485|s1|0|60000|0\n.1|RO|output|RX_ISO\n.2|DE|input|EN_ISO\n"
     ".4|DI|input|TX_ISO\n.5|GND|power_in|GND_ISO\n.8|VCC|power_in|+5V_ISO\n"
     "U1|Package_DIP:DIP-4_W7.62mm|PC817X|s1|0|0|0\n.1||passive|Net-(R1-Pad2)|0|0\n"
     ".2||passive|EN|0|2540\n.3||passive|GND_ISO|7620|2540\n.4||passive|EN_ISO|7620|0\n"
     "R1|Resistor_SMD:R_0402|470|s1|-10000|0|0\n.1||passive|+3V3\n.2||passive|Net-(R1-Pad2)\n"
     "R2|Resistor_SMD:R_0402|10k|s1|-10000|5000|0\n.1||passive|+5V_ISO\n.2||passive|EN_ISO\n",
     "isolation U1;isolation U3;?decoupling U2;?decoupling U3;?decoupling U3;?decoupling U4;"},
    {"optocoupler at a field input",
     "U1|Package_DIP:DIP-4_W7.62mm|LTV-817S|s1|0|0|0\n.1||passive|Net-(R1-Pad2)|0|0\n"
     ".2||passive|DI_N|0|2540\n.3||passive|GND|7620|2540\n.4||passive|DI|7620|0\n"
     "R1|Resistor_SMD:R_1206|2k2|s1|-10000|0|0\n.1||passive|DI_P\n.2||passive|Net-(R1-Pad2)\n"
     "J1|TerminalBlock:TerminalBlock_bornier-2|IN|s1|-20000|0|0\n.1|Pin_1|passive|DI_P\n"
     ".2|Pin_2|passive|DI_N\nU2|Package_SO:SOIC-8|MCU|s1|30000|0|0\n.1|VDD|power_in|+3V3\n"
     ".2|PB0|input|DI\n.3|VSS|power_in|GND\n.4|TX|output|TX\n.5|PB1|output|EN\n"
     "C1|Capacitor_SMD:C_0402|100n|s1|30000|5000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "isolation U1;decoupling U2;"},
    {"mains module with an optocoupler",
     "U3|Converter_ACDC:Converter_ACDC_Hi-Link_HLK-PMxx|PSU0001|s1|0|0|0\n"
     ".1|AC/L|power_in|LINE|0|0\n.2|AC/N|power_in|NEUTRAL|0|5000\n"
     ".3|-Vout|power_out|GND|29080|-5000\n.4|+Vout|power_out|+5V|29080|10000\n"
     "U1|Package_DIP:DIP-4_W7.62mm|PC817|s1|0|40000|0\n.1|A|passive|Net-(U1-Pad1)|0|0\n"
     ".2|K|passive|NEUTRAL|0|2540\n.3|E|passive|GND|7620|2540\n.4|C|passive|ZC|7620|0\n"
     "R1|Resistor_SMD:R_1206|100k|s1|-10000|40000|0\n.1||passive|LINE\n.2||passive|Net-(U1-Pad1)\n"
     "R2|Resistor_SMD:R_0402|10k|s1|15000|40000|0\n.1||passive|+5V\n.2||passive|ZC\n"
     "U2|Package_SO:SOIC-8|MCU|s1|30000|40000|0\n.1|VDD|power_in|+5V\n.2|PB0|input|ZC\n"
     ".3|VSS|power_in|GND\nJ1|TerminalBlock:TerminalBlock_bornier-2|AC|s1|-20000|0|0\n"
     ".1|Pin_1|passive|LINE\n.2|Pin_2|passive|NEUTRAL\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|30000|20000|0\n.1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;isolation U3;decoupling U2;"},
    {"relay with a transistor and an optocoupler",
     "K1|Relay_THT:Relay_SPDT_SANYOU_SRD_Series_Form_C|SRD-05VDC|s1|0|0|0\n.1||passive|LINE|0|0\n"
     ".2||passive|+5V|1950|6050\n.3||passive|LOAD_NO|14150|6050\n.4||passive|LOAD_NC|14200|-6000\n"
     ".5||passive|COIL|1950|-5950\nJ1|TerminalBlock:TB|OUT|s1|30000|0|0\n.1|1|passive|LINE\n"
     ".2|2|passive|LOAD_NO\n.3|3|passive|LOAD_NC\n.4|4|passive|NEUTRAL\n"
     "Q1|Package_TO_SOT_SMD:SOT-23|2N7002|s1|-9000|0|0\n.1|G|input|RLY\n.2|S|passive|GND\n"
     ".3|D|passive|COIL\nU2|Package_SO:SOIC-8|MCU|s1|-30000|0|0\n.1|VDD|power_in|+5V\n"
     ".2|PB0|output|RLY\n.3|VSS|power_in|GND\n.5|PB3|input|ZC\n"
     "C1|Capacitor_SMD:C_0402|100n|s1|-30000|5000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "U1|Package_DIP:DIP-4_W7.62mm|PC817 opto|s1|0|40000|0\n.1|A|passive|Net-(R1-Pad2)|0|0\n"
     ".2|K|passive|NEUTRAL|0|2540\n.3|E|passive|GND|7620|2540\n.4|C|passive|ZC|7620|0\n"
     "R1|Resistor_SMD:R_1206|100k|s1|-10000|40000|0\n.1||passive|LINE\n.2||passive|Net-(R1-Pad2)\n",
     "isolation K1;isolation U1;decoupling U2;"},
    {"relay with a diode at its coil",
     "K1|Relay_THT:Relay_SPST|RLY0001|s1|0|0|0\n.1||passive|+24V|0|0\n.2||passive|LOAD|0|5000\n"
     ".3||passive|+12V|10000|0\n.4||passive|COIL|10000|5000\n"
     "D1|Diode_SMD:D_SMA|S1M|s1|5000|9000|0\n.1|K|passive|+12V\n.2|A|passive|COIL\n"
     "Q1|Package_TO_SOT_SMD:SOT-23|NMOS|s1|9000|9000|0\n.1|G|input|RLY\n.2|S|passive|GND\n"
     ".3|D|passive|COIL\nD2|Diode_SMD:D_SMA|S1M|s1|-9000|0|0\n.1|K|passive|LOAD\n"
     ".2|A|passive|GND_L\nJ1|Connector:Conn_01x03|LOAD|s1|-20000|0|0\n.1|1|passive|+24V\n"
     ".2|2|passive|LOAD\n.3|3|passive|GND_L\n",
     "?protection D2;isolation K1;"},
    {"power LED with a thermal pad",
     "D1|LED_SMD:LED_Cree-XHP50_6V|XHP50|s1|0|0|0\n.1|K|passive|LK|-2500|0|600|4000\n"
     ".2|A|passive|LA|2500|0|600|4000\n.3|PAD|passive|GND|0|0|3600|4600\n",
     "thermal_pad D1;"},
    {"transistor with a tab on the switch net",
     "U1|Package_SO:SOIC-8|DRV0004|s1|0|0|0\n.1|HO|output|GH\n.2|VS|passive|PHASE\n"
     ".3|LO|output|GL\n.4|COM|power_in|GND\n.91|BST|passive|BOOT_X1\n.99|VCC|power_in|+12V\n"
     "Q1|Package_TO_SOT_SMD:TO-252-2|NMOS|s1|9000|0|0\n.1|G|input|GH|-2300|-4000|1000|1000\n"
     ".2|D|passive|+48V|0|3000|6000|6000\n.3|S|passive|PHASE|2300|-4000|1000|1000\n"
     "Q2|Package_TO_SOT_SMD:TO-252-2|NMOS|s1|9000|20000|0\n"
     ".1|G|input|GL|-2300|-4000|1000|1000\n.2|D|passive|PHASE|0|3000|6000|6000\n"
     ".3|S|passive|GND|2300|-4000|1000|1000\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|15000|0|0\n.1||passive|+48V\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHASE\n"
     "C99|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter PHASE;gate_driver U1;gate_driver U1;thermal_pad Q1;thermal_pad Q2;decoupling U1;"},
    {"a resistor of 4.7 Mohm across an isolation barrier",
     "U1|Package_SO:SOIC-8W|ISO0009|s1|0|0|0\n.1|INA|input|TX|-4700|-635\n"
     ".2|GND1|power_in|GND|-4700|1905\n.3|GND2|power_in|GND_B|4700|1905\n"
     ".4|OUTA|output|TXI|4700|-635\nR1|Resistor_SMD:R_2512|4M7|s1|0|5000|0\n.1||passive|GND\n"
     ".2||passive|GND_B\n",
     "isolation U1;"},
    {"isolator with its rows above each other",
     "U1|Package_SO:SOIC-8W|ISO0011|s1|0|0|0\n.1|VDD1|power_in|+5V|0|0\n"
     ".2|GND1|power_in|GND|1270|0\n.3|GND2|power_in|GND_B|1270|9400\n"
     ".4|VDD2|power_in|+5V_B|0|9400\nC1|Capacitor_SMD:C_0402|100n|s1|3000|0|0\n.1||passive|+5V\n"
     ".2||passive|GND\nC2|Capacitor_SMD:C_0402|100n|s1|3000|9400|0\n.1||passive|+5V_B\n"
     ".2||passive|GND_B\n",
     "isolation U1;decoupling U1;decoupling U1;"},
    {"an IC that is not fitted keeps its obligations",
     "U1|Package_SO:SOIC-8|FLASH|s1|0|0|0|dnp\n.8|VCC|power_in|+3V3\n.4|GND|power_in|GND\n"
     "C1|Capacitor_SMD:C_0402|100n|s1|0|3000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "decoupling U1;"},
    {"the capacitor of the same sheet comes first",
     "U1|Package_SO:SOIC-8|FLASH|s1|0|0|0\n.8|VCC|power_in|+3V3|0|0\n.4|GND|power_in|GND|3000|0\n"
     "U2|Package_SO:SOIC-8|FLASH|s2|20000|0|0\n.8|VCC|power_in|+3V3|0|0\n"
     ".4|GND|power_in|GND|3000|0\nC1|Capacitor_SMD:C_0402|100n|s2|1000|0|0\n.1||passive|+3V3\n"
     ".2||passive|GND\nC2|Capacitor_SMD:C_0402|100n|s1|19000|0|0\n.1||passive|+3V3\n"
     ".2||passive|GND\n",
     "decoupling U1;decoupling U2;"},
    {"step-up or step-down converter without a clear name",
     "U1|Package_DFN_QFN:QFN-12|TPS0005|s1|0|0|0\n.1|VIN|power_in|VBAT\n.2|SW|output|LX\n"
     ".3|VOUT|power_out|VSUPPLY\n.4|GND|power_in|GND\nL1|Inductor_SMD:L_1210|2u2|s1|5000|0|0\n"
     ".1||passive|LX\n.2||passive|VMID\nC1|Capacitor_SMD:C_0805|10u|s1|0|5000|0\n"
     ".1||passive|VBAT\n.2||passive|GND\nC2|Capacitor_SMD:C_0805|10u|s1|3000|5000|0\n"
     ".1||passive|VSUPPLY\n.2||passive|GND\nC3|Capacitor_SMD:C_0805|22u|s1|6000|5000|0\n"
     ".1||passive|VMID\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"supply choke with a capacitor on each side",
     "L1|Inductor_SMD:L_CommonMode_Wuerth_WE-SL2|CHOKE|s1|0|0|0\n.1|1|passive|VIN_A\n"
     ".2|2|passive|VIN_B\n.3|3|passive|GND\n.4|4|passive|GND_A\n"
     "J1|Connector:Conn_01x02|X|s1|-9000|0|0\n.1|1|passive|VIN_A\n.2|2|passive|GND_A\n"
     "C1|Capacitor_SMD:C_1206|10u|s1|9000|0|0\n.1||passive|VIN_B\n.2||passive|GND\n",
     "protection L1;"},
    {"pair with crossed names behind its resistors",
     "U1|Package_QFP:LQFP-48|MCU|s1|0|0|0\n.1|USB_DP|bidirectional|/A_P\n"
     ".2|USB_DM|bidirectional|/A_N\n.3|VSS|power_in|GND\nR1|Resistor_SMD:R_0402|22R|s1|3000|0|0\n"
     ".1||passive|/A_P\n.2||passive|/B_N\nR2|Resistor_SMD:R_0402|22R|s1|3000|2000|0\n"
     ".1||passive|/A_N\n.2||passive|/B_P\nJ1|Connector_USB:USB_A|USB_A|s1|10000|0|0\n"
     ".2|D-|bidirectional|/B_N\n.3|D+|bidirectional|/B_P\n.4|GND|passive|GND\n",
     "pair /A_P;"},
    {"buck-boost converter with a quiet supply pin before its input",
     "U1|VSON|TPS0063\n.1|VINA|power_in|VINA\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|VOUT|power_out|+3V3\n.6|L2|passive|LL2\n.8|L1|passive|LL1\n"
     ".10|VIN|power_in|VBAT\n.12|EN|input|VBAT\n.13|PS/SYNC|input|GND\n"
     ".14|PG|open_collector|PG\n.15|PGND|power_in|GND\nL1|L_4x4|1u5\n.1||passive|LL1\n"
     ".2||passive|LL2\nC1|C_0402|10u\n.1||passive|VBAT\n.2||passive|GND\nC2|C_0402|22u\n"
     ".1||passive|+3V3\n.2||passive|GND\nC3|C_0402|100n\n.1||passive|VINA\n"
     ".2||passive|GND\nR3|R_0402|100\n.1||passive|VBAT\n.2||passive|VINA\nR1|R_0402|1M\n"
     ".1||passive|+3V3\n.2||passive|FB\nR2|R_0402|180k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"converter with two channels and one input",
     "U1|DFN-10-1EP|LTC0034\n.1|VFB1|input|FB1\n.2|RUN1|input|+5V\n.3|VIN|power_in|+5V\n"
     ".4|SW1|output|SW1\n.5|GND|power_in|GND\n.6|MODE/SYNC|input|GND\n.7|SW2|output|SW2\n"
     ".8|~{POR}|open_collector|POR\n.9|RUN2|input|+5V\n.10|VFB2|input|FB2\nL1|L_4x4|2u2\n"
     ".1||passive|SW1\n.2||passive|+1V8\nL2|L_4x4|2u2\n.1||passive|SW2\n.2||passive|+2V5\n"
     "C1|C_0402|10u\n.1||passive|+5V\n.2||passive|GND\nC2|C_0402|10u\n.1||passive|+1V8\n"
     ".2||passive|GND\nC3|C_0402|10u\n.1||passive|+2V5\n.2||passive|GND\nR1|R_0402|100k\n"
     ".1||passive|+1V8\n.2||passive|FB1\nR2|R_0402|100k\n.1||passive|FB1\n"
     ".2||passive|GND\nR3|R_0402|100k\n.1||passive|+2V5\n.2||passive|FB2\nR4|R_0402|100k\n"
     ".1||passive|FB2\n.2||passive|GND\n",
     "converter U1;converter U1;decoupling U1;"},
    {"controller and a power stage in another IC",
     "U1|QFN-16|TPS0040\n.1|VIN|power_in|+12V\n.2|SW|input|SW\n.3|FB|input|FB\n"
     ".4|PWM|output|PWM\n.5|GND|power_in|GND\nU2|SON-8|CSD0095\n.1|VIN|power_in|+12V\n"
     ".2|VSW|output|SW\n.3|PGND|power_in|GND\n.4|PWM|input|PWM\n.5|VDD|power_in|+5V\n"
     ".6|BOOT|passive|BT\nL1|L_10x10|470n\n.1||passive|SW\n.2||passive|+1V0\n"
     "C1|C_1210|22u\n.1||passive|+12V\n.2||passive|GND\nC2|C_1210|100u\n.1||passive|+1V0\n"
     ".2||passive|GND\nC3|C_0603|1u\n.1||passive|+5V\n.2||passive|GND\nC4|C_0603|100n\n"
     ".1||passive|BT\n.2||passive|SW\nR1|R_0402|10k\n.1||passive|+1V0\n.2||passive|FB\n"
     "R2|R_0402|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U2;decoupling U1;decoupling U2;decoupling U2;"},
    {"controller and a driver in another IC",
     "U1|QFN|UCD0007\n.1|VIN|power_in|+5V\n.2|PHASE|input|SW\n.3|PWM|output|PWM\n"
     ".4|FB|input|FB\n.5|AGND|power_in|GND\n"
     "U2|SOIC-8|LM0051\n.1|VDD|power_in|+12V\n.2|HI|input|PWM\n.3|LI|input|PWMN\n"
     ".4|VSS|power_in|GND\n.5|LO|output|LO\n.6|HS|passive|SW\n.7|HO|output|HO\n"
     ".8|HB|passive|HB\n"
     "Q1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|HO\n.5|D|passive|+48V\n"
     "Q2|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|LO\n.5|D|passive|SW\n"
     "L1|L_4x4|10u\n.1||passive|SW\n.2||passive|+3V3\n"
     "C1|C_0402|10u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C_0402|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C3|C_0402|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C4|C_0402|1u\n.1||passive|+5V\n.2||passive|GND\n"
     "R1|R_0402|10k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R2|R_0402|10k\n.1||passive|FB\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWMN\n"
     "C91|C|100n\n.1||passive|HB\n.2||passive|SW\n",
     "converter U2;gate_driver U2;gate_driver U2;decoupling U1;decoupling U2;"},
    {"step-up converter with two outputs",
     "U1|SOT-23-5|LT0019\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|~{SHDN}|input|EN\n.5|VIN|power_in|+5V\nL1|L_4x4|10u\n.1||passive|+5V\n"
     ".2||passive|SW\nD1|D_SOD-123|SCHOTTKY\n.1|K|passive|+15V\n.2|A|passive|SW\n"
     "D2|D_SOD-123|SCHOTTKY\n.1|K|passive|VAUX\n.2|A|passive|SW\nC1|C_0805|10u\n"
     ".1||passive|+5V\n.2||passive|GND\nC2|C_0805|10u\n.1||passive|+15V\n.2||passive|GND\n"
     "C3|C_0805|10u\n.1||passive|VAUX\n.2||passive|GND\nR1|R_0402|100k\n.1||passive|+15V\n"
     ".2||passive|FB\nR2|R_0402|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"gate driver with one output for each direction",
     "U1|SOT-23-6|UCC0027\n.1|VDD|power_in|+12V\n.2|OUTH|output|OH\n.3|OUTL|output|OL\n"
     ".4|GND|power_in|GND\n.5|IN-|input|GND\n.6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "R1|R_0603|10R\n.1||passive|OH\n.2||passive|GATE\n"
     "R2|R_0603|2R2\n.1||passive|OL\n.2||passive|GATE\n"
     "Q1|TO-252-2|NMOS\n.1|G|input|GATE\n.2|D|passive|LOAD\n.3|S|passive|GND\n"
     "C1|C_0603|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1|Pin_1|passive|LOAD\n.2|Pin_2|passive|+24V\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n",
     "gate_driver U1;decoupling U1;"},
    {"two shunts in parallel",
     "U1|SOIC-8|IR0021\n.1|VCC|power_in|+12V\n.2|IN|input|PWM\n.3|~{SD}|input|SD\n"
     ".4|COM|power_in|GND\n.5|LO|output|LO\n.6|VS|passive|PHA\n.7|HO|output|HO\n"
     ".8|VB|passive|VB\nQ1|SO-8|N\n.1|S|passive|PHA\n.4|G|input|HO\n.5|D|passive|+24V\n"
     "Q2|SO-8|N\n.1|S|passive|ISH\n.4|G|input|LO\n.5|D|passive|PHA\nR1|R_2512|10m\n"
     ".1||passive|ISH\n.2||passive|GND\nR2|R_2512|10m\n.1||passive|ISH\n.2||passive|GND\n"
     "U2|SOT-23-5|INA0018\n.1|OUT|output|IOUT\n.2|GND|power_in|GND\n.3|IN+|input|ISH\n"
     ".4|IN-|input|GND\n.5|VS|power_in|+3V3\n.6|REF|input|GND\nC1|C_1210|10u\n"
     ".1||passive|+24V\n.2||passive|GND\nC2|C_0603|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C3|C_0603|100n\n.1||passive|+3V3\n.2||passive|GND\nC4|C_0603|100n\n.1||passive|VB\n"
     ".2||passive|PHA\nJ1|Conn|M\n.1|Pin_1|passive|PHA\n.2|Pin_2|passive|GND\n",
     "converter PHA;gate_driver U1;gate_driver U1;sense_resistor R1;sense_resistor R2;"
     "decoupling U1;decoupling U2;"},
    {"two monitors at one shunt",
     "R1|R_2512|5m\n.1||passive|VBATT_IN\n.2||passive|+24V\nU1|SOT-23-5|INA0024\n"
     ".1|OUT|output|IOUT\n.2|GND|power_in|GND\n.3|IN+|input|VBATT_IN\n.4|IN-|input|+24V\n"
     ".5|VS|power_in|+3V3\nU2|SOT-23-5|INA0030\n.1|OUT|output|TRIP\n.2|GND|power_in|GND\n"
     ".3|IN+|input|VBATT_IN\n.4|IN-|input|+24V\n.5|VS|power_in|+3V3\nC3|C_0603|100n\n"
     ".1||passive|+3V3\n.2||passive|GND\n",
     "sense_resistor R1;decoupling U1;decoupling U2;"},
    {"converter with four transistors in parallel",
     "U1|QFN|LTC0038\n.1|VIN|power_in|+48V\n.2|SW|passive|SW\n.3|TG|output|TG\n"
     ".4|BG|output|BG\n.5|PGND|power_in|GND\n.6|VFB|input|FB\n.91|BST|passive|BOOT_X1\n"
     "Q1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|TG\n.5|D|passive|+48V\n"
     "Q2|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|TG\n.5|D|passive|+48V\n"
     "Q3|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|TG\n.5|D|passive|+48V\n"
     "Q4|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|TG\n.5|D|passive|+48V\n"
     "Q5|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
     "Q6|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
     "Q7|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
     "Q8|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
     "D1|D_SMA|SCHOTTKY\n.1|K|passive|SW\n.2|A|passive|GND\n"
     "L1|L_4x4|10u\n.1||passive|SW\n.2||passive|+12V\n"
     "C1|C_0402|10u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C_0402|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "R1|R_0402|10k\n.1||passive|+12V\n.2||passive|FB\n"
     "R2|R_0402|1k\n.1||passive|FB\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|SW\n",
     "converter U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"protection of a supply with twelve connector pins",
     "J1|Conn|X\n.1|P|passive|+24V\n.2|P|passive|+24V\n.3|P|passive|+24V\n"
     ".4|P|passive|+24V\n.5|P|passive|+24V\n.6|P|passive|+24V\n.7|P|passive|+24V\n"
     ".8|P|passive|+24V\n.9|P|passive|+24V\n.10|P|passive|+24V\n.11|P|passive|+24V\n"
     ".12|P|passive|+24V\n.13|P|passive|GND\n.14|P|passive|GND\n.15|P|passive|GND\n"
     ".16|P|passive|GND\n.17|P|passive|GND\n.18|P|passive|GND\n.19|P|passive|GND\n"
     ".20|P|passive|GND\nJ2|Conn|X\n.1|P|passive|+24V\n.2|P|passive|GND\n"
     "D1|D_SMC|SMCJ24A\n.1|K|passive|+24V\n.2|A|passive|GND\n",
     "protection D1;"},
    {"crystal with two load capacitors at one pin",
     "U1|LQFP|MCU\n.5|PF0/OSC_IN|bidirectional|XI\n.6|PF1/OSC_OUT|bidirectional|XO\n"
     ".7|VSS|power_in|GND\n.8|VDD|power_in|+3V3\nY1|Crystal_SMD_3225-4Pin|8MHz\n"
     ".1|1|passive|XI\n.2|2|passive|GND\n.3|3|passive|X2\n.4|4|passive|GND\n"
     "R1|R_0402|220\n.1||passive|XO\n.2||passive|X2\nC1|C_0402|18p\n.1||passive|XI\n"
     ".2||passive|GND\nC2|C_0402|18p\n.1||passive|X2\n.2||passive|GND\nC4|C_0402|2p\n"
     ".1||passive|X2\n.2||passive|GND\nR2|R_0402|1M\n.1||passive|XI\n.2||passive|XO\n"
     "C3|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\n",
     "crystal Y1;decoupling U1;"},
    {"two capacitors at the same distance",
     "U1|SOT-23-5|MCU|s1|0|0|0\n.1|VDD|power_in|+3V3|0|0\n.2|GND|power_in|GND|2000|0\n"
     ".3|PA0|bidirectional|X|2000|900\nC1|C_0402|100n|s1|0|-2000|0\n.1||passive|+3V3|0|0\n"
     ".2||passive|GND|900|0\nC2|C_0402|1u|s1|0|2000|0\n.1||passive|+3V3|0|0\n"
     ".2||passive|GND|900|0\n",
     "decoupling U1;"},
    {"isolated gate driver with a floating side",
     "U1|SOIC-8|UCC5320SC\n.1|VCC1|power_in|+3V3|0|0\n.2|IN+|input|P|0|1270\n"
     ".3|IN-|input|GND|0|2540\n.4|GND1|power_in|GND|0|3810\n.5|VCC2|power_in|VB|5400|3810\n"
     ".6|OUTH|output|OH|5400|2540\n.7|OUTL|output|OL|5400|1270\n.8|VEE2|power_in|SW|5400|0\n"
     "U2|SOIC-8|UCC5320SC\n.1|VCC1|power_in|+3V3\n.2|IN+|input|N\n.3|IN-|input|GND\n"
     ".4|GND1|power_in|GND\n.5|VCC2|power_in|+15V\n.6|OUTH|output|G2\n.7|OUTL|output|G2\n"
     ".8|VEE2|power_in|PGND\n"
     "C4|C|1u\n.1||passive|+15V\n.2||passive|PGND\n"
     "R1|R_0402|10\n.1||passive|OH\n.2||passive|G\n"
     "R2|R_0402|4\n.1||passive|OL\n.2||passive|G\n"
     "Q1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|G\n.5|D|passive|+400V\n"
     "Q2|PowerPAK_SO-8|N\n.1|S|passive|PGND\n.4|G|input|G2\n.5|D|passive|SW\n"
     "C1|C_0402|1u\n.1||passive|VB\n.2||passive|SW\n"
     "C2|C_0402|10u\n.1||passive|+400V\n.2||passive|PGND\n"
     "C3|C_0402|1u\n.1||passive|+3V3\n.2||passive|GND\n"
     "J1|Conn|X\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|P\n.2||passive|N\n",
     "converter SW;gate_driver U1;gate_driver U2;?isolation U1;decoupling U1;decoupling U2;decoupling U2;"},
    {"isolated gate driver beside a digital isolator",
     "U1|SOIC-8|UCC5320SC\n.1|VCC1|power_in|+3V3|0|0\n.2|IN+|input|P|0|1270\n"
     ".3|IN-|input|GND|0|2540\n.4|GND1|power_in|GND|0|3810\n"
     ".5|VCC2|power_in|VB|5400|3810\n.6|OUTH|output|OH|5400|2540\n"
     ".7|OUTL|output|OL|5400|1270\n.8|VEE2|power_in|SW|5400|0\nR1|R_0402|10\n"
     ".1||passive|OH\n.2||passive|G\nR2|R_0402|4\n.1||passive|OL\n.2||passive|G\n"
     "Q1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|G\n.5|D|passive|+400V\n"
     "Q2|PowerPAK_SO-8|N\n.1|S|passive|PGND\n.4|G|input|G2\n.5|D|passive|SW\n"
     "C1|C_0402|1u\n.1||passive|VB\n.2||passive|SW\nC2|C_0402|10u\n.1||passive|+400V\n"
     ".2||passive|PGND\nC3|C_0402|1u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|X\n"
     ".1|P|passive|SW\nU2|SOIC-16W|ISO7721\n.1|VCC1|power_in|+3V3|0|0\n"
     ".2|GND1|power_in|GND|0|1270\n.3|INA|input|TX|0|2540\n"
     ".9|GND2|power_in|PGND|9300|2540\n.14|OUTA|output|TX_I|9300|1270\n"
     ".16|VCC2|power_in|+5V|9300|0\nC9|C_0402|1u\n.1||passive|+5V\n.2||passive|PGND\n"
     "U3|QFN|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA1|output|TX\n"
     ".4|PA2|output|P\nU4|QFN|MCU\n.1|VDD|power_in|+5V\n.2|VSS|power_in|PGND\n"
     ".3|PA1|input|TX_I\n",
     "?converter SW;?gate_driver U1;isolation U1;isolation U2;decoupling U1;decoupling U2;decoupling U2;decoupling U3;decoupling U4;"},
    {"isolated gate driver for two transistors",
     "U1|SOIC-16W|UCC21520\n.1|INA|input|PWMH|0|0\n.2|INB|input|PWML|0|1270\n"
     ".3|VCCI|power_in|+3V3|0|2540\n.4|GND|power_in|GND|0|3810\n"
     ".5|DISABLE|input|DIS|0|5080\n.6|DT|input|DT|0|6350\n.8|VCCI|power_in|+3V3|0|8890\n"
     ".9|VSSB|power_in|HVGND|9300|8890\n.10|OUTB|output|OB|9300|7620\n"
     ".11|VDDB|power_in|+15V|9300|6350\n.14|VSSA|power_in|SW|9300|2540\n"
     ".15|OUTA|output|OA|9300|1270\n.16|VDDA|power_in|VBST|9300|0\nR1|R_0805|4R7\n"
     ".1||passive|OA\n.2||passive|GH\nR2|R_0805|4R7\n.1||passive|OB\n.2||passive|GL\n"
     "Q1|TO-247-3|SIC\n.1|G|input|GH|0|0|1000|1000|t\n"
     ".2|D|passive|+400V|3000|0|1000|1000|t\n.3|S|passive|SW|6000|0|1000|1000|t\n"
     "Q2|TO-247-3|SIC\n.1|G|input|GL|0|0|1000|1000|t\n.2|D|passive|SW|3000|0|1000|1000|t\n"
     ".3|S|passive|HVGND|6000|0|1000|1000|t\nL1|L_T|100u\n.1||passive|SW\n"
     ".2||passive|+200V\nC1|C_F|10u\n.1||passive|+400V\n.2||passive|HVGND\nC2|C_F|10u\n"
     ".1||passive|+200V\n.2||passive|HVGND\nC3|C_0603|1u\n.1||passive|+15V\n"
     ".2||passive|HVGND\nC4|C_0603|1u\n.1||passive|VBST\n.2||passive|SW\nC5|C_0603|100n\n"
     ".1||passive|+3V3\n.2||passive|GND\n",
     "converter L1;gate_driver U1;gate_driver U1;isolation U1;decoupling U1;decoupling U1;"},
    {"shunt with four pins on four nets",
     "R1|R_Shunt_Vishay_WSK2512_6332Metric_T2.66mm|1m\n.1|1|passive|+24V\n"
     ".2|2|passive|SP\n.3|3|passive|SN\n.4|4|passive|VOUT\nU1|SOT-23-5|INA0024\n"
     ".1|OUT|output|IOUT\n.2|GND|power_in|GND\n.3|IN+|input|SP\n.4|IN-|input|SN\n"
     ".5|VS|power_in|+3V3\nC3|C_0603|100n\n.1||passive|+3V3\n.2||passive|GND\n"
     "C4|C_0603|100n\n.1||passive|VOUT\n.2||passive|GND\n"
     "C1|C_1210|10u\n.1||passive|+24V\n.2||passive|GND\n",
     "sense_resistor R1;decoupling U1;"},
    {"shunt with four pins on two nets",
     "R1|R_Shunt_Vishay_WSK2512_6332Metric_T2.66mm|1m\n"
     ".1|1|passive|+24V|-3000|0|3000|2000\n.2|2|passive|+24V|-3000|1500|600|300\n"
     ".3|3|passive|VOUT|3000|1500|600|300\n.4|4|passive|VOUT|3000|0|3000|2000\n"
     "U1|SOT-23-5|INA0024\n.1|OUT|output|IOUT\n.2|GND|power_in|GND\n.3|IN+|input|+24V\n"
     ".4|IN-|input|VOUT\n.5|VS|power_in|+3V3\nC3|C_0603|100n\n.1||passive|+3V3\n"
     ".2||passive|GND\n",
     "sense_resistor R1;decoupling U1;"},
    {"shunt with one pin for a sense line",
     "R1|R_Shunt_4T|1m|s1|0|0|0\n.1||passive|LOAD\n.2||passive|SP\n.3||passive|GND\n"
     ".4||passive|GND\nU1|SOT-23-5|INA0018|s1|9000|0|0\n.1|OUT|output|IOUT\n"
     ".2|GND|power_in|GND\n.3|IN+|input|SP\n.4|IN-|input|GND\n.5|VS|power_in|+3V3\n"
     "Q1|TO-252|N|s1|0|9000|0\n.1|G|input|G\n.2|D|passive|D\n.3|S|passive|LOAD\n",
     "sense_resistor R1;?decoupling U1;"},
    {"charger with four transistors",
     "U1|WQFN-32-1EP|BQ0025\n.1|VBUS|power_in|VBUS\n.2|ACN|input|ACN\n.3|ACP|input|ACP\n"
     ".7|VDDA|power_in|VDDA\n.18|SRN|input|SRN\n.19|SRP|input|SRP\n.21|~{BATDRV}|output|BD\n"
     ".22|VSYS|power_in|VSYS\n.23|SW2|power_in|SW2\n.24|HIDRV2|output|HD2\n"
     ".25|BTST2|passive|BT2\n.26|LODRV2|output|LD2\n.27|PGND|power_in|GND\n"
     ".28|REGN|power_out|REGN\n.29|LODRV1|output|LD1\n.30|BTST1|passive|BT1\n"
     ".31|HIDRV1|output|HD1\n.32|SW1|power_in|SW1\n"
     "R1|R_2512|10m\n.1||passive|VBUS\n.2||passive|VBUS_A\n"
     "R3|R_0402|10\n.1||passive|VBUS\n.2||passive|ACP\n"
     "R4|R_0402|10\n.1||passive|VBUS_A\n.2||passive|ACN\n"
     "Q1|PowerPAK|N\n.1|S|passive|SW1\n.4|G|input|HD1\n.5|D|passive|VBUS_A\n"
     "Q2|PowerPAK|N\n.1|S|passive|GND\n.4|G|input|LD1\n.5|D|passive|SW1\n"
     "Q3|PowerPAK|N\n.1|S|passive|SW2\n.4|G|input|HD2\n.5|D|passive|VSYS\n"
     "Q4|PowerPAK|N\n.1|S|passive|GND\n.4|G|input|LD2\n.5|D|passive|SW2\n"
     "L1|L_10|2u2\n.1||passive|SW1\n.2||passive|SW2\n"
     "Q5|PowerPAK|P\n.1|S|passive|VSYS\n.4|G|input|BD\n.5|D|passive|SRPN\n"
     "R2|R_2512|10m\n.1||passive|SRPN\n.2||passive|VBAT\n"
     "R5|R_0402|10\n.1||passive|SRPN\n.2||passive|SRP\n"
     "R6|R_0402|10\n.1||passive|VBAT\n.2||passive|SRN\n"
     "C1|C_1210|10u\n.1||passive|VBUS_A\n.2||passive|GND\n"
     "C2|C_1210|10u\n.1||passive|VSYS\n.2||passive|GND\n"
     "C3|C_1210|10u\n.1||passive|VBAT\n.2||passive|GND\n"
     "C4|C_1210|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C5|C_0603|2u2\n.1||passive|REGN\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|VBUS\n.2||passive|SW2\n"
     "C92|C|100n\n.1||passive|VBUS\n.2||passive|SW1\n",
     "converter U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;sense_resistor R1;sense_resistor R2;decoupling U1;?decoupling U1;decoupling U1;"},
    {"two isolators with one connector for both isolated sides",
     "U1|SOIC-16W|ISO7741\n.1|VCC1|power_in|+3V3|0|0\n.2|GND1|power_in|GND|0|1270\n"
     ".3|INA|input|TX|0|2540\n.8|GND1|power_in|GND|0|8890\n"
     ".9|GND2|power_in|GNDA|9300|8890\n.14|OUTA|output|TX_I|9300|2540\n"
     ".15|GND2|power_in|GNDA|9300|1270\n.16|VCC2|power_in|+5VA|9300|0\n"
     "U2|SOIC-16W|ISO7741\n.1|VCC1|power_in|+3V3|0|0\n.2|GND1|power_in|GND|0|1270\n"
     ".3|INA|input|TX2|0|2540\n.8|GND1|power_in|GND|0|8890\n"
     ".9|GND2|power_in|GNDB|9300|8890\n.14|OUTA|output|TX2_I|9300|2540\n"
     ".15|GND2|power_in|GNDB|9300|1270\n.16|VCC2|power_in|+5VB|9300|0\nJ1|Conn|A\n"
     ".1|Pin_1|passive|TX_I\n.2|Pin_2|passive|GNDA\n.3|Pin_3|passive|TX2_I\n"
     ".4|Pin_4|passive|GNDB\nU3|QFN|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n"
     ".3|PA1|output|TX\n.4|PA2|output|TX2\nC1|C_1808|2n2\n.1||passive|GND\n"
     ".2||passive|GNDA\nC2|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\n",
     "isolation U1;isolation U2;decoupling U1;?decoupling U1;decoupling U2;?decoupling U2;"
     "decoupling U3;"},
    {"converter with a quiet supply pin before its input",
     "U1|QFN-16|TPS0064|s1|0|0|0\n.1|VINA|power_in|VINA\n.2|AGND|power_in|GND\n"
     ".3|FB|input|FB\n.6|SW|output|SW\n.10|VIN|power_in|+12V\n.15|PGND|power_in|GND\n"
     "L1|L_4x4|2u2\n.1||passive|SW\n.2||passive|+3V3\nC1|C_0805|10u\n.1||passive|+12V\n"
     ".2||passive|GND\nC2|C_0805|22u\n.1||passive|+3V3\n.2||passive|GND\nC3|C_0402|100n\n"
     ".1||passive|VINA\n.2||passive|GND\nR1|R_0402|100k\n.1||passive|+3V3\n"
     ".2||passive|FB\nR2|R_0402|22k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;decoupling U1;"},
    {"pair with the other polarity at the pins of one end",
     "U1|QFN|SOC|s1|0|0|0\n.1|PCIE_RX_P|input|/PCIE_RX_P\n.2|PCIE_RX_N|input|/PCIE_RX_N\n"
     ".3|GND|power_in|GND\nJ1|M2_Socket|M2\n.41|PETn0|output|/PCIE_RX_P\n"
     ".43|PETp0|output|/PCIE_RX_N\n.44|GND|passive|GND\n",
     "pair /PCIE_RX_P;"},
    {"dual motor driver with a shunt for each bridge",
     "U1|HTSSOP-16-1EP|DRV0033\n.1|~{SLEEP}|input|+3V3\n.2|AOUT1|output|A1\n"
     ".3|AISEN|power_in|Net-(U1-AISEN)\n.4|AOUT2|output|A2\n.5|BOUT2|output|B2\n"
     ".6|BISEN|power_in|Net-(U1-BISEN)\n.7|BOUT1|output|B1\n.12|VM|power_in|VMOT\n"
     ".13|GND|power_in|GND\n.14|VINT|power_out|VINT\nR3|R_1206|0.2\n"
     ".1||passive|Net-(U1-AISEN)\n.2||passive|GND\nR4|R_1206|0.2\n"
     ".1||passive|Net-(U1-BISEN)\n.2||passive|GND\nC1|C_0805|10u\n.1||passive|VMOT\n"
     ".2||passive|GND\n",
     "sense_resistor R3;sense_resistor R4;decoupling U1;"},
    {"motor driver with low-side pins for two shunts",
     "U1|HTSSOP-16-1EP|DRV0054\n.1|IN1|input|M1\n.2|IN2|input|M2\n"
     ".8|LSS_12|passive|Net-(U1-LSS_12)\n.10|OUT1|output|MA\n.11|OUT2|output|MB\n"
     ".12|VBB|power_in|+24V\n.14|LSS_34|passive|Net-(U1-LSS_34)\n.15|OUT3|output|MC\n"
     ".16|OUT4|output|MD\n.17|GND|power_in|GND\nR1|R_2512|0.2\n"
     ".1||passive|Net-(U1-LSS_12)\n.2||passive|GND\nR2|R_2512|0.2\n"
     ".1||passive|Net-(U1-LSS_34)\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;?decoupling U1;"},
    {"buck controller with a shunt at the low transistor",
     "U1|HTSSOP-20-1EP|LM0016\n.1|VIN|power_in|+48V\n.2|UVLO|input|UVLO\n"
     ".3|RT/SYNC|input|RT\n.4|EN|input|EN\n.5|RAMP|passive|RAMP\n.6|AGND|power_in|GND\n"
     ".7|SS|passive|SS\n.8|FB|input|FB\n.9|COMP|output|COMP\n.10|VOUT|input|+5V\n"
     ".11|DEMB|input|GND\n.12|CS|input|CS\n.13|CSG|input|GND\n.14|PGND|power_in|GND\n"
     ".15|LO|output|LO\n.16|VCC|power_out|VCC\n.17|VCCX|power_in|+5V\n.18|HB|power_in|HB\n"
     ".19|HO|output|HO\n.20|SW|power_in|SW\nQ1|SO-8|NMOS\n.1|S|passive|SW\n.4|G|input|HO\n"
     ".5|D|passive|+48V\nQ2|SO-8|NMOS\n.1|S|passive|CS\n.4|G|input|LO\n.5|D|passive|SW\n"
     "R9|R_2512|10m\n.1||passive|CS\n.2||passive|GND\nL1|L_10x10|6u\n.1||passive|SW\n"
     ".2||passive|+5V\nC1|C_1210|2.2u\n.1||passive|+48V\n.2||passive|GND\nC2|C_1210|100u\n"
     ".1||passive|+5V\n.2||passive|GND\nC3|C_0603|1u\n.1||passive|VCC\n.2||passive|GND\n"
     "C4|C_0603|1u\n.1||passive|HB\n.2||passive|SW\nR1|R_0402|3.74k\n.1||passive|+5V\n"
     ".2||passive|FB\nR2|R_0402|1.21k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;gate_driver U1;gate_driver U1;sense_resistor R9;decoupling U1;"
     "decoupling U1;decoupling U1;"},
    {"buck-boost controller with four transistors and one shunt",
     "U1|SSOP-24|LTC0080\n.1|SW1|input|SW1\n.2|SW2|input|SW2\n.3|TG1|output|TG1\n"
     ".4|TG2|output|TG2\n.5|BG1|output|BG1\n.6|BG2|output|BG2\n.7|VIN|power_in|+24V\n"
     ".8|INTVCC|power_out|INTVCC\n.9|VOSENSE|input|FB\n.10|PGND|power_in|GND\n"
     ".11|SGND|power_in|GND\n.12|SENSE+|input|CSP\n.13|SENSE-|input|CSN\n"
     ".91|BST1|passive|BOOT_X1\n.92|BST2|passive|BOOT_X2\n"
     "Q1|PowerPAK_SO-8_EP|FETA\n.1|S|passive|SW1|-1000|2000|600|600\n"
     ".2|S|passive|SW1|0|2000|600|600\n.4|G|input|TG1|1000|2000|600|600\n"
     ".5|D|passive|+24V|0|-1000|4000|3500\n"
     "Q2|PowerPAK_SO-8_EP|FETB\n.1|S|passive|CSP|-1000|2000|600|600\n"
     ".2|S|passive|CSP|0|2000|600|600\n.4|G|input|BG1|1000|2000|600|600\n"
     ".5|D|passive|SW1|0|-1000|4000|3500\n"
     "Q3|PowerPAK_SO-8_EP|FETC\n.1|S|passive|CSP|-1000|2000|600|600\n"
     ".2|S|passive|CSP|0|2000|600|600\n.4|G|input|BG2|1000|2000|600|600\n"
     ".5|D|passive|SW2|0|-1000|4000|3500\n"
     "Q4|PowerPAK_SO-8_EP|FETD\n.1|S|passive|SW2|-1000|2000|600|600\n"
     ".2|S|passive|SW2|0|2000|600|600\n.4|G|input|TG2|1000|2000|600|600\n"
     ".5|D|passive|+12V|0|-1000|4000|3500\n"
     "R9|R_2512|10m\n.1||passive|CSP\n.2||passive|GND\n"
     "R8|R_0402|100\n.1||passive|CSN\n.2||passive|GND\n"
     "L1|L_10x10|4.7u\n.1||passive|SW1\n.2||passive|SW2\n"
     "C1|C_1210|22u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C_1210|22u\n.1||passive|+12V\n.2||passive|GND\n"
     "C3|C_0603|4.7u\n.1||passive|INTVCC\n.2||passive|GND\n"
     "R1|R_0402|105k\n.1||passive|+12V\n.2||passive|FB\n"
     "R2|R_0402|7.5k\n.1||passive|FB\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|SW1\n"
     "C92|C|100n\n.1||passive|BOOT_X2\n.2||passive|SW2\n",
     "converter U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;sense_resistor R9;thermal_pad Q1;thermal_pad Q2;thermal_pad Q3;thermal_pad Q4;decoupling U1;"},
    {"step-up controller without a pin on the switch net",
     "U1|MSOP-8|LM0078\n.1|ISEN|input|ISEN\n.2|COMP|passive|COMP\n.3|FB|input|FB\n"
     ".4|AGND|power_in|GND\n.5|PGND|power_in|GND\n.6|DR|output|GATE\n.7|FA/SD|input|FA\n"
     ".8|VIN|power_in|+5V\nQ1|SOIC-8|NMOS\n.1|S|passive|ISEN\n.4|G|input|GATE\n"
     ".5|D|passive|SW\nR3|R_2512|20m\n.1||passive|ISEN\n.2||passive|GND\nL1|L_10x10|10u\n"
     ".1||passive|+5V\n.2||passive|SW\nD1|D_SMB|SCHOTTKY\n.1|K|passive|+12V\n"
     ".2|A|passive|SW\nC1|C_1206|100u\n.1||passive|+5V\n.2||passive|GND\nC2|C_1206|100u\n"
     ".1||passive|+12V\n.2||passive|GND\nR1|R_0402|60k\n.1||passive|+12V\n.2||passive|FB\n"
     "R2|R_0402|7k\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;gate_driver U1;sense_resistor R3;decoupling U1;"},
    {"step-up controller with an output pin OUTPUT",
     "U1|SOIC-8|PWM0043\n.1|COMP|passive|COMP\n.2|VFB|input|FB\n.3|ISENSE|input|CS\n"
     ".4|RT/CT|passive|RTCT\n.5|GND|power_in|GND\n.6|OUTPUT|output|DRV\n"
     ".7|VCC|power_in|+12V\n.8|VREF|power_out|VREF\nR5|R_0603|10\n.1||passive|DRV\n"
     ".2||passive|G1\nQ1|SO-8|NMOS\n.1|S|passive|SRC\n.4|G|input|G1\n.5|D|passive|SW\n"
     "R3|R_2512|50m\n.1||passive|SRC\n.2||passive|GND\nR6|R_0402|1k\n.1||passive|SRC\n"
     ".2||passive|CS\nL1|L_10x10|47u\n.1||passive|+12V\n.2||passive|SW\n"
     "D1|D_SMB|SCHOTTKY\n.1|K|passive|+48V\n.2|A|passive|SW\nC1|C_1210|22u\n"
     ".1||passive|+12V\n.2||passive|GND\nC2|C_1210|10u\n.1||passive|+48V\n"
     ".2||passive|GND\nR1|R_0402|180k\n.1||passive|+48V\n.2||passive|FB\nR2|R_0402|10k\n"
     ".1||passive|FB\n.2||passive|GND\n",
     "converter L1;gate_driver U1;sense_resistor R3;decoupling U1;"},
    {"two converters beside a supply for the logic",
     "U1|VQFN-48-1EP|TPS0017\n.10|SYS|power_out|SYS\n.4|BAT|power_in|VBATT\n"
     ".18|VIO|power_in|+3V3\n.21|VIN_DCDC1|power_in|SYS\n.20|L1|power_out|L1\n"
     ".19|VDCDC1|input|+1V5\n.22|VIN_DCDC2|power_in|SYS\n.23|L2|power_out|L2\n"
     ".24|VDCDC2|input|+1V1\n.41|AGND|power_in|GND\n.30|PGND|power_in|GND\n"
     "L1|L_2520|2.2u\n.1||passive|L1\n.2||passive|+1V5\nL2|L_2520|2.2u\n.1||passive|L2\n"
     ".2||passive|+1V1\nC1|C_0805|10u\n.1||passive|SYS\n.2||passive|GND\nC2|C_0805|10u\n"
     ".1||passive|+1V5\n.2||passive|GND\nC3|C_0805|10u\n.1||passive|+1V1\n"
     ".2||passive|GND\nC4|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\nC5|C_0805|10u\n"
     ".1||passive|VBATT\n.2||passive|GND\n",
     "?converter U1;?converter U1;decoupling U1;decoupling U1;decoupling U1;"},
    {"converter with a known supply only for the logic",
     "U1|VQFN-48-1EP|PMU0017\n.10|MAIN|passive|SYS\n.4|CELL|passive|VBATT\n"
     ".18|VIO|power_in|+3V3\n.21|SUPA|passive|SYS\n.20|L1|power_out|L1\n"
     ".19|VDCDC1|input|+1V5\n.22|SUPB|passive|SYS\n.23|L2|power_out|L2\n"
     ".24|VDCDC2|input|+1V1\n.41|AGND|power_in|GND\n.30|PGND|power_in|GND\n"
     "L1|L_2520|2.2u\n.1||passive|L1\n.2||passive|+1V5\nL2|L_2520|2.2u\n.1||passive|L2\n"
     ".2||passive|+1V1\nC1|C_0805|10u\n.1||passive|SYS\n.2||passive|GND\nC2|C_0805|10u\n"
     ".1||passive|+1V5\n.2||passive|GND\nC3|C_0805|10u\n.1||passive|+1V1\n"
     ".2||passive|GND\nC4|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\nC5|C_0805|10u\n"
     ".1||passive|VBATT\n.2||passive|GND\n",
     "?converter U1;?converter U1;decoupling U1;"},
    {"converter in a radio with its own supply pin",
     "U1|QFN-32-1EP|MCU\n.13|VDD|power_in|+3V3|-1750|2400|250|800\n"
     ".15|VDDRF|power_in|+3V3|1250|2400|250|800\n"
     ".24|VDDSD|power_in|+3V3|2400|-1750|800|250\n"
     ".25|VLXSD|power_in|VLX|1750|-2400|250|800\n"
     ".26|VSSSD|power_in|GND|1250|-2400|250|800\n.27|VFBSD|input|+1V4|750|-2400|250|800\n"
     ".28|VDDA_VCAP|power_in|VCAP|250|-2400|250|800\n"
     ".32|VDD|power_in|+3V3|-1750|-2400|250|800\n.33|VSS|power_in|GND|0|0|3400|3400\n"
     "L1|L_0805|10u\n.1||passive|VLX\n.2||passive|+1V4\nC1|C_0402|4.7u\n.1||passive|+1V4\n"
     ".2||passive|GND\nC2|C_0402|4.7u\n.1||passive|+3V3\n.2||passive|GND\nC3|C_0402|100n\n"
     ".1||passive|VCAP\n.2||passive|GND\n",
     "converter U1;thermal_pad U1;decoupling U1;decoupling U1;"},
    {"isolated supply with four pins in one line",
     "PS1|Converter_DCDC_SIP4|DC0505\n.1|-VIN|power_in|GND|0|0|1500|1500\n"
     ".2|+VIN|power_in|+5V|0|2540|1500|1500\n.3|-VOUT|power_out|GNDISO|0|5080|1500|1500\n"
     ".4|+VOUT|power_out|+5V_ISO|0|7620|1500|1500\nU1|SOIC-8_3.9x4.9mm|ADuM1201\n"
     ".1|VDD1|power_in|+3V3|-2475|-1905|1500|600\n.2|VOA|output|RX|-2475|-635|1500|600\n"
     ".3|VIB|input|TX|-2475|635|1500|600\n.4|GND1|power_in|GND|-2475|1905|1500|600\n"
     ".5|GND2|power_in|GNDISO|2475|1905|1500|600\n.6|VOB|output|TXI|2475|635|1500|600\n"
     ".7|VIA|input|RXI|2475|-635|1500|600\n.8|VDD2|power_in|+5V_ISO|2475|-1905|1500|600\n"
     "U2|LQFP-48|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA9|bidirectional|TX\n"
     ".4|PA10|bidirectional|RX\nU3|SOT-223|LDO\n.1|GND|power_in|GND\n"
     ".2|VO|power_out|+3V3\n.3|VI|power_in|+5V\nU4|SOIC-8|XCVR\n.1|RO|output|RXI\n"
     ".2|RE|input|DE\n.3|DE|input|DE\n.4|DI|input|TXI\n.5|GND|power_in|GNDISO\n"
     ".6|A|bidirectional|A\n.7|B|bidirectional|B\n.8|VCC|power_in|+5V_ISO\n"
     "J1|Conn_3|Conn\n.1|Pin_1|passive|A\n.2|Pin_2|passive|B\n.3|Pin_3|passive|GNDISO\n"
     "C1|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\nC2|C_0402|100n\n"
     ".1||passive|+5V_ISO\n.2||passive|GNDISO\nC3|C_0402|10u\n.1||passive|+5V\n"
     ".2||passive|GND\n",
     "isolation PS1;isolation U1;decoupling U1;decoupling U1;decoupling U2;decoupling U3;"
     "decoupling U4;"},
    {"isolated supply with its input at one end of the two rows",
     "U9|DIP-14|DC-DC 5V\n.1|VIN-|power_in|GND|0|0|1500|1500\n"
     ".7|NC|no_connect||0|15240|1500|1500\n.8|0V|power_out|GNDISO|7620|15240|1500|1500\n"
     ".9|VOUT+|power_out|+5V_ISO|7620|12700|1500|1500\n"
     ".11|VOUT-|power_out|VISO_N|7620|7620|1500|1500\n"
     ".14|VIN+|power_in|+5V|7620|0|1500|1500\nU1|SOIC-8_3.9x4.9mm|ADuM1201\n"
     ".1|VDD1|power_in|+3V3|-2475|-1905|1500|600\n.2|VOA|output|RX|-2475|-635|1500|600\n"
     ".3|VIB|input|TX|-2475|635|1500|600\n.4|GND1|power_in|GND|-2475|1905|1500|600\n"
     ".5|GND2|power_in|GNDISO|2475|1905|1500|600\n.6|VOB|output|TXI|2475|635|1500|600\n"
     ".7|VIA|input|RXI|2475|-635|1500|600\n.8|VDD2|power_in|+5V_ISO|2475|-1905|1500|600\n"
     "U2|LQFP-48|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA9|bidirectional|TX\n"
     ".4|PA10|bidirectional|RX\nU3|SOT-223|LDO\n.1|GND|power_in|GND\n"
     ".2|VO|power_out|+3V3\n.3|VI|power_in|+5V\nU4|SOIC-8|XCVR\n.1|RO|output|RXI\n"
     ".2|RE|input|DE\n.3|DE|input|DE\n.4|DI|input|TXI\n.5|GND|power_in|GNDISO\n"
     ".6|A|bidirectional|A\n.7|B|bidirectional|B\n.8|VCC|power_in|+5V_ISO\n"
     "J1|Conn_3|Conn\n.1|Pin_1|passive|A\n.2|Pin_2|passive|B\n.3|Pin_3|passive|GNDISO\n"
     "C1|C_0402|100n\n.1||passive|+3V3\n.2||passive|GND\nC2|C_0402|100n\n"
     ".1||passive|+5V_ISO\n.2||passive|GNDISO\nC3|C_0402|10u\n.1||passive|+5V\n"
     ".2||passive|GND\n",
     "isolation U1;isolation U9;decoupling U1;decoupling U1;decoupling U2;decoupling U3;"
     "decoupling U4;decoupling U9;"},
    {"memory lane with another text before the pin names",
     "U1|BGA|SOC\n.A1|DRAM_D00|bidirectional|DDR3_DQ0\n"
     ".A2|DRAM_D01|bidirectional|DDR3_DQ1\n.A3|DRAM_D02|bidirectional|DDR3_DQ2\n"
     ".A4|DRAM_D03|bidirectional|DDR3_DQ3\n.A5|DRAM_D04|bidirectional|DDR3_DQ4\n"
     ".A6|DRAM_D05|bidirectional|DDR3_DQ5\n.A7|DRAM_D06|bidirectional|DDR3_DQ6\n"
     ".A8|DRAM_D07|bidirectional|DDR3_DQ7\n.B1|DRAM_SDQS0|bidirectional|DDR3_DQS0_P\n"
     ".B2|DRAM_SDQS0_B|bidirectional|DDR3_DQS0_N\n.B3|DRAM_DQM0|output|DDR3_DM0\n"
     ".B4|GND|power_in|GND\n.B5|X1|passive|X1\n.B6|X2|passive|X2\n.B7|X3|passive|X3\n"
     "U2|FBGA-96|DDR3\n.E3|DQL0|bidirectional|DDR3_DQ0\n.F7|DQL1|bidirectional|DDR3_DQ1\n"
     ".F2|DQL2|bidirectional|DDR3_DQ2\n.F8|DQL3|bidirectional|DDR3_DQ3\n"
     ".H3|DQL4|bidirectional|DDR3_DQ4\n.H8|DQL5|bidirectional|DDR3_DQ5\n"
     ".G2|DQL6|bidirectional|DDR3_DQ6\n.H7|DQL7|bidirectional|DDR3_DQ7\n"
     ".F3|DQSL|bidirectional|DDR3_DQS0_P\n.G3|~{DQSL}|bidirectional|DDR3_DQS0_N\n"
     ".E7|DML|input|DDR3_DM0\n.A9|VSS|power_in|GND\n",
     "memory_lane U1;pair DDR3_DQS0_P;"},
    {"memory lane without a mask",
     "U1|BGA|SOC\n.A1|DRAM_D00|bidirectional|DDR3_DQ0\n"
     ".A2|DRAM_D01|bidirectional|DDR3_DQ1\n.A3|DRAM_D02|bidirectional|DDR3_DQ2\n"
     ".A4|DRAM_D03|bidirectional|DDR3_DQ3\n.A5|DRAM_D04|bidirectional|DDR3_DQ4\n"
     ".A6|DRAM_D05|bidirectional|DDR3_DQ5\n.A7|DRAM_D06|bidirectional|DDR3_DQ6\n"
     ".A8|DRAM_D07|bidirectional|DDR3_DQ7\n.B1|DRAM_SDQS0|bidirectional|DDR3_DQS0_P\n"
     ".B2|DRAM_SDQS0_B|bidirectional|DDR3_DQS0_N\n.B3|NC|no_connect|\n"
     ".B4|GND|power_in|GND\n.B5|X1|passive|X1\n.B6|X2|passive|X2\n.B7|X3|passive|X3\n"
     "U2|FBGA-96|DDR3\n.E3|DQL0|bidirectional|DDR3_DQ0\n.F7|DQL1|bidirectional|DDR3_DQ1\n"
     ".F2|DQL2|bidirectional|DDR3_DQ2\n.F8|DQL3|bidirectional|DDR3_DQ3\n"
     ".H3|DQL4|bidirectional|DDR3_DQ4\n.H8|DQL5|bidirectional|DDR3_DQ5\n"
     ".G2|DQL6|bidirectional|DDR3_DQ6\n.H7|DQL7|bidirectional|DDR3_DQ7\n"
     ".F3|DQSL|bidirectional|DDR3_DQS0_P\n.G3|~{DQSL}|bidirectional|DDR3_DQS0_N\n"
     ".A9|VSS|power_in|GND\n",
     "memory_lane U1;pair DDR3_DQS0_P;"},
    {"three-phase driver with a sense pin at ground",
     "U1|QFN-40|DRV0062\n.1|ISEN_U|input|SU\n.2|ISEN_V|input|SV\n.3|ISEN_W|input|GND\n"
     ".4|VM|power_in|+24V\n.5|GND|power_in|GND\nR1|R_2512|20m\n.1||passive|SU\n"
     ".2||passive|GND\nR2|R_2512|20m\n.1||passive|SV\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;?decoupling U1;"},
    {"two shunts at pins with different names",
     "U1|QFN-24|MON0063\n.1|ISENSE|input|S1\n.2|SEN|input|S2\n.4|VM|power_in|+24V\n"
     ".5|GND|power_in|GND\nR1|R_2512|20m\n.1||passive|S1\n.2||passive|GND\nR2|R_2512|20m\n"
     ".1||passive|S2\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;?decoupling U1;"},
    {"buck controller with a shunt and a diode at the low transistor",
     "U1|HTSSOP-20-1EP|LM0016\n.1|VIN|power_in|+48V\n.2|UVLO|input|UVLO\n"
     ".3|RT/SYNC|input|RT\n.4|EN|input|EN\n.5|RAMP|passive|RAMP\n.6|AGND|power_in|GND\n"
     ".7|SS|passive|SS\n.8|FB|input|FB\n.9|COMP|output|COMP\n.10|VOUT|input|+5V\n"
     ".11|DEMB|input|GND\n.12|CS|input|CS\n.13|CSG|input|GND\n.14|PGND|power_in|GND\n"
     ".15|LO|output|LO\n.16|VCC|power_out|VCC\n.17|VCCX|power_in|+5V\n.18|HB|power_in|HB\n"
     ".19|HO|output|HO\n.20|SW|power_in|SW\nQ1|SO-8|NMOS\n.1|S|passive|SW\n.4|G|input|HO\n"
     ".5|D|passive|+48V\nQ2|SO-8|NMOS\n.1|S|passive|CS\n.4|G|input|LO\n.5|D|passive|SW\n"
     "R9|R_2512|10m\n.1||passive|CS\n.2||passive|GND\nL1|L_10x10|6u\n.1||passive|SW\n"
     ".2||passive|+5V\nC1|C_1210|2.2u\n.1||passive|+48V\n.2||passive|GND\nC2|C_1210|100u\n"
     ".1||passive|+5V\n.2||passive|GND\nC3|C_0603|1u\n.1||passive|VCC\n.2||passive|GND\n"
     "C4|C_0603|1u\n.1||passive|HB\n.2||passive|SW\nR1|R_0402|3.74k\n.1||passive|+5V\n"
     ".2||passive|FB\nR2|R_0402|1.21k\n.1||passive|FB\n.2||passive|GND\n"
     "D1|D_SMB|SCHOTTKY\n.1|K|passive|SW\n.2|A|passive|GND\n",
     "converter U1;gate_driver U1;gate_driver U1;sense_resistor R9;decoupling U1;"
     "decoupling U1;decoupling U1;"},
    {"buck controller with a part without a value at the low transistor",
     "U1|HTSSOP-20-1EP|LM0016\n.1|VIN|power_in|+48V\n.2|UVLO|input|UVLO\n"
     ".3|RT/SYNC|input|RT\n.4|EN|input|EN\n.5|RAMP|passive|RAMP\n.6|AGND|power_in|GND\n"
     ".7|SS|passive|SS\n.8|FB|input|FB\n.9|COMP|output|COMP\n.10|VOUT|input|+5V\n"
     ".11|DEMB|input|GND\n.12|CS|input|CS\n.13|CSG|input|GND\n.14|PGND|power_in|GND\n"
     ".15|LO|output|LO\n.16|VCC|power_out|VCC\n.17|VCCX|power_in|+5V\n.18|HB|power_in|HB\n"
     ".19|HO|output|HO\n.20|SW|power_in|SW\nQ1|SO-8|NMOS\n.1|S|passive|SW\n.4|G|input|HO\n"
     ".5|D|passive|+48V\nQ2|SO-8|NMOS\n.1|S|passive|CS\n.4|G|input|LO\n.5|D|passive|SW\n"
     "R9|R_2512|R\n.1||passive|CS\n.2||passive|GND\nL1|L_10x10|6u\n.1||passive|SW\n"
     ".2||passive|+5V\nC1|C_1210|2.2u\n.1||passive|+48V\n.2||passive|GND\nC2|C_1210|100u\n"
     ".1||passive|+5V\n.2||passive|GND\nC3|C_0603|1u\n.1||passive|VCC\n.2||passive|GND\n"
     "C4|C_0603|1u\n.1||passive|HB\n.2||passive|SW\nR1|R_0402|3.74k\n.1||passive|+5V\n"
     ".2||passive|FB\nR2|R_0402|1.21k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;?gate_driver U1;?gate_driver U1;decoupling U1;decoupling U1;decoupling U1;"},
    {"step-up controller for the voltage only",
     "U1|SOIC-16|PWM0025\n.1|INV|input|FB\n.2|NI|input|REF5\n.5|CT|passive|CT\n"
     ".6|RT|passive|RT\n.9|COMP|passive|COMP\n.11|OUTA|output|DRV\n.12|GND|power_in|GND\n"
     ".15|VIN|power_in|+12V\n.16|VREF|power_out|REF5\nQ1|SO-8|NMOS\n.1|S|passive|GND\n"
     ".4|G|input|DRV\n.5|D|passive|SW\nL1|L_10x10|47u\n.1||passive|+12V\n.2||passive|SW\n"
     "D1|D_SMB|SCHOTTKY\n.1|K|passive|+48V\n.2|A|passive|SW\nC1|C_1210|22u\n"
     ".1||passive|+12V\n.2||passive|GND\nC2|C_1210|10u\n.1||passive|+48V\n"
     ".2||passive|GND\nR1|R_0402|180k\n.1||passive|+48V\n.2||passive|FB\nR2|R_0402|10k\n"
     ".1||passive|FB\n.2||passive|GND\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"tab of the low transistor on a switch net with a voltage in its name",
     "U1|QFN|PWM0057\n.1|KFF|passive|KFF\n.2|RT|passive|RT\n.3|BP5|power_out|BP5\n"
     ".4|SYNC|input|GND\n.5|SGND|power_in|GND\n.6|SS|passive|SS\n.7|VFB|input|FB\n"
     ".8|COMP|passive|COMP\n.9|PGND|power_in|GND\n.10|LDRV|output|LG\n"
     ".11|BP10|power_out|BP10\n.12|SW|passive|SW_3V3\n.13|HDRV|output|HG\n"
     ".14|BOOST|passive|BST\n.15|VIN|power_in|VIN\n.16|ILIM|input|ILIM\n"
     "Q1|SO8|N\n.4|G|input|HG\n.5|D|passive|VIN\n.1|S|passive|SW_3V3\n"
     "Q2|TDSON-8-1EP|N|s1|0|0|0\n.1|S|passive|GND|-1900|-2700|600|600\n"
     ".2|S|passive|GND|-630|-2700|600|600\n.3|S|passive|GND|630|-2700|600|600\n"
     ".4|G|input|LG|1900|-2700|600|600\n.5|D|passive|SW_3V3|0|600|4400|4200\n"
     "L1|L|1u\n.1||passive|SW_3V3\n.2||passive|+3V3\n"
     "C1|C|1u\n.1||passive|VIN\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|BP5\n.2||passive|GND\n"
     "R3|R|100k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R4|R|10k\n.1||passive|FB\n.2||passive|GND\n"
     "C7|C|1n\n.1||passive|SW_3V3\n.2||passive|SNB\n"
     "R7|R|2.2\n.1||passive|SNB\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BST\n.2||passive|SW_3V3\n",
     "converter U1;gate_driver U1;gate_driver U1;thermal_pad Q2;decoupling U1;"},
    {"gate driver with a logic ground and a power return",
     "U1|SOIC-16|DRV0110\n.1|LO|output|LO1\n.2|COM|power_in|GND\n.3|VCC|power_in|+12V\n"
     ".5|VS|passive|SW\n.6|VB|passive|VB\n.7|HO|output|HO1\n.9|VDD|power_in|+5V\n"
     ".10|HIN|input|HIN\n.11|SD|input|GND\n.12|LIN|input|LIN\n.13|VSS|power_in|GND\n"
     "R1|R_0603|10\n.1||passive|HO1\n.2||passive|GH\n"
     "R2|R_0603|10\n.1||passive|LO1\n.2||passive|GL\n"
     "Q1|TO-247|NMOS\n.1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\n"
     "Q2|TO-247|NMOS\n.1|G|input|GL\n.2|D|passive|SW\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n.2|P|passive|GND\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;?decoupling U1;"},
    {"gate driver with a power return and a shunt",
     "U1|SOIC-16|DRV0110\n.1|LO|output|LO1\n.2|VSS|power_in|GND\n.3|VCC|power_in|+12V\n"
     ".5|VS|passive|SW\n.6|VB|passive|VB\n.7|HO|output|HO1\n.9|VDD|power_in|+5V\n"
     ".10|HIN|input|HIN\n.11|SD|input|GND\n.12|LIN|input|LIN\n.13|COM|power_in|GND\n"
     "R1|R_0603|10\n.1||passive|HO1\n.2||passive|GH\n"
     "R2|R_0603|10\n.1||passive|LO1\n.2||passive|GL\n"
     "Q1|TO-247|NMOS\n.1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\n"
     "Q2|TO-247|NMOS\n.1|G|input|GL\n.2|D|passive|SW\n.3|S|passive|CSN1\n"
     "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n.2|P|passive|GND\n"
     "R9|R_2512|0.001\n.1||passive|CSN1\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;?sense_resistor R9;decoupling U1;?decoupling U1;"},
    {"gate driver with an unused input and an unused return at ground",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+12V\n.2|HIN|input|GND\n.3|LIN|input|LIN\n"
     ".4|COM|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|GND\n.7|HO|output|HO\n"
     ".8|VB|passive|+12V\n"
     "Q1|TO|N\n.1|G|input|LG\n.2|D|passive|DR\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|LIN\n"
     "J7|Conn|LOAD\n.1||passive|DR\n",
     "gate_driver U1;decoupling U1;"},
    {"high-side output that drives a transistor at ground",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+12V\n.2|HIN|input|GND\n.3|LIN|input|LIN\n"
     ".4|COM|power_in|GND\n.5|LO|output|N5\n.6|VS|passive|GND\n.7|HO|output|LG\n"
     ".8|VB|passive|+12V\n"
     "Q1|TO|N\n.1|G|input|LG\n.2|D|passive|DR\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|LIN\n"
     "J7|Conn|LOAD\n.1||passive|DR\n",
     "gate_driver U1;decoupling U1;"},
    {"gate driver with one ground pin for each output",
     "U1|DFN-16|DRV0520\n.1|INA|input|PA\n.2|INB|input|PB\n.3|VCCI|power_in|+3V3\n"
     ".4|GND|power_in|GND\n.9|VSSB|power_in|GND\n.10|OUTB|output|G2\n.11|VDDB|power_in|+12V\n"
     ".14|VSSA|power_in|GND\n.15|OUTA|output|G1\n.16|VDDA|power_in|+12V\n"
     "Q1|TO|NMOS\n.1|G|input|G1\n.2|D|passive|DR1\n.3|S|passive|GND\n"
     "Q2|TO|NMOS\n.1|G|input|G2\n.2|D|passive|DR2\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+3V3\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PA\n.2||passive|PB\n"
     "J7|Conn|LOAD\n.1||passive|DR1\n.2||passive|DR2\n",
     "gate_driver U1;gate_driver U1;decoupling U1;decoupling U1;"},
    {"gate driver whose return pin has an unknown name",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+12V\n.2|HIN|input|GND\n.3|LIN|input|LIN\n"
     ".4|XRET|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|GND\n.7|HO|output|HO\n"
     ".8|VB|passive|+12V\nQ1|TO|N\n.1|G|input|LG\n.2|D|passive|DR\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "?gate_driver U1;decoupling U1;"},
    {"half bridge with insulated-gate bipolar transistors",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+15V\n.2|HIN|input|H\n.3|LIN|input|L\n"
     ".4|COM|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|U\n.7|HO|output|HG\n"
     ".8|VB|passive|VB\n"
     "Q1|TO-247|IGBT\n.1|G|input|HG\n.2|C|passive|HV\n.3|E|passive|U\n"
     "Q2|TO-247|IGBT\n.1|G|input|LG\n.2|C|passive|U\n.3|E|passive|GND\n"
     "C1|C|1u\n.1||passive|HV\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|CONN|M\n.1||passive|U\n"
     "J8|Conn|IN\n.1||passive|H\n.2||passive|L\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|U\n",
     "converter U;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"controller with a capacitor at the switch net",
     "U1|QFN|PWM0057\n.1|KFF|passive|KFF\n.2|RT|passive|RT\n.3|BP5|power_out|BP5\n"
     ".4|SYNC|input|GND\n.5|SGND|power_in|GND\n.6|SS|passive|SS\n.7|VFB|input|FB\n"
     ".8|COMP|passive|COMP\n.9|PGND|power_in|GND\n.10|LDRV|output|LG\n"
     ".11|BP10|power_out|BP10\n.12|SW|power_out|SW\n.13|HDRV|output|HG\n"
     ".14|BOOST|passive|BST\n.15|VIN|power_in|VIN\n.16|ILIM|input|ILIM\n"
     "Q1|SO8|N\n.4|G|input|HG\n.5|D|passive|VIN\n.1|S|passive|SW\n"
     "Q2|SO8|N\n.4|G|input|LG\n.5|D|passive|SW\n.1|S|passive|GND\n"
     "L1|L|1u\n.1||passive|SW\n.2||passive|+3V3\n"
     "C1|C|1u\n.1||passive|VIN\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|BP5\n.2||passive|GND\n"
     "R3|R|100k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R4|R|10k\n.1||passive|FB\n.2||passive|GND\n"
     "C7|C|1n\n.1||passive|SW\n.2||passive|GND\n"
     "R7|R|2.2\n.1||passive|SNBX\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BST\n.2||passive|SW\n",
     "converter U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"current sensor with an isolated current path",
     "U2|SOIC-8|SENSE0012\n.1|IP+|passive|IA|-2700|0\n.2|IP+|passive|IA|-2700|1270\n"
     ".3|IP-|passive|IB|-2700|2540\n.4|IP-|passive|IB|-2700|3810\n"
     ".5|GND|power_in|GND|2700|3810\n.6|FILTER|passive|FL|2700|2540\n"
     ".7|VIOUT|output|VI|2700|1270\n.8|VCC|power_in|+3V3|2700|0\nJ1|CONN|C\n"
     ".1||passive|IA\n.2||passive|IB\nC3|C|1n\n.1||passive|FL\n.2||passive|GND\nC4|C|1u\n"
     ".1||passive|+3V3\n.2||passive|GND\n",
     "isolation U2;decoupling U2;"},
    {"supply pins on nets with a voltage and another word",
     "U1|QFN-16|LCD_CTRL\n.1|VDD|power_in|3V3_LCD\n.2|GND|power_in|GND\n"
     ".3|D7|bidirectional|LCD_D7_3V3\n.4|CLK|input|SPI_CLK_3V3\n"
     ".5|RESET#|input|LCD_RESET_3V3\nU2|QFN-48|MCU\n.1|VDD|power_in|+3V3\n"
     ".2|GND|power_in|GND\n.3|PB7|bidirectional|LCD_D7_3V3\n.4|PA5|output|SPI_CLK_3V3\n"
     ".5|PA6|output|LCD_RESET_3V3\nC1|C|100n\n.1||passive|3V3_LCD\n.2||passive|GND\n"
     "C2|C|100n\n.1||passive|+3V3\n.2||passive|GND\n",
     "clock SPI_CLK_3V3;reset LCD_RESET_3V3;decoupling U1;decoupling U2;"},
    {"converter from analog to digital with its own ground net",
     "U1|QFN-24|ADC\n.1|AVDD|power_in|+3V3A\n.2|AGND|power_in|GND_ADC\n.3|AIN|input|AI\n"
     "C1|C|1u\n.1||passive|+3V3A\n.2||passive|GND_ADC\n",
     "decoupling U1;"},
    {"gate driver with a capacitor at the gate",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+12V\n.2|HIN|input|GND\n.3|LIN|input|LIN\n"
     ".4|COM|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|GND\n.7|HO|output|HO\n"
     ".8|VB|passive|+12V\n"
     "Q1|TO|N\n.1|G|input|SLOWED\n.2|D|passive|DR\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "R1|R_0603|10\n.1||passive|LG\n.2||passive|SLOWED\n"
     "C5|C|1n\n.1||passive|SLOWED\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|LIN\n"
     "J7|Conn|LOAD\n.1||passive|DR\n",
     "gate_driver U1;decoupling U1;"},
    {"reset with a capacitor and a button",
     "U1|QFN-48|MCU\n.1|VDD|power_in|+3V3\n.2|GND|power_in|GND\n.3|NRST|input|KEY\n"
     "SW1|SW_Push|BUTTON\n.1||passive|KEY\n.2||passive|GND\nC1|C|100n\n.1||passive|KEY\n"
     ".2||passive|GND\nC2|C|100n\n.1||passive|+3V3\n.2||passive|GND\n",
     "reset KEY;decoupling U1;"},
    {"half bridge with a shunt between two ground nets",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+15V\n.2|HIN|input|H\n.3|LIN|input|L\n"
     ".4|COM|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|SW\n.7|HO|output|HG\n"
     ".8|VB|passive|VB\n"
     "Q1|SO8|N\n.4|G|input|HG\n.5|D|passive|+24V\n.1|S|passive|SW\n"
     "Q2|SO8|N\n.4|G|input|LG\n.5|D|passive|SW\n.1|S|passive|PGND\n"
     "R9|R_2512|5m\n.1||passive|PGND\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|CONN|M\n.1||passive|SW\n"
     "U2|SOT-23-5|AMP0012\n.1|OUT|output|AO\n.2|GND|power_in|GND\n.3|IN+|input|PGND\n"
     ".4|IN-|input|GND\n.5|VS|power_in|+15V\n"
     "J8|Conn|IN\n.1||passive|H\n.2||passive|L\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;sense_resistor R9;decoupling U1;decoupling U2;"},
    {"half bridge with two ground nets and a net tie",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+15V\n.2|HIN|input|H\n.3|LIN|input|L\n"
     ".4|COM|power_in|GND\n.5|LO|output|LG\n.6|VS|passive|SW\n.7|HO|output|HG\n"
     ".8|VB|passive|VB\n"
     "Q1|SO8|N\n.4|G|input|HG\n.5|D|passive|+24V\n.1|S|passive|SW\n"
     "Q2|SO8|N\n.4|G|input|LG\n.5|D|passive|SW\n.1|S|passive|PGND\n"
     "R9|NT|0R\n.1||passive|PGND\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|CONN|M\n.1||passive|SW\n"
     "J8|Conn|IN\n.1||passive|H\n.2||passive|L\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "?converter SW;?gate_driver U1;?gate_driver U1;decoupling U1;"},
    {"memory lane with a short circuit",
     "U1|BGA|SOC\n.A1|DRAM_D00|bidirectional|DDR3_DQ0\n"
     ".A2|DRAM_D01|bidirectional|DDR3_DQ1\n.A3|DRAM_D02|bidirectional|DDR3_DQ2\n"
     ".A4|DRAM_D03|bidirectional|DDR3_DQ2\n.A5|DRAM_D04|bidirectional|DDR3_DQ4\n"
     ".A6|DRAM_D05|bidirectional|DDR3_DQ5\n.A7|DRAM_D06|bidirectional|DDR3_DQ6\n"
     ".A8|DRAM_D07|bidirectional|DDR3_DQ7\n.B1|DRAM_SDQS0|bidirectional|DDR3_DQS0_P\n"
     ".B2|DRAM_SDQS0_B|bidirectional|DDR3_DQS0_N\n.B3|NC|no_connect|\n"
     ".B4|GND|power_in|GND\n.B5|X1|passive|X1\n.B6|X2|passive|X2\n.B7|X3|passive|X3\n"
     "U2|FBGA-96|DDR3\n.E3|DQL0|bidirectional|DDR3_DQ0\n.F7|DQL1|bidirectional|DDR3_DQ1\n"
     ".F2|DQL2|bidirectional|DDR3_DQ2\n.F8|DQL3|bidirectional|DDR3_DQ2\n"
     ".H3|DQL4|bidirectional|DDR3_DQ4\n.H8|DQL5|bidirectional|DDR3_DQ5\n"
     ".G2|DQL6|bidirectional|DDR3_DQ6\n.H7|DQL7|bidirectional|DDR3_DQ7\n"
     ".F3|DQSL|bidirectional|DDR3_DQS0_P\n.G3|~{DQSL}|bidirectional|DDR3_DQS0_N\n"
     ".A9|VSS|power_in|GND\n",
     "?memory_lane U2;pair DDR3_DQS0_P;"},
    {"half bridge on a switched supply",
     "U1|SOIC-8|DRV0104\n.1|VCC|power_in|+12V|0|0|600|600\n.2|IN|input|IN|0|1270|600|600\n"
     ".3|SD|input|EN|0|2540|600|600\n.4|COM|passive|GND|0|3810|600|600\n"
     ".5|LO|output|LO|6000|3810|600|600\n.6|VS|passive|OUTA|6000|2540|600|600\n"
     ".7|HO|output|HO|6000|1270|600|600\n.8|VB|passive|VB|6000|0|600|600\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C3|C|100u\n.1||passive|+24V_SW\n.2||passive|GND\n"
     "Q1|TO-252|N\n.1|G|input|HO\n.2|D|passive|+24V_SW\n.3|S|passive|OUTA\n"
     "Q2|TO-252|N\n.1|G|input|LO\n.2|D|passive|OUTA\n.3|S|passive|GND\n"
     "J1|CONN|M\n.1||passive|OUTA\n.2||passive|GND\n.3||passive|+24V_SW\n"
     "J8|Conn|IN\n.1||passive|IN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|OUTA\n",
     "converter OUTA;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge on a net without a supply name",
     "U1|SOIC-8|DRV0104\n.1|VCC|power_in|+12V|0|0|600|600\n.2|IN|input|IN|0|1270|600|600\n"
     ".3|SD|input|EN|0|2540|600|600\n.4|COM|passive|GND|0|3810|600|600\n"
     ".5|LO|output|LO|6000|3810|600|600\n.6|VS|passive|OUTA|6000|2540|600|600\n"
     ".7|HO|output|HO|6000|1270|600|600\n.8|VB|passive|VB|6000|0|600|600\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C3|C|100u\n.1||passive|Net-(D9-K)\n.2||passive|GND\n"
     "D9|SMC|SS54\n.1|A|passive|+24V\n.2|K|passive|Net-(D9-K)\n"
     "Q1|TO-252|N\n.1|G|input|HO\n.2|D|passive|Net-(D9-K)\n.3|S|passive|OUTA\n"
     "Q2|TO-252|N\n.1|G|input|LO\n.2|D|passive|OUTA\n.3|S|passive|GND\n"
     "J1|CONN|M\n.1||passive|OUTA\n.2||passive|GND\n.3||passive|+24V\n"
     "J8|Conn|IN\n.1||passive|IN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|OUTA\n",
     "converter OUTA;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"converter with a clamp diode before its own diode",
     "U1|SOIC-8|CONV0031\n.1|BOOT|passive|BST|0|0|600|600\n"
     ".2|VIN|power_in|VIN|0|1270|600|600\n.3|EN|input|EN|0|2540|600|600\n"
     ".4|SS|passive|SS|0|3810|600|600\n.5|VSENSE|input|FB|6000|3810|600|600\n"
     ".6|COMP|passive|CMP|6000|2540|600|600\n.7|GND|power_in|GND|6000|1270|600|600\n"
     ".8|PH|passive|PH|6000|0|600|600\nD1|SMA|SMAJ30A\n.1|K|passive|PH\n.2|A|passive|GND\n"
     "D2|SMA|B340A\n.1|K|passive|PH\n.2|A|passive|GND\nL1|L|6.8u\n.1||passive|PH\n"
     ".2||passive|+3V3\nC1|C|10u\n.1||passive|VIN\n.2||passive|GND\nC2|C|47u\n"
     ".1||passive|+3V3\n.2||passive|GND\nR1|R|10k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R2|R|3k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;?protection D1;decoupling U1;"},
    {"optocoupler with two outputs on two grounds",
     "U1|DIP-8|OPTO0827 Optocoupler\n.1|A|passive|L1A|0|0|600|600\n"
     ".2|K|passive|GND|0|1270|600|600\n.3|A|passive|L2A|0|2540|600|600\n"
     ".4|K|passive|GND|0|3810|600|600\n.5|E|passive|GND_B|6000|3810|600|600\n"
     ".6|C|passive|OUTB|6000|2540|600|600\n.7|E|passive|GND_A|6000|1270|600|600\n"
     ".8|C|passive|OUTA|6000|0|600|600\nR1|R|330\n.1||passive|P1\n.2||passive|L1A\n"
     "R2|R|330\n.1||passive|P2\n.2||passive|L2A\nR3|R|10k\n.1||passive|VCC_A\n"
     ".2||passive|OUTA\nR4|R|10k\n.1||passive|VCC_B\n.2||passive|OUTB\nU2|QFP|MCU\n"
     ".1|PA1|output|P1|0|0|300|300\n.2|PA2|output|P2|750|2000|300|300\n"
     ".3|VDD|power_in|+3V3|2000|1250|300|300\n.4|VSS|power_in|GND|1250|-750|300|300\n"
     "U3|QFP|MCUA\n.1|PA1|input|OUTA\n.2|VDD|power_in|VCC_A\n.3|VSS|power_in|GND_A\n"
     "U4|QFP|MCUB\n.1|PA1|input|OUTB\n.2|VDD|power_in|VCC_B\n.3|VSS|power_in|GND_B\n"
     "C1|C|1u\n.1||passive|VCC_A\n.2||passive|GND_A\nC2|C|1u\n.1||passive|VCC_B\n"
     ".2||passive|GND_B\n",
     "isolation U1;?decoupling U2;decoupling U3;decoupling U4;"},
    {"isolated gate driver with two isolated grounds",
     "U1|SOIC-16W|Isolated_Driver\n.1|INA|input|P1|0|0|600|600\n"
     ".2|INB|input|P2|0|1270|600|600\n.3|VCCI|power_in|+3V3|0|2540|600|600\n"
     ".4|GND|power_in|GND|0|3810|600|600\n.5|DIS|input|DIS|0|5080|600|600\n"
     ".6|DT|input|DT|0|6350|600|600\n.7|NC|passive|NC1|0|7620|600|600\n"
     ".8|VCCI|power_in|+3V3|0|8890|600|600\n.9|VSSB|power_in|GND_B|6000|8890|600|600\n"
     ".10|OUTB|output|OB|6000|7620|600|600\n.11|VDDB|power_in|VDD_B|6000|6350|600|600\n"
     ".12|NC|passive|NC2|6000|5080|600|600\n.13|NC|passive|NC3|6000|3810|600|600\n"
     ".14|VSSA|power_in|GND_A|6000|2540|600|600\n.15|OUTA|output|OA|6000|1270|600|600\n"
     ".16|VDDA|power_in|VDD_A|6000|0|600|600\nR1|R|5\n.1||passive|OA\n.2||passive|GH\n"
     "R2|R|5\n.1||passive|OB\n.2||passive|GL\nQ1|TO-247|N\n.1|G|input|GH\n"
     ".2|D|passive|OUT1\n.3|S|passive|GND_A\nQ2|TO-247|N\n.1|G|input|GL\n"
     ".2|D|passive|OUT2\n.3|S|passive|GND_B\nC2|C|1u\n.1||passive|VDD_B\n"
     ".2||passive|GND_B\nC3|C|1u\n.1||passive|VDD_A\n.2||passive|GND_A\nC4|C|1u\n"
     ".1||passive|+3V3\n.2||passive|GND\nJ1|CONN|M\n.1||passive|OUT1\n.2||passive|GND_A\n"
     "J2|CONN|M\n.1||passive|OUT2\n.2||passive|GND_B\nU2|QFP|MCU\n"
     ".1|PA1|output|P1|0|0|300|300\n.2|PA2|output|P2|750|2000|300|300\n"
     ".3|VDD|power_in|+3V3|2000|1250|300|300\n.4|VSS|power_in|GND|1250|-750|300|300\n",
     "gate_driver U1;gate_driver U1;isolation U1;decoupling U1;decoupling U1;"
     "decoupling U1;decoupling U2;"},
    {"relay with two contact sets",
     "K1|Relay_DPDT|RELAY\n.1|A1|passive|+12V|0|0|600|600\n"
     ".2|A2|passive|DRV|0|1270|600|600\n.3|11|passive|LINE|0|2540|600|600\n"
     ".4|14|passive|LOAD_L|0|3810|600|600\n.5|12|passive|N1|6000|3810|600|600\n"
     ".6|21|passive|AUX_COM|6000|2540|600|600\n.7|24|passive|AUX_NO|6000|1270|600|600\n"
     ".8|22|passive|N2|6000|0|600|600\nD1|SOD|1N4148\n.1|K|passive|+12V\n"
     ".2|A|passive|DRV\nQ1|SOT-23|N\n.1|G|input|EN\n.2|D|passive|DRV\n.3|S|passive|GND\n"
     "J1|CONN|M\n.1||passive|LINE\n.2||passive|LOAD_L\nJ2|CONN|M\n.1||passive|AUX_COM\n"
     ".2||passive|AUX_NO\nJ3|CONN|M\n.1||passive|+12V\n.2||passive|GND\n.3||passive|EN\n",
     "isolation K1;"},
    {"converter with a module name and two grounds",
     "U1|QFN-20|DCDC_CONVERTER\n.1|RT|passive|RT|0|0|300|300\n"
     ".2|GND|power_in|AGND|0|500|300|300\n.3|GND|power_in|AGND|0|1000|300|300\n"
     ".4|PVIN|power_in|VIN|0|1500|300|300\n.5|PVIN|power_in|VIN|750|3500|300|300\n"
     ".6|VIN|power_in|VIN|1250|3500|300|300\n.7|VSENSE|input|FB|1750|3500|300|300\n"
     ".8|COMP|passive|CMP|2250|3500|300|300\n.9|SS|passive|SS|3500|2750|300|300\n"
     ".10|EN|input|EN|3500|2250|300|300\n.11|PH|passive|SW|3500|1750|300|300\n"
     ".12|PH|passive|SW|3500|1250|300|300\n.13|BOOT|passive|BT|2750|-750|300|300\n"
     ".14|PWRGD|output|PG|2250|-750|300|300\n.15|PGND|power_in|PGND|1750|-750|300|300\n"
     ".16|PGND|power_in|PGND|1250|-750|300|300\nL1|L|3u3\n.1||passive|SW\n"
     ".2||passive|+3V3\nR1|R|10k\n.1||passive|+3V3\n.2||passive|FB\nR2|R|3k\n"
     ".1||passive|AGND\n.2||passive|FB\nC1|C|10u\n.1||passive|VIN\n.2||passive|PGND\n"
     "C2|C|47u\n.1||passive|+3V3\n.2||passive|PGND\n",
     "converter U1;decoupling U1;"},
    {"reset net whose name starts with a voltage",
     "U1|QFP|MCU\n.1|RST|input|3V3_RST\n.2|VDD|power_in|+3V3\n.3|VSS|power_in|GND\n"
     "R1|R_0402|10k\n.1||passive|+3V3\n.2||passive|3V3_RST\nC1|C_0402|100n\n"
     ".1||passive|3V3_RST\n.2||passive|GND\nC2|C_0402|100n\n.1||passive|+3V3\n"
     ".2||passive|GND\n",
     "reset 3V3_RST;decoupling U1;"},
    {"an eight-line memory without a mask beside a USB pair",
     "U1|LQFP-144|MCU\n.1|PA2|bidirectional|OSPI_DQ0\n.2|PB3|bidirectional|OSPI_DQ1\n"
     ".3|PC4|bidirectional|OSPI_DQ2\n.4|PD5|bidirectional|OSPI_DQ3\n"
     ".5|PE6|bidirectional|OSPI_DQ4\n.6|PF7|bidirectional|OSPI_DQ5\n"
     ".7|PG8|bidirectional|OSPI_DQ6\n.8|PH9|bidirectional|OSPI_DQ7\n"
     ".9|PF12|bidirectional|OSPI_DQS\n.10|PF10|bidirectional|OSPI_CLK\n"
     ".11|PG6|bidirectional|OSPI_NCS\n.12|PA11|bidirectional|USB_DM\n"
     ".13|PA12|bidirectional|USB_DP\n.14|VSS|power_in|GND\n.15|VDD|power_in|+3V3\n"
     "U2|BGA-24|PART\n.1|DQ0|bidirectional|OSPI_DQ0\n.2|DQ1|bidirectional|OSPI_DQ1\n"
     ".3|DQ2|bidirectional|OSPI_DQ2\n.4|DQ3|bidirectional|OSPI_DQ3\n"
     ".5|DQ4|bidirectional|OSPI_DQ4\n.6|DQ5|bidirectional|OSPI_DQ5\n"
     ".7|DQ6|bidirectional|OSPI_DQ6\n.8|DQ7|bidirectional|OSPI_DQ7\n"
     ".9|DQS/DM|bidirectional|OSPI_DQS\n.10|CLK|bidirectional|OSPI_CLK\n"
     ".11|CE#|bidirectional|OSPI_NCS\n.12|VSS|power_in|GND\n.13|VDD|power_in|+3V3\n"
     "J1|USB_Micro|USB\n.1|VBUS|passive|VBUS\n.2|D-|passive|USB_DM\n.3|D+|passive|USB_DP\n"
     ".5|GND|passive|GND\nC1|C|1u\n.1||passive|+3V3\n.2||passive|GND\n",
     "memory_lane U1;pair USB_DP;clock OSPI_CLK;decoupling U1;decoupling U2;"},
    {"an eight-line memory beside a pair that its nets call OTG",
     "U1|LQFP-144|MCU\n.1|PA2|bidirectional|OSPI_DQ0\n.2|PB3|bidirectional|OSPI_DQ1\n"
     ".3|PC4|bidirectional|OSPI_DQ2\n.4|PD5|bidirectional|OSPI_DQ3\n"
     ".5|PE6|bidirectional|OSPI_DQ4\n.6|PF7|bidirectional|OSPI_DQ5\n"
     ".7|PG8|bidirectional|OSPI_DQ6\n.8|PH9|bidirectional|OSPI_DQ7\n"
     ".9|PF12|bidirectional|OSPI_DQS\n.10|PF10|bidirectional|OSPI_CLK\n"
     ".11|PG6|bidirectional|OSPI_NCS\n.12|PA11|bidirectional|OTG_DM\n"
     ".13|PA12|bidirectional|OTG_DP\n.14|VSS|power_in|GND\n.15|VDD|power_in|+3V3\n"
     "U2|BGA-24|PART\n.1|DQ0|bidirectional|OSPI_DQ0\n.2|DQ1|bidirectional|OSPI_DQ1\n"
     ".3|DQ2|bidirectional|OSPI_DQ2\n.4|DQ3|bidirectional|OSPI_DQ3\n"
     ".5|DQ4|bidirectional|OSPI_DQ4\n.6|DQ5|bidirectional|OSPI_DQ5\n"
     ".7|DQ6|bidirectional|OSPI_DQ6\n.8|DQ7|bidirectional|OSPI_DQ7\n"
     ".9|DQS/DM|bidirectional|OSPI_DQS\n.10|CLK|bidirectional|OSPI_CLK\n"
     ".11|CE#|bidirectional|OSPI_NCS\n.12|VSS|power_in|GND\n.13|VDD|power_in|+3V3\n"
     "J1|USB_Micro|USB\n.1|VBUS|passive|VBUS\n.2|D-|passive|OTG_DM\n.3|D+|passive|OTG_DP\n"
     ".5|GND|passive|GND\nC1|C|1u\n.1||passive|+3V3\n.2||passive|GND\n",
     "memory_lane U1;pair OTG_DP;clock OSPI_CLK;decoupling U1;decoupling U2;"},
    {"a step-up converter with a Zener diode at its switch",
     "U1|SOT-23-6|CONVERTER\n.1|SW|passive|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+5V\n.5|IN|power_in|+5V\nL1|L|22u\n.1||passive|+5V\n.2||passive|SW\n"
     "D1|D_SMA|SS34\n.1|K|passive|+12V\n.2|A|passive|SW\nD2|D_SOD-123|1N4745A\n"
     ".1|K|passive|SW\n.2|A|passive|GND\nC1|C|22u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+12V\n.2||passive|GND\nR1|R|100k\n.1||passive|+12V\n"
     ".2||passive|FB\nR2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a half bridge with a small capacitor at the VS pin of its driver",
     "U1|SOIC-8|DRIVER\n.1|VCC|power_in|+12V\n.2|IN|input|PWM\n.3|~{SD}|input|EN\n"
     ".4|COM|power_in|GND\n.5|LO|output|LO\n.6|VS|passive|OUTA\n.7|HO|output|HO\n"
     ".8|VB|passive|VB\nQ1|TO-220|DRIVER\n.1|G|input|GH\n.2|D|passive|+24V\n"
     ".3|S|passive|OUTA\nQ2|TO-220|DRIVER\n.1|G|input|GL\n.2|D|passive|OUTA\n"
     ".3|S|passive|GND\nR1|R|22\n.1||passive|HO\n.2||passive|GH\nR2|R|22\n.1||passive|LO\n"
     ".2||passive|GL\nC1|C|100u\n.1||passive|+24V\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+12V\n.2||passive|GND\nC3|C|100n\n.1||passive|VB\n.2||passive|OUTA\n"
     "C4|C|10n\n.1||passive|OUTA\n.2||passive|GND\nJ1|Conn|MOTOR\n.1||passive|OUTA\n"
     ".2||passive|OUTB\n",
     "converter OUTA;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"a half bridge with a small capacitor at the HS pin of its driver",
     "U1|SOIC-16|DRIVER\n.1|LO|output|LO1\n.2|COM|power_in|GND\n.3|VCC|power_in|+12V\n"
     ".5|HS|passive|SW\n.6|VB|passive|VB\n.7|HO|output|HO1\n.9|VDD|power_in|+5V\n"
     ".10|HIN|input|HIN\n.11|SD|input|GND\n.12|LIN|input|LIN\n.13|VSS|power_in|GND\n"
     "R1|R_0603|10\n.1||passive|HO1\n.2||passive|GH\n"
     "R2|R_0603|10\n.1||passive|LO1\n.2||passive|GL\n"
     "Q1|TO-247|DRIVER\n.1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\n"
     "Q2|TO-247|DRIVER\n.1|G|input|GL\n.2|D|passive|SW\n.3|S|passive|GND\n"
     "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n.2|P|passive|GND\n"
     "C7|C|10n\n.1||passive|SW\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;?decoupling U1;"},
    {"a half bridge with a small capacitor at the SW pin of its driver",
     "U1|SOIC-8|DRIVER\n.1|VCC|power_in|+12V\n.2|IN|input|PWM\n.3|~{SD}|input|EN\n"
     ".4|COM|power_in|GND\n.5|LO|output|LO\n.6|SW|passive|OUTA\n.7|HO|output|HO\n"
     ".8|VB|passive|VB\nQ1|TO-220|DRIVER\n.1|G|input|GH\n.2|D|passive|+24V\n"
     ".3|S|passive|OUTA\nQ2|TO-220|DRIVER\n.1|G|input|GL\n.2|D|passive|OUTA\n"
     ".3|S|passive|GND\nR1|R|22\n.1||passive|HO\n.2||passive|GH\nR2|R|22\n.1||passive|LO\n"
     ".2||passive|GL\nC1|C|100u\n.1||passive|+24V\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+12V\n.2||passive|GND\nC3|C|100n\n.1||passive|VB\n.2||passive|OUTA\n"
     "C4|C|10n\n.1||passive|OUTA\n.2||passive|GND\nJ1|Conn|MOTOR\n.1||passive|OUTA\n"
     ".2||passive|OUTB\n",
     "converter OUTA;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"a step-down converter with an output pin and a pin to compensate its loop",
     "U1|SOIC-8|LT0001\n.1|GND|power_in|GND\n.2|IN|input|CTL\n.3|COMP|passive|CL\n"
     ".5|OUT|power_out|OUT\n.6|OUT|power_out|OUT\n.7|VIN|power_in|+24V\n.8|NC|no_connect|\n"
     "D1|D_SMB|B360A\n.1|K|passive|OUT\n.2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n"
     ".2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n"
     ".1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a step-up converter with a clamp diode of an unknown series at its switch",
     "U1|SOT-23-6|CONVERTER\n.1|SW|passive|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+5V\n.5|IN|power_in|+5V\nL1|L|22u\n.1||passive|+5V\n.2||passive|SW\n"
     "D1|D_SMA|SS34\n.1|K|passive|+12V\n.2|A|passive|SW\nD2|D_SOD-123|CLAMP\n"
     ".1|K|passive|SW\n.2|A|passive|GND\nC1|C|22u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+12V\n.2||passive|GND\nR1|R|100k\n.1||passive|+12V\n"
     ".2||passive|FB\nR2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a step-down controller with a P transistor and a diode",
     "Q1|SO-8|PMOS\n.1|S|passive|+24V\n.4|G|input|GP\n.5|D|passive|VSOL\nD1|D_SMA|SS34\n"
     ".1|K|passive|VSOL\n.2|A|passive|GND\nL1|L_1210|10u\n.1||passive|VSOL\n"
     ".2||passive|LOAD\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\nC2|C|10u\n"
     ".1||passive|LOAD\n.2||passive|GND\nU1|SOT-23-6|CONTROLLER\n.1|VIN|power_in|+24V\n"
     ".2|GND|power_in|GND\n.3|FB|input|FB\n.4|PGATE|output|GP\nR1|R|100k\n"
     ".1||passive|LOAD\n.2||passive|FB\nR2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"a step-down converter with a small capacitor at its switch node",
     "U1|SOIC-8|DRIVER\n.1|VCC|power_in|+12V\n.2|IN|input|PWM\n.3|~{SD}|input|EN\n"
     ".4|COM|power_in|GND\n.5|LO|output|LO\n.6|VS|passive|OUTA\n.7|HO|output|HO\n"
     ".8|VB|passive|VB\nQ1|TO-220|NMOS\n.1|G|input|GH\n.2|D|passive|+24V\n"
     ".3|S|passive|OUTA\nQ2|TO-220|NMOS\n.1|G|input|GL\n.2|D|passive|OUTA\n"
     ".3|S|passive|GND\nR1|R|22\n.1||passive|HO\n.2||passive|GH\nR2|R|22\n.1||passive|LO\n"
     ".2||passive|GL\nC1|C|100u\n.1||passive|+24V\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+12V\n.2||passive|GND\nC3|C|100n\n.1||passive|VB\n.2||passive|OUTA\n"
     "C4|C|10n\n.1||passive|OUTA\n.2||passive|GND\nL1|L_1210|10u\n.1||passive|OUTA\n"
     ".2||passive|LOAD\nC5|C|10u\n.1||passive|LOAD\n.2||passive|GND\n",
     "converter L1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"a step-down converter whose output pin has a divider behind the inductor",
     "U1|SOIC-8|CONVERTER\n.1|VIN|power_in|+24V\n.2|GND|power_in|GND\n.4|FB|input|FB\n"
     ".5|ON|input|GND\n.6|OUT|power_out|OUT\nR1|R|30k\n.1||passive|LOAD\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\nD1|D_SMB|SS34\n.1|K|passive|OUT\n"
     ".2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n"
     ".1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a step-down converter whose output pin has a sense line behind a shunt",
     "U1|SOIC-8|CONVERTER\n.1|VIN|power_in|+24V\n.2|GND|power_in|GND\n.4|FB|input|FB\n"
     ".5|ON|input|GND\n.6|OUT|power_out|OUT\nR1|R|30k\n.1||passive|LX2\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\nD1|D_SMB|SS34\n.1|K|passive|OUT\n"
     ".2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n.2||passive|LX2\nRS1|R|10m\n"
     ".1||passive|LX2\n.2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n.1||passive|LOAD\n"
     ".2||passive|GND\n",
     "converter U1;?sense_resistor RS1;decoupling U1;"},
    {"a step-down converter with a fixed voltage whose sense pin is behind the inductor",
     "U1|SOIC-8|CONVERTER\n.1|VIN|power_in|+24V\n.2|GND|power_in|GND\n.4|FB|input|LOAD\n"
     ".5|ON|input|GND\n.6|OUT|power_out|OUT\nD1|D_SMB|SS34\n.1|K|passive|OUT\n"
     ".2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n"
     ".1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a step-down converter with an output pin and a resistor for its frequency",
     "U1|SOIC-8|CONVERTER\n.1|VIN|power_in|+24V\n.2|GND|power_in|GND\n.4|RT|passive|RT\n"
     ".5|ON|input|GND\n.6|OUT|power_out|OUT\nR2|R|10k\n.1||passive|RT\n.2||passive|GND\n"
     "D1|D_SMB|SS34\n.1|K|passive|OUT\n.2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n"
     ".2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n"
     ".1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a step-up controller with an output pin and an oscillator at RC",
     "U1|SOIC-8|CONTROLLER\n.1|COMP|output|CMP\n.2|FB|input|FB\n.4|RC|passive|RC\n"
     ".5|GND|power_in|GND\n.6|OUT|output|DRV\n.7|VCC|power_in|+12V\nR3|R|10\n"
     ".1||passive|DRV\n.2||passive|G\nQ1|SO-8|NMOS\n.4|G|input|G\n.5|D|passive|SW\n"
     ".1|S|passive|GND\nL1|L_1210|10u\n.1||passive|+12V\n.2||passive|SW\nD1|D_SMA|SS34\n"
     ".1|K|passive|+24V\n.2|A|passive|SW\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\nR1|R|90k\n.1||passive|+24V\n"
     ".2||passive|FB\nR2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"a memory lane whose negative strobe ends in _B",
     "U1|BGA|FPGA\n.1|IO_L1|input|DDR_DQ0|0|0\n.2|IO_L2|input|DDR_DQ1|0|1270\n"
     ".3|IO_L3|input|DDR_DQ2|0|2540\n.4|IO_L4|input|DDR_DQ3|0|3810\n"
     ".5|IO_L5|input|DDR_DQ4|0|5080\n.6|IO_L6|input|DDR_DQ5|0|6350\n"
     ".7|IO_L7|input|DDR_DQ6|0|7620\n.8|IO_L8|input|DDR_DQ7|0|8890\n"
     ".9|IO_L9|input|DDR_DQS0|9300|7620\n.10|IO_L10|input|DDR_DQS0_B|9300|6350\n"
     ".11|IO_L11|input|DDR_DM0|9300|5080\n.12|IO_12|input|X1|9300|3810\n"
     ".13|IO_13|input|X2|9300|2540\n.14|GND|power_in|GND|9300|1270\n"
     ".15|VCCO|power_in|+1V5|9300|0\nU2|BGA|AS4C\n.1|DQ0|input|DDR_DQ0|0|0\n"
     ".2|DQ1|input|DDR_DQ1|0|1270\n.3|DQ2|input|DDR_DQ2|0|2540\n"
     ".4|DQ3|input|DDR_DQ3|0|3810\n.5|DQ4|input|DDR_DQ4|0|5080\n"
     ".6|DQ5|input|DDR_DQ5|0|6350\n.7|DQ6|input|DDR_DQ6|0|7620\n"
     ".8|DQ7|input|DDR_DQ7|9300|6350\n.9|DQS|input|DDR_DQS0|9300|5080\n"
     ".10|DQS#|input|DDR_DQS0_B|9300|3810\n.11|DM|input|DDR_DM0|9300|2540\n"
     ".12|VSS|power_in|GND|9300|1270\n.13|VDD|power_in|+1V5|9300|0\nC1|C|1u\n"
     ".1||passive|+1V5\n.2||passive|GND\n",
     "memory_lane U1;decoupling U1;decoupling U2;"},
    {"full bridge with a capacitor at one phase",
     "U1|SOIC-20|DRIVER\n.1|BHB|passive|BHB\n.2|BHI|input|BHI\n.3|DIS|input|GND\n"
     ".4|VSS|power_in|GND\n.5|BLI|input|BLI\n.6|ALI|input|ALI\n.7|AHI|input|AHI\n"
     ".8|HDEL|passive|HD\n.9|LDEL|passive|LD\n.10|AHB|passive|AHB\n.11|AHO|output|AHO\n"
     ".12|AHS|passive|PHA\n.13|ALO|output|ALO\n.14|ALS|passive|GND\n.15|VCC|power_in|+12V\n"
     ".16|VDD|power_in|+12V\n.17|BLS|passive|GND\n.18|BLO|output|BLO\n.19|BHS|passive|PHB\n"
     ".20|BHO|output|BHO\n"
     "Q1|TO-220|NMOS\n.1|G|input|AHO\n.2|D|passive|+24V\n.3|S|passive|PHA\n"
     "Q2|TO-220|NMOS\n.1|G|input|ALO\n.2|D|passive|PHA\n.3|S|passive|GND\n"
     "Q3|TO-220|NMOS\n.1|G|input|BHO\n.2|D|passive|+24V\n.3|S|passive|PHB\n"
     "Q4|TO-220|NMOS\n.1|G|input|BLO\n.2|D|passive|PHB\n.3|S|passive|GND\n"
     "C1|C|100u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C|1n\n.1||passive|PHA\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Conn|M\n.1||passive|PHA\n.2||passive|PHB\n"
     "C91|C|100n\n.1||passive|AHB\n.2||passive|PHA\n"
     "C92|C|100n\n.1||passive|BHB\n.2||passive|PHB\n",
     "converter PHA;converter PHB;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"two converters with a capacitor at one switch net",
     "U1|QFN-32|CONTROLLER\n.1|SENSE1-|input|VO1\n.2|SENSE1+|input|SP1\n.3|FREQ|passive|FR\n"
     ".6|VFB1|input|FB1\n.7|ITH1|passive|IT1\n.8|TRACK/SS1|passive|SS1\n.9|SGND|power_in|GND\n"
     ".10|SENSE2+|input|SP2\n.11|SENSE2-|input|VO2\n.12|VFB2|input|FB2\n.15|TG1|output|TG1\n"
     ".16|SW1|passive|SW1\n.17|BOOST1|passive|B1\n.18|BG1|output|BG1\n.19|VIN|power_in|VIN\n"
     ".20|PGND|power_in|GND\n.21|EXTVCC|power_in|VO1\n.22|INTVCC|power_out|IVCC\n"
     ".23|BG2|output|BG2\n.24|BOOST2|passive|B2\n.25|SW2|passive|SW2\n.26|TG2|output|TG2\n"
     "L1|L|1u\n.1||passive|SW1\n.2||passive|SP1\n"
     "R1|R|5m\n.1||passive|SP1\n.2||passive|VO1\n"
     "L2|L|1u\n.1||passive|SW2\n.2||passive|SP2\n"
     "R2|R|5m\n.1||passive|SP2\n.2||passive|VO2\n"
     "Q1|SO8|N\n.4|G|input|TG1\n.5|D|passive|VIN\n.1|S|passive|SW1\n"
     "Q2|SO8|N\n.4|G|input|BG1\n.5|D|passive|SW1\n.1|S|passive|GND\n"
     "Q3|SO8 dual|N2\n.1|S1|passive|GND\n.2|G1|input|BG2\n.3|S2|passive|SW2\n.4|G2|input|TG2\n"
     ".5|D2|passive|VIN\n.7|D1|passive|SW2\n"
     "C1|C|1u\n.1||passive|VIN\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|VO1\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|VO2\n.2||passive|GND\n"
     "C4|C|1u\n.1||passive|IVCC\n.2||passive|GND\n"
     "R3|R|100k\n.1||passive|VO1\n.2||passive|FB1\n"
     "R4|R|10k\n.1||passive|FB1\n.2||passive|GND\n"
     "R5|R|100k\n.1||passive|VO2\n.2||passive|FB2\n"
     "R6|R|10k\n.1||passive|FB2\n.2||passive|GND\n"
     "C9|C|1n\n.1||passive|SW1\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|B1\n.2||passive|SW1\n"
     "C92|C|100n\n.1||passive|B2\n.2||passive|SW2\n",
     "converter U1;converter U1;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;sense_resistor R1;sense_resistor R2;decoupling U1;decoupling U1;"},
    {"three-phase driver with a capacitor at one phase",
     "U1|QFN-40|DRV8323S\n.1|CPL|passive|CPL\n.2|CPH|passive|CPH\n.3|VCP|passive|VCP\n"
     ".4|VM|power_in|+24V\n.5|VDRAIN|input|+24V\n.6|GHA|output|GHA\n.7|SHA|input|PHA\n"
     ".8|GLA|output|GLA\n.9|SPA|input|SPA\n.10|SNA|input|GND\n.11|SNB|input|SNB\n"
     ".12|SPB|input|SPB\n.13|GLB|output|GLB\n.14|SHB|input|PHB\n.15|GHB|output|GHB\n"
     ".16|GND|power_in|GND\n.17|AGND|power_in|GND\n.18|DVDD|power_out|DVDD\n"
     ".19|INHA|input|IA\n.20|SOA|output|SOA\n.91|BSTA|passive|BOOT_X1\n"
     "Q1|SO8|N\n.4|G|input|GHA\n.5|D|passive|+24V\n.1|S|passive|PHA\n"
     "Q2|SO8|N\n.4|G|input|GLA\n.5|D|passive|PHA\n.1|S|passive|SPA\n"
     "R1|R_2512|1m\n.1||passive|SPA\n.2||passive|GND\n"
     "Q3|SO8|N\n.4|G|input|GHB\n.5|D|passive|+24V\n.1|S|passive|PHB\n"
     "Q4|SO8|N\n.4|G|input|GLB\n.5|D|passive|PHB\n.1|S|passive|SPB\n"
     "R2|R_2512|1m\n.1||passive|SPB\n.2||passive|GND\n"
     "R3|NetTie|0R\n.1||passive|SNB\n.2||passive|GND\n"
     "C1|C|100u\n.1||passive|+24V\n.2||passive|GND\n"
     "C8|C|1n\n.1||passive|PHA\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|DVDD\n.2||passive|GND\n"
     "J1|Conn|M\n.1||passive|PHA\n.2||passive|PHB\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHA\n"
     "C92|C|100n\n.1||passive|BOOT_X1\n.2||passive|PHB\n",
     "converter PHA;converter PHB;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;sense_resistor R1;sense_resistor R2;decoupling U1;decoupling U1;"},
    {"half bridge with low letters in the pin names and a capacitor",
     "U1|SOIC-8|X100\n.1|HIN|passive|N_1\n.2|LIN|passive|N_2\n.3|COM|power_in|GND\n"
     ".4|LO|output|GL\n.5|V_{CC}|power_in|+12V\n.6|V_{S}|passive|SW\n.7|HO|output|GH\n"
     ".8|V_{B}|passive|N_8\n"
     "Q1|TO-252|NMOS\n.1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\n"
     "Q2|TO-252|NMOS\n.1|G|input|GL\n.2|D|passive|SW\n.3|S|passive|GND\n"
     "C30|C_0402|1n\n.1||passive|SW\n.2||passive|GND\n"
     "C1|C_0805|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C_0805|10u\n.1||passive|+48V\n.2||passive|GND\n"
     "J1|Conn|X\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|N_1\n.2||passive|N_2\n"
     "C91|C|100n\n.1||passive|N_8\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"high-side driver with a return pin of the type power input",
     "U1|SOT23|DRIVER\n.1|VCC|power_in|+12V\n.2|GND|power_in|GND\n.3|INP|input|IN\n"
     ".4|TS|power_in|SW\n.5|TG|output|GH\n.6|BOOST|passive|BB\nQ1|TO-252|NMOS\n"
     ".1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\nC9|C|1n\n.1||passive|SW\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|+48V\n.2||passive|GND\nJ1|Conn|X\n"
     ".1|P|passive|SW\n",
     "?gate_driver U1;?decoupling U1;"},
    {"mains module behind filter inductors with Y capacitors",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|N_M\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "L1|L_Radial|1mH\n.1||passive|L_F\n.2||passive|L_M\nL2|L_Radial|1mH\n"
     ".1||passive|NEUT\n.2||passive|N_M\nU1|Converter_ACDC_THT|MODULE\n"
     ".1|AC/L|power_in|L_M|0|0\n.2|AC/N|power_in|N_M|0|5000\n"
     ".3|-Vout|power_out|GND|29000|0\n.4|+Vout|power_out|+5V|29000|15000\nC3|C|10u\n"
     ".1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;"},
    {"mains module with Y capacitors",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|NEUT\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "U1|Converter_ACDC_THT|MODULE\n.1|AC/L|power_in|L_F|0|0\n"
     ".2|AC/N|power_in|NEUT|0|5000\n.3|-Vout|power_out|GND|29000|0\n"
     ".4|+Vout|power_out|+5V|29000|15000\nC3|C|10u\n.1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;"},
    {"mains module with two pins of one name",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|N_M\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "L1|L_Radial|1mH\n.1||passive|L_F\n.2||passive|L_M\nL2|L_Radial|1mH\n"
     ".1||passive|NEUT\n.2||passive|N_M\nU1|Converter_ACDC_THT|MODULE\n"
     ".1|AC|power_in|L_M|0|0\n.2|AC|power_in|N_M|0|5000\n.3|-Vout|power_out|GND|29000|0\n"
     ".4|+Vout|power_out|+5V|29000|15000\nC3|C|10u\n.1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;"},
    {"mains module with the pins L and N",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|N_M\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "L1|L_Radial|1mH\n.1||passive|L_F\n.2||passive|L_M\nL2|L_Radial|1mH\n"
     ".1||passive|NEUT\n.2||passive|N_M\nU1|Module_THT|MODULE\n.1|L|power_in|L_M|0|0\n"
     ".2|N|power_in|N_M|0|5000\n.3|DC-|power_out|GND|29000|0\n"
     ".4|DC+|power_out|+5V|29000|15000\nC3|C|10u\n.1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;"},
    {"charger with one supply pin AC and a coil pin L",
     "U1|QFN-48|PMIC\n.10|AC|power_in|VADAPT\n.11|AC|power_in|VADAPT\n"
     ".12|USB|power_in|VBUS_IN\n.13|GND|power_in|GND\n.14|L|passive|LX_A\n"
     ".15|VOUT|power_out|+3V3\nL1|L_1210|2u2\n.1||passive|LX_A\n.2||passive|+3V3\n"
     "C1|C|10u\n.1||passive|VADAPT\n.2||passive|GND\nC2|C|10u\n.1||passive|+3V3\n"
     ".2||passive|GND\nC3|C|10u\n.1||passive|VBUS_IN\n.2||passive|GND\n",
     "?converter U1;decoupling U1;decoupling U1;"},
    {"controller of four converters with the pins L1 to L4",
     "U1|QFN-48|PMIC\n.1|VIN_DCDC1|power_in|SYS\n.2|L1|passive|LA\n.3|VDCDC1|input|VD1\n"
     ".4|VIN_DCDC2|power_in|SYS\n.5|L2|passive|LB\n.6|VDCDC2|input|VD2\n"
     ".7|VIN_DCDC3|power_in|SYS\n.8|L3|passive|LC\n.9|VDCDC3|input|VD3\n"
     ".10|PGND|power_in|GND\n.11|AGND|power_in|GND\n.12|L4|passive|LD\n"
     ".13|FB_WLED|input|FBW\n.14|AC|power_in|VAC\n.15|USB|power_in|VBUS\n"
     ".16|SYS|power_out|SYS\nL1|L|2u2\n.1||passive|LA\n.2||passive|VD1\nL2|L|2u2\n"
     ".1||passive|LB\n.2||passive|VD2\nL3|L|2u2\n.1||passive|LC\n.2||passive|VD3\n"
     "L4|L|18u\n.1||passive|SYS\n.2||passive|LD\nD4|D|MBR0520\n.1|K|passive|VLED\n"
     ".2|A|passive|LD\nC5|C|4u7\n.1||passive|VLED\n.2||passive|GND\nC1|C|10u\n"
     ".1||passive|VD1\n.2||passive|GND\nC2|C|10u\n.1||passive|VD2\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VD3\n.2||passive|GND\nC4|C|10u\n.1||passive|SYS\n"
     ".2||passive|GND\n",
     "?converter U1;?converter U1;?converter U1;converter U1;decoupling U1;?decoupling U1;"},
    {"step-down converter that also measures at its switch net",
     "U1|SOIC-8|CONTROLLER\n.1|ON|input|ON\n.2|FB|input|FB\n.3|~{COMP}|output|PG\n"
     ".4|GND|power_in|GND\n.5|TIMER|passive|TM\n.6|GATE|output|G\n.7|Sense|input|SN\n"
     ".8|Vcc|power_in|+12V\nR1|R_2512|5m\n.1||passive|+12V\n.2||passive|SN\nQ1|SO8|NMOS\n"
     ".4|G|input|GQ\n.5|D|passive|VSW\n.1|S|passive|SN\nR2|R|10\n.1||passive|G\n"
     ".2||passive|GQ\nD1|D_SMB|SS34\n.1|K|passive|VSW\n.2|A|passive|GND\nL1|L_1210|1u\n"
     ".1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n.1||passive|VLOAD\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\nR4|R|100k\n.1||passive|VLOAD\n"
     ".2||passive|FB\nR5|R|10k\n.1||passive|FB\n.2||passive|GND\nJ1|Conn|L\n"
     ".1||passive|VLOAD\n.2||passive|GND\nR6|R|1M\n.1||passive|VSW\n.2||passive|FB\n",
     "converter L1;?gate_driver U1;sense_resistor R1;decoupling U1;"},
    {"mains module on nets with the names of a supply",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|VIN_N\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "L1|L_Radial|1mH\n.1||passive|L_F\n.2||passive|VIN\nL2|L_Radial|1mH\n"
     ".1||passive|NEUT\n.2||passive|VIN_N\nU1|Converter_ACDC_THT|MODULE\n"
     ".1|AC/L|power_in|VIN|0|0\n.2|AC/N|power_in|VIN_N|0|5000\n"
     ".3|-Vout|power_out|GND|29000|0\n.4|+Vout|power_out|+5V|29000|15000\nC3|C|10u\n"
     ".1||passive|+5V\n.2||passive|GND\n",
     "isolation U1;"},
    {"mains module with a detector at one of its lines",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\n.3||passive|EARTH\n"
     "F1|Fuse|1A\n.1||passive|LIVE\n.2||passive|L_F\nC1|C_Rect_L13.0mm|2n2 Y2\n"
     ".1||passive|L_F\n.2||passive|EARTH\nC2|C_Rect_L13.0mm|2n2 Y2\n.1||passive|N_M\n"
     ".2||passive|EARTH\nC4|C_Rect_L13.0mm|100n X2\n.1||passive|L_F\n.2||passive|NEUT\n"
     "L1|L_Radial|1mH\n.1||passive|L_F\n.2||passive|L_M\nL2|L_Radial|1mH\n"
     ".1||passive|NEUT\n.2||passive|N_M\nU1|Converter_ACDC_THT|MODULE\n"
     ".1|AC/L|power_in|L_M|0|0\n.2|AC/N|power_in|N_M|0|5000\n"
     ".3|-Vout|power_out|GND|29000|0\n.4|+Vout|power_out|+5V|29000|15000\nC3|C|10u\n"
     ".1||passive|+5V\n.2||passive|GND\nU2|SOIC-8|DETECTOR\n.1|IN|input|N_M\n"
     ".2|VCC|power_in|+5V\n.3|GND|power_in|GND\n.4|OUT|output|ZERO\n",
     "?isolation U1;decoupling U2;"},
    {"high-side driver whose return pin is not connected",
     "U1|SOT23|DRIVER\n.1|VCC|power_in|+12V\n.2|GND|power_in|GND\n.3|INP|input|IN\n"
     ".4|TS|input|N4\n.5|TG|output|GH\n.6|BOOST|passive|BB\nQ1|TO-252|NMOS\n"
     ".1|G|input|GH\n.2|D|passive|+48V\n.3|S|passive|SW\nC1|C|10u\n.1||passive|+48V\n"
     ".2||passive|GND\nJ1|Conn|X\n.1|P|passive|SW\n",
     "?gate_driver U1;?decoupling U1;"},
    {"half bridge controller with a supply pin VS and a return pin OUT",
     "U1|SOIC-16|CONTROLLER\n.1|CSS|passive|CSS\n.2|RFSTART|passive|RS\n.3|CF|passive|CF\n"
     ".4|RFMIN|passive|RF\n.5|OPOUT|output|OPO\n.6|OPIN-|input|GND\n.7|OPIN+|input|GND\n"
     ".8|EN1|input|E1\n.9|EN2|input|E2\n.10|GND|power_in|GND\n.11|LVG|output|LG\n"
     ".12|VS|power_in|Net-(D3-K)\n.13|NC|no_connect|\n.14|OUT|input|HB\n"
     ".15|HVG|output|HG\n.16|VBOOT|input|VB\nQ1|SO8|NMOS\n.4|G|input|HG\n"
     ".5|D|passive|HVDC\n.1|S|passive|HB\nQ2|SO8|NMOS\n.4|G|input|LG\n.5|D|passive|HB\n"
     ".1|S|passive|GND\nC1|C_0603|10u\n.1||passive|HVDC\n.2||passive|GND\nC4|C_0603|1u\n"
     ".1||passive|Net-(D3-K)\n.2||passive|GND\nC5|C_0603|100n\n.1||passive|VB\n"
     ".2||passive|HB\nD3|D_SMB|BAV19\n.1|K|passive|Net-(D3-K)\n.2|A|passive|AUX\n",
     "converter HB;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge driver with a return pin OUT and a capacitor",
     "U1|SOIC-8|DRIVER\n.1|IN|input|PWM\n.2|VCC|power_in|VCC\n.3|DT/SD|input|DT\n"
     ".4|GND|power_in|GND\n.5|LVG|output|LO\n.6|OUT|power_in|PH\n.7|HVG|output|HO\n"
     ".8|VBOOT|power_in|VB\nQ1|SO8|NMOS\n.4|G|input|GH\n.5|D|passive|VBUS\n"
     ".1|S|passive|PH\nQ2|SO8|NMOS\n.4|G|input|GL\n.5|D|passive|PH\n.1|S|passive|GND\n"
     "R1|R_0603|10\n.1||passive|HO\n.2||passive|GH\nR2|R_0603|10\n.1||passive|LO\n"
     ".2||passive|GL\nC1|C_0603|10u\n.1||passive|VBUS\n.2||passive|GND\nC9|C_0603|1n\n"
     ".1||passive|PH\n.2||passive|GND\nC2|C_0603|1u\n.1||passive|VCC\n.2||passive|GND\n"
     "C3|C_0603|100n\n.1||passive|VB\n.2||passive|PH\nD1|D_SMB|1N4148\n.1|K|passive|VB\n"
     ".2|A|passive|VCC\n",
     "converter PH;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge driver with a return pin BRIDGE and a capacitor",
     "U1|SOIC-8|DRIVER\n.1|IN_LO|input|LI\n.2|IN_HI|input|HI\n.3|GND|power_in|GND\n"
     ".4|DRV_LO|output|LO\n.5|BRIDGE|power_in|PH\n.6|DRV_HI|output|HO\n"
     ".7|VBOOT|power_in|VB\n.8|VCC|power_in|VCC\nQ1|SO8|NMOS\n.4|G|input|GH\n"
     ".5|D|passive|VBUS\n.1|S|passive|PH\nQ2|SO8|NMOS\n.4|G|input|GL\n.5|D|passive|PH\n"
     ".1|S|passive|GND\nR1|R_0603|10\n.1||passive|HO\n.2||passive|GH\nR2|R_0603|10\n"
     ".1||passive|LO\n.2||passive|GL\nC1|C_0603|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C9|C_0603|1n\n.1||passive|PH\n.2||passive|GND\nC2|C_0603|1u\n.1||passive|VCC\n"
     ".2||passive|GND\nC3|C_0603|100n\n.1||passive|VB\n.2||passive|PH\nD1|D_SMB|1N4148\n"
     ".1|K|passive|VB\n.2|A|passive|VCC\n",
     "converter PH;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"motor bridge whose high transistors follow the other output",
     "J1|Conn|MOTOR\n.1||passive|OUT_A\n.2||passive|OUT_B\nQ1|SO8|PMOS\n.4|G|input|GA\n"
     ".5|D|passive|OUT_A\n.1|S|passive|+24V\nQ2|SO8|PMOS\n.4|G|input|GB\n"
     ".5|D|passive|OUT_B\n.1|S|passive|+24V\nQ3|SO8|NMOS\n.4|G|input|PWM1\n"
     ".5|D|passive|OUT_A\n.1|S|passive|GND\nQ4|SO8|NMOS\n.4|G|input|PWM2\n"
     ".5|D|passive|OUT_B\n.1|S|passive|GND\nR1|R_0603|10k\n.1||passive|GA\n"
     ".2||passive|OUT_B\nR2|R_0603|10k\n.1||passive|GB\n.2||passive|OUT_A\n"
     "C1|C_0603|470u\n.1||passive|+24V\n.2||passive|GND\nU1|LQFP-32|MCU\n"
     ".1|PA0|output|PWM1\n.2|PA1|output|PWM2\n.3|VSS|power_in|GND\n",
     "?converter OUT_A;?converter OUT_B;"},
    {"half bridge controller whose supply pin VS is on a net with a voltage at the end",
     "U1|SOIC-16|CONTROLLER\n.1|CSS|passive|CSS\n.2|RFSTART|passive|RS\n.3|CF|passive|CF\n"
     ".4|RFMIN|passive|RF\n.5|OPOUT|output|OPO\n.6|OPIN-|input|GND\n.7|OPIN+|input|GND\n"
     ".8|EN1|input|E1\n.9|EN2|input|E2\n.10|GND|power_in|GND\n.11|LVG|output|LG\n"
     ".12|VS|passive|AUX_12V\n.13|NC|no_connect|\n.14|OUT|input|HB\n.15|HVG|output|HG\n"
     ".16|VBOOT|input|VB\nQ1|SO8|NMOS\n.4|G|input|HG\n.5|D|passive|HVDC\n.1|S|passive|HB\n"
     "Q2|SO8|NMOS\n.4|G|input|LG\n.5|D|passive|HB\n.1|S|passive|GND\nC1|C_0603|10u\n"
     ".1||passive|HVDC\n.2||passive|GND\nC4|C_0603|1u\n.1||passive|AUX_12V\n"
     ".2||passive|GND\nC5|C_0603|100n\n.1||passive|VB\n.2||passive|HB\nD3|D_SMB|BAV19\n"
     ".1|K|passive|AUX_12V\n.2|A|passive|AUX\n",
     "converter HB;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"step-down controller with its input on a net without the name of a supply",
     "U1|QFN-16|CONTROLLER\n.1|IN|passive|NODE1\n.2|HG|output|GH\n.3|LG|output|GL\n"
     ".4|SW|passive|SW\n.5|BOOT|passive|BB\n.6|GND|power_in|GND\n.7|FB|input|FB\n"
     "Q1|SO8|NMOS\n.4|G|input|GH\n.5|D|passive|NODE1\n.1|S|passive|SW\nQ2|SO8|NMOS\n"
     ".4|G|input|GL\n.5|D|passive|SW\n.1|S|passive|GND\nL1|L_1210|10u\n.1||passive|SW\n"
     ".2||passive|VO\nC2|C|22u\n.1||passive|VO\n.2||passive|GND\nC3|C|100n\n"
     ".1||passive|BB\n.2||passive|SW\nR1|R|30k\n.1||passive|VO\n.2||passive|FB\nR2|R|10k\n"
     ".1||passive|FB\n.2||passive|GND\n",
     "?converter U1;?gate_driver U1;?gate_driver U1;"},
    {"step-down controller with a switch pin and a sense pin OUT",
     "U1|QFN-16|CONTROLLER\n.1|VIN|passive|+12V\n.2|HG|output|GH\n.3|LG|output|GL\n"
     ".4|SW|passive|SW\n.5|BOOT|passive|BB\n.6|GND|power_in|GND\n.7|OUT|input|VO\n"
     "Q1|SO8|NMOS\n.4|G|input|GH\n.5|D|passive|+12V\n.1|S|passive|SW\nQ2|SO8|NMOS\n"
     ".4|G|input|GL\n.5|D|passive|SW\n.1|S|passive|GND\nL1|L_1210|10u\n.1||passive|SW\n"
     ".2||passive|VO\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\nC2|C|22u\n"
     ".1||passive|VO\n.2||passive|GND\nC3|C|100n\n.1||passive|BB\n.2||passive|SW\n",
     "converter U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge driver with the return pin L",
     "U1|SOIC-8|DRIVER\n.1|VCC|power_in|+12V\n.2|HO|output|GH\n.3|LO|output|GL\n"
     ".4|L|passive|SW\n.5|VB|passive|BB\n.6|GND|power_in|GND\n.7|IN|input|PWM\n"
     "Q1|SO8|NMOS\n.4|G|input|GH\n.5|D|passive|+48V\n.1|S|passive|SW\n"
     "Q2|SO8|NMOS\n.4|G|input|GL\n.5|D|passive|SW\n.1|S|passive|GND\n"
     "C1|C|10u\n.1||passive|+48V\n.2||passive|GND\n"
     "C3|C|100n\n.1||passive|BB\n.2||passive|SW\n"
     "J1|Conn|X\n.1||passive|SW\n"
     "J8|Conn|IN\n.1||passive|PWM\n"
     "C87|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"power receiver with a coil and a converter with the pin L",
     "U1|QFN-20|RECEIVER\n.1|AC1|passive|COIL1\n.2|AC2|passive|COIL2\n.3|L|passive|SWX\n"
     ".4|VOUT|power_out|+5V\n.5|PGND|power_in|GND\n.6|VRECT|passive|VR\nL1|L_1210|2u2\n"
     ".1||passive|SWX\n.2||passive|+5V\nC1|C|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VR\n.2||passive|GND\nC3|C|1n\n.1||passive|COIL1\n"
     ".2||passive|GND\nJ1|Conn|COIL\n.1||passive|COIL1\n.2||passive|COIL2\n",
     "?converter U1;"},
    {"full bridge with a charge pump and capacitors at the motor",
     "U1|QFN-24|DRIVER\n.1|VM|power_in|+24V\n.2|VCP|power_out|VCP\n.3|CPH|passive|CPH\n"
     ".4|CPL|passive|CPL\n.5|GH1|output|GH1\n.6|SH1|input|OUT1\n.7|GL1|output|GL1\n"
     ".8|SP|input|SHN\n.9|SN|input|GND\n.10|GL2|output|GL2\n.11|SH2|input|OUT2\n"
     ".12|GH2|output|GH2\n.13|GND|power_in|GND\n.91|BST1|passive|BOOT_X1\n"
     ".92|BST2|passive|BOOT_X2\n"
     "Q1|SO8|NMOS\n.4|G|input|GH1\n.5|D|passive|+24V\n.1|S|passive|OUT1\n"
     "Q2|SO8|NMOS\n.4|G|input|GL1\n.5|D|passive|OUT1\n.1|S|passive|SHN\n"
     "Q3|SO8|NMOS\n.4|G|input|GH2\n.5|D|passive|+24V\n.1|S|passive|OUT2\n"
     "Q4|SO8|NMOS\n.4|G|input|GL2\n.5|D|passive|OUT2\n.1|S|passive|SHN\n"
     "R1|R_2512|10m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C_1210|100u\n.1||passive|+24V\n.2||passive|GND\n"
     "C3|C_0603|1u\n.1||passive|VCP\n.2||passive|+24V\n"
     "C6|C_0603|10n\n.1||passive|OUT1\n.2||passive|GND\n"
     "C7|C_0603|10n\n.1||passive|OUT2\n.2||passive|GND\n"
     "J1|Conn|MOTOR\n.1||passive|OUT1\n.2||passive|OUT2\n"
     "C91|C|100n\n.1||passive|BOOT_X1\n.2||passive|OUT1\n"
     "C92|C|100n\n.1||passive|BOOT_X2\n.2||passive|OUT2\n",
     "converter OUT1;converter OUT2;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"half bridge controller whose supply comes from a transistor",
     "U1|SO16|L6598\n.1|CSS|passive|CSS\n.2|RFSTART|passive|RS\n.3|CF|passive|CF\n"
     ".4|RFMIN|passive|RF\n.5|OPOUT|output|OPO\n.6|OPIN-|input|OM\n.7|OPIN+|input|OP\n"
     ".8|EN1|input|E1\n.9|EN2|input|E2\n.10|GND|power_in|GND\n.11|LVG|output|LG\n"
     ".12|VS|power_in|Net-(Q3-C)\n.13|NC|passive|\n.14|OUT|input|HB\n.15|HVG|output|HG\n"
     ".16|VBOOT|input|VB\nQ1|TO220|STF8\n.1|G|input|HG\n.2|D|passive|+400V\n"
     ".3|S|passive|HB\nQ2|TO220|STF8\n.1|G|input|LG\n.2|D|passive|HB\n.3|S|passive|GND\n"
     "Q3|SOT23|BC807\n.1|B|input|ONB\n.2|C|passive|Net-(Q3-C)\n.3|E|passive|+15V\n"
     "C1|C|100u\n.1||passive|+400V\n.2||passive|GND\nC2|C|10u\n.1||passive|Net-(Q3-C)\n"
     ".2||passive|GND\nC3|C|100n\n.1||passive|VB\n.2||passive|HB\nJ1|Conn|T\n"
     ".1||passive|HB\n.2||passive|GND\nR1|R|10k\n.1||passive|ONB\n.2||passive|+15V\n",
     "converter HB;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge of a processor that measures its output",
     "U1|TSSOP|MSP430G2553\n.1|DVCC|power_in|+3V3\n.2|DVSS|power_in|GND\n"
     ".3|P1.6/TA0.1/A6|bidirectional|GHx\n.4|P2.1/TA1.1|bidirectional|GLx\n"
     ".5|P1.0/TA0CLK/ACLK/A0/CA0|bidirectional|PH\nQ1|SOT23|P\n.1|G|input|GHx\n"
     ".2|S|passive|+3V3\n.3|D|passive|PH\nQ2|SOT23|N\n.1|G|input|GLx\n.2|D|passive|PH\n"
     ".3|S|passive|GND\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|M\n"
     ".1||passive|PH\n.2||passive|GND\n",
     "?converter PH;decoupling U1;"},
    {"half bridge of a processor that measures with a numbered input",
     "U1|TSSOP|MSP430G2553\n.1|DVCC|power_in|+3V3\n.2|DVSS|power_in|GND\n"
     ".3|P1.6/TA0.1/A6|bidirectional|GHx\n.4|P2.1/TA1.1|bidirectional|GLx\n"
     ".5|PA0/IN1|bidirectional|PH\nQ1|SOT23|P\n.1|G|input|GHx\n.2|S|passive|+3V3\n"
     ".3|D|passive|PH\nQ2|SOT23|N\n.1|G|input|GLx\n.2|D|passive|PH\n.3|S|passive|GND\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|M\n.1||passive|PH\n"
     ".2||passive|GND\n",
     "?converter PH;decoupling U1;"},
    {"two parallel transistors with one gate net at the input",
     "U1|SOIC-8|CONTROLLER\n.1|IN|power_in|RAW\n.2|TG|output|G\n.3|SW|passive|PH\n"
     ".4|GND|power_in|GND\n.5|FB|input|FB\n.6|BG|output|GL\n.7|BST|passive|BS\n"
     "Q1|SO8|NMOS\n.4|G|input|G\n.5|D|passive|RAW\n.1|S|passive|PH\n"
     "Q2|SO8|NMOS\n.4|G|input|G\n.5|D|passive|RAW\n.1|S|passive|PH\n"
     "Q3|SO8|NMOS\n.4|G|input|GL\n.5|D|passive|PH\n.1|S|passive|GND\n"
     "L1|L_1210|10u\n.1||passive|PH\n.2||passive|+5V\n"
     "C4|C|10u\n.1||passive|RAW\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "J1|Conn|IN\n.1||passive|RAW\n.2||passive|GND\n"
     "C91|C|100n\n.1||passive|BS\n.2||passive|PH\n",
     "converter U1;gate_driver U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half bridge with a gate resistor to a supply that another transistor uses",
     "U1|QFP|MCU\n.1|VDD|power_in|+3V3\n.2|GND|power_in|GND\n.3|PA1|bidirectional|GP\n"
     ".4|PA2|bidirectional|GN\nQ1|SOT-23|PMOS\n.1|G|input|GP\n.2|S|passive|+12V\n"
     ".3|D|passive|PH\nQ2|SOT-23|NMOS\n.1|G|input|GN\n.2|S|passive|GND\n.3|D|passive|PH\n"
     "Q3|SOT-23|PMOS\n.1|G|input|PH\n.2|S|passive|+12V\n.3|D|passive|LAMP\nR1|R_0603|10k\n"
     ".1||passive|GP\n.2||passive|+12V\nC1|C_0603|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C_0603|1u\n.1||passive|+3V3\n.2||passive|GND\nQ4|SOT-23|NMOS\n.1|G|input|PH\n.2|S|passive|GND\n.3|D|passive|LAMP\n"
     "R2|R_0603|10k\n.1||passive|GN\n.2||passive|GND\nJ1|Conn|X\n.1||passive|PH\n"
     ".2||passive|LAMP\n.3||passive|GND\n",
     "?converter LAMP;?converter PH;decoupling U1;"},
    {"gas discharge tube with three poles at a connector",
     "T1|GDT|GDT\n.1||passive|LINE_A\n.2||passive|EARTH\n.3||passive|LINE_B\n"
     "J1|Conn|X\n.1||passive|LINE_A\n.2||passive|LINE_B\n.3||passive|EARTH\n",
     "protection T1;"},
    {"driver with an unknown return pin and the supply VS",
     "U1|QFN-24|DRIVER\n.1|VS|power_in|RAIL\n.2|HO|output|GH\n.3|LO|output|GL\n"
     ".4|BMA|passive|PH\n.5|GND|power_in|GND\nQ1|SO8|NMOS\n.4|G|input|GH\n"
     ".5|D|passive|+24V\n.1|S|passive|PH\nQ2|SO8|NMOS\n.4|G|input|GL\n"
     ".5|D|passive|PH\n.1|S|passive|GND\nC1|C_0603|1u\n.1||passive|RAIL\n"
     ".2||passive|GND\nC2|C_0603|10u\n.1||passive|+24V\n.2||passive|GND\nJ1|Conn|M\n"
     ".1||passive|PH\n.2||passive|GND\n",
     "?converter PH;?gate_driver U1;?gate_driver U1;decoupling U1;"},
    {"driver with an unknown return pin and a measured supply",
     "U1|QFN-24|DRIVER\n.1|VS|passive|VBAT_SW\n.2|HO|output|GH\n.3|LO|output|GL\n"
     ".4|BMA|passive|PH\n.5|GND|power_in|GND\nQ1|SO8|NMOS\n.4|G|input|GH\n"
     ".5|D|passive|+24V\n.1|S|passive|PH\nQ2|SO8|NMOS\n.4|G|input|GL\n"
     ".5|D|passive|PH\n.1|S|passive|GND\nC1|C_0603|1u\n.1||passive|VBAT_SW\n"
     ".2||passive|GND\nC2|C_0603|10u\n.1||passive|+24V\n.2||passive|GND\nU2|LQFP|MCU\n"
     ".1|PA3|bidirectional|VBAT_SW\n.2|VSS|power_in|GND\nJ1|Conn|M\n"
     ".1||passive|PH\n.2||passive|GND\n",
     "?converter PH;?gate_driver U1;?gate_driver U1;decoupling U1;"},
    {"supply module with an unknown name and four pins in one line",
     "U1|easyeda2kicad:PWRM-TH_PM0505S|PM0505S|s1|50000|50000|90\n"
     ".1|GND|power_in|GND|-3810|0\n.2|VIN|power_in|+5V|-1270|0\n"
     ".3|0V|power_in|GND_ISO|1270|0\n.4|+VO|power_out|+5V_ISO|3810|0\n"
     "C1|Capacitor_SMD:C_0805|4.7u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n",
     "?isolation U1;decoupling U1;"},
    {"supply module with an unknown name beside an optocoupler",
     "U1|easyeda2kicad:PWRM-TH_PM0505S|PM0505S|s1|50000|50000|90\n"
     ".1|GND|power_in|GND|-3810|0\n.2|VIN|power_in|+5V|-1270|0\n"
     ".3|0V|power_in|GND_ISO|1270|0\n.4|+VO|power_out|+5V_ISO|3810|0\n"
     "C1|Capacitor_SMD:C_0805|4.7u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n"
     "U5|SOT-223|AMS1117-3.3\n.1|GND|power_in|GND\n.2|VO|power_out|+3V3\n"
     ".3|VI|power_in|+12V\nU6|QFP|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n"
     ".3|PA1|bidirectional|LEDK\nU7|SMD4|PC817\n.1|A|passive|LA|0|0\n"
     ".2|K|passive|LEDK|0|2540\n.3|E|passive|GND_ISO|7620|2540\n.4|C|passive|OC|7620|0\n"
     "R1|R|330\n.1||passive|LA\n.2||passive|+3V3\nR2|R|10k\n.1||passive|OC\n"
     ".2||passive|+5V_ISO\nJ1|Conn|X\n.1||passive|+12V\n.2||passive|+5V\n.3||passive|GND\n"
     "J2|Conn|Y\n.1||passive|OC\n.2||passive|+5V_ISO\n.3||passive|GND_ISO\n",
     "?isolation U1;?isolation U7;decoupling U1;?decoupling U5;?decoupling U6;"},
    {"supply module with an unknown name and its input at one end of the rows",
     "U1|SMD_Module|PM0505T\n.1|GND|power_in|GND|0|0\n.2|+VO|power_out|+5V_ISO|0|2540\n"
     ".3|0V|power_in|GND_ISO|10000|0\n.4|VIN|power_in|+5V|10000|2540\nC1|C_0805|4.7u\n"
     ".1||passive|+5V\n.2||passive|GND\nC2|C_0805|10u\n.1||passive|+5V_ISO\n"
     ".2||passive|GND_ISO\n",
     "?isolation U1;decoupling U1;"},
    {"supply module with an unknown name and a gap between its sides",
     "U1|easyeda2kicad:PWRM-TH_PM0505S|PM0505S|s1|50000|50000|90\n"
     ".1|GND|power_in|GND|-3810|0\n.2|VIN|power_in|+5V|-1270|0\n"
     ".3|0V|power_in|GND_ISO|3810|0\n.4|+VO|power_out|+5V_ISO|6350|0\n"
     "C1|Capacitor_SMD:C_0805|4.7u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n",
     "isolation U1;decoupling U1;"},
    {"three-phase driver with the outputs HVG1 and LVG1",
     "U1|SO28|STDRIVE601\n.1|VCC|power_in|+15V|0|0\n.2|HIN1|input|a|0|1270\n"
     ".3|LIN1|input|b|0|2540\n.4|FAULT|output|f|0|3810\n.5|CIN|input|CIN|0|5080\n"
     ".6|GND|power_in|GND|0|6350\n.7|PGND|power_in|GND|0|7620\n.8|LVG1|output|L1|0|8890\n"
     ".9|OUT1|power_in|PU|7000|7620\n.10|HVG1|output|H1|7000|6350\n"
     ".11|BOOT1|power_in|B1|7000|5080\n.12|LVG2|output|L2|7000|3810\n"
     ".13|OUT2|power_in|PV|7000|2540\n.14|HVG2|output|H2|7000|1270\n"
     ".15|BOOT2|power_in|B2|7000|0\nQ1|SO8|N\n.1|G|input|G1\n.2|D|passive|VDC\n"
     ".3|S|passive|PU\nQ2|SO8|N\n.1|G|input|G2\n.2|D|passive|PU\n.3|S|passive|SHN\n"
     "Q3|SO8|N\n.1|G|input|G3\n.2|D|passive|VDC\n.3|S|passive|PV\nQ4|SO8|N\n"
     ".1|G|input|G4\n.2|D|passive|PV\n.3|S|passive|SHN\nR1|R|22\n.1||passive|H1\n"
     ".2||passive|G1\nR2|R|22\n.1||passive|L1\n.2||passive|G2\nR3|R|22\n.1||passive|H2\n"
     ".2||passive|G3\nR4|R|22\n.1||passive|L2\n.2||passive|G4\nR5|R|10m\n.1||passive|SHN\n"
     ".2||passive|GND\nR6|R|1k\n.1||passive|SHN\n.2||passive|CIN\nC1|C|100u\n"
     ".1||passive|VDC\n.2||passive|GND\nC2|C|1u\n.1||passive|B1\n.2||passive|PU\nC3|C|1u\n"
     ".1||passive|B2\n.2||passive|PV\nC4|C|1n\n.1||passive|PU\n.2||passive|GND\nC5|C|1n\n"
     ".1||passive|PV\n.2||passive|GND\nC6|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1||passive|PU\n.2||passive|PV\n",
     "converter PU;converter PV;gate_driver U1;gate_driver U1;gate_driver U1;gate_driver U1;?sense_resistor R5;decoupling U1;"},
    {"boost converter with the outputs GDRV1 and GDRV2",
     "U1|TSSOP|TPS40222B\n.1|VIN|power_in|VIN|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|GDRV1|output|GT|0|2540\n.4|ISNS1|input|ISN|0|3810\n.5|FB1|input|FB|7000|2540\n"
     ".6|COMP1|passive|CO|7000|1270\n.7|VDD|power_in|VDD|7000|0\nL1|L|10u\n"
     ".1||passive|VIN\n.2||passive|SWN\nQ1|SO8|N\n.1|G|input|GT\n.2|D|passive|SWN\n"
     ".3|S|passive|ISN\nR1|R|10m\n.1||passive|ISN\n.2||passive|GND\nD1|SMC|B560\n"
     ".1|A|passive|SWN\n.2|K|passive|VOUT\nC1|C|10u\n.1||passive|VIN\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|VOUT\n.2||passive|GND\nR2|R|226k\n.1||passive|VOUT\n"
     ".2||passive|FB\nR3|R|16k\n.1||passive|FB\n.2||passive|GND\nC3|C|1u\n"
     ".1||passive|VDD\n.2||passive|GND\n",
     "converter L1;gate_driver U1;sense_resistor R1;decoupling U1;decoupling U1;"},
    {"dual transistor whose emitters are not beside their gates",
     "U1|SO16|2ED21|s1|0|0|0\n.1|VCC|power_in|+15V|0|0\n.4|COM|power_in|GND|0|1270\n"
     ".5|LO|output|L1|0|2540\n.6|VS|passive|PU|7000|0\n.7|HO|output|H1|7000|1270\n"
     ".8|VB|passive|B1|7000|2540\n"
     "Q1|Module_SIP-7|DUAL_IGBT|s1|30000|0|0\n.1|E1|passive|PU|0|0\n.2|C1|passive|VDC|5080|0\n"
     ".3|G1|input|G1|10160|0\n.4|E2|passive|SHN|15240|0\n.5|G2|input|G2|20320|0\n"
     ".6|C2|passive|PU|25400|0\n"
     "R1|R|22\n.1||passive|H1\n.2||passive|G1\n"
     "R2|R|22\n.1||passive|L1\n.2||passive|G2\n"
     "R3|R|10m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|470u\n.1||passive|VDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|B1\n.2||passive|PU\n"
     "C87|C|1u\n.1||passive|+15V\n.2||passive|GND\n",
     "converter PU;gate_driver U1;gate_driver U1;?sense_resistor R3;decoupling U1;"},
    {"dual transistor with emitters and numbered driver outputs",
     "U1|DIP|IR2136\n.1|VCC|power_in|+15V|0|0\n.2|HIN1|input|a|0|1270\n"
     ".3|LIN1|input|b|0|2540\n.4|FAULT|output|f|0|3810\n.5|ITRIP|input|IT|0|5080\n"
     ".6|EN|input|en|0|6350\n.7|RCIN|input|rc|0|7620\n.8|VSS|power_in|GND|7000|6350\n"
     ".9|COM|power_in|GND|7000|5080\n.10|LO1|output|L1|7000|3810\n"
     ".11|VS1|passive|PU|7000|2540\n.12|HO1|output|H1|7000|1270\n"
     ".13|VB1|passive|B1|7000|0\nQ1|SOT227|IGBT_MOD\n.1|G1|input|G1\n.2|E1|passive|PU\n"
     ".3|C1|passive|VDC\n.4|G2|input|G2\n.5|E2|passive|SHU\n.6|C2|passive|PU\nR1|R|22\n"
     ".1||passive|H1\n.2||passive|G1\nR2|R|22\n.1||passive|L1\n.2||passive|G2\nR3|R|5m\n"
     ".1||passive|SHU\n.2||passive|GND\nR4|R|1k\n.1||passive|SHU\n.2||passive|IT\n"
     "C1|C|470u\n.1||passive|VDC\n.2||passive|GND\nC2|C|1u\n.1||passive|B1\n"
     ".2||passive|PU\nC3|C|1u\n.1||passive|+15V\n.2||passive|GND\nD1|D|FR\n"
     ".1|A|passive|+15V\n.2|K|passive|B1\nC4|C|1n\n.1||passive|PU\n.2||passive|GND\n"
     "J1|Conn|M\n.1||passive|PU\n.2||passive|VDC\n.3||passive|GND\n",
     "converter PU;gate_driver U1;gate_driver U1;?sense_resistor R3;decoupling U1;"},
    {"supply module with an unknown name, four pins in one line and no capacitors",
     "U1|SMD_Module|PM0505T\n.1|GND|power_in|GND|0|0\n.2|VIN|power_in|+5V|2540|0\n"
     ".3|0V|power_in|GND_ISO|5090|0\n.4|+VO|power_out|+5V_ISO|7620|0\n",
     "?isolation U1;?decoupling U1;"},
    {"supply module with an unknown name and the pins -VIN and VOUT-",
     "U1|MODULE_SIP|N0505SC\n.1|-VIN|power_in|GND|0|0\n.2|+VIN|power_in|+5V|2540|0\n"
     ".3|VOUT-|power_in|GND_ISO|5080|0\n.4|VOUT+|power_out|+5V_ISO|7620|0\nC1|C_0805|1u\n"
     ".1||passive|+5V\n.2||passive|GND\n",
     "?isolation U1;decoupling U1;"},
    {"supply module of a known series with four pins in one line",
     "U1|MODULE_SIP|B0505S-1WR3|s1|50000|50000|90\n.1|GND|power_in|GND|-3810|0\n"
     ".2|VIN|power_in|+5V|-1270|0\n.3|0V|power_in|GND_ISO|1270|0\n"
     ".4|+VO|power_out|+5V_ISO|3810|0\nC1|C_0805|4.7u\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|C_0805|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n",
     "isolation U1;decoupling U1;"},
    {"half bridge of transistors with a source pin for the driver",
     "U1|SOIC-16|IR2110\n.1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n"
     ".5|VS|passive|KH\n.6|VB|passive|VB\n.7|HO|output|HO\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\nQ1|TO-247-4|C3M0030090K\n.1|D|passive|+400V|0|0\n"
     ".2|S|passive|SW|2540|0\n.3|DS|passive|KH|5080|0\n.4|G|input|HO|7620|0\n"
     "Q2|TO-263-7|IMBG65\n.1|G|input|LO|0|0\n.2|KS|passive|GND|1270|0\n"
     ".3|S|passive|GND|2540|0\n.4|S|passive|GND|3810|0\n.5|D|passive|SW|2540|9000\n"
     "C1|C|1u\n.1||passive|+400V\n.2||passive|GND\nC2|C|1u\n.1||passive|+15V\n"
     ".2||passive|GND\nC4|C|1n\n.1||passive|SW\n.2||passive|GND\nC3|C|1u\n.1||passive|VB\n"
     ".2||passive|KH\nC5|C|1n\n.1||passive|KH\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"isolated gate driver and a transistor with a source pin for the driver",
     "U1|SO16|1EDI20I12AF\n.1|VCC1|power_in|+5V|0|0\n.2|IN+|input|P|0|1270\n"
     ".3|IN-|input|GND|0|2540\n.4|GND1|power_in|GND|0|3810\n"
     ".5|VCC2|power_in|V2|6000|3810\n.6|OUTH|output|ON|6000|2540\n"
     ".7|OUTL|output|OF|6000|1270\n.8|GND2|power_in|SWK|6000|0\nQ1|TO-247-4|C3M\n"
     ".1|D|passive|HV\n.2|S|passive|SW\n.3|DS|passive|SWK\n.4|G|passive|G\nR1|R|5\n"
     ".1||passive|ON\n.2||passive|G\nR2|R|2\n.1||passive|OF\n.2||passive|G\nC1|C|1u\n"
     ".1||passive|HV\n.2||passive|GND\n",
     "?gate_driver U1;isolation U1;?decoupling U1;"},
    {"dual transistor with one pin for an emitter and a collector",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "R1|R|10\n.1||passive|HO\n.2||passive|G1\n"
     "R2|R|10\n.1||passive|LO\n.2||passive|G2\n"
     "Q1|ISOPLUS_i4-PAC|FII30-12E\n.1|C1|passive|HVDC|0|0|1500|2000\n"
     ".2|G1|passive|G1|3000|0|1500|2000\n.3|C2/E1|passive|SW|6000|0|1500|2000\n"
     ".4|G2|passive|G2|9000|0|1500|2000\n.5|E2|passive|GND|12000|0|1500|2000\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"dual transistor with one pin for a collector and an emitter",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "R1|R|10\n.1||passive|HO\n.2||passive|G1\n"
     "R2|R|10\n.1||passive|LO\n.2||passive|G2\n"
     "Q1|ISOPLUS_i4-PAC|FII30-12E\n.1|C1|passive|HVDC|0|0|1500|2000\n"
     ".2|G1|passive|G1|3000|0|1500|2000\n.3|C2E1|passive|SW|6000|0|1500|2000\n"
     ".4|G2|passive|G2|9000|0|1500|2000\n.5|E2|passive|GND|12000|0|1500|2000\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"supply module of a known series with a bead at its input",
     "U1|DIP-24|TEN5-2411\n.2|-VIN|power_in|GND|0|2540|1600|1600\n"
     ".3|-VIN|power_in|GND|0|5080|1600|1600\n.9|NC|passive||0|20320|1600|1600\n"
     ".11|NC|passive||0|25400|1600|1600\n"
     ".14|+VOUT|power_in|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-VOUT|power_in|GND_ISO|15240|20320|1600|1600\n"
     ".22|+VIN|power_in|Net-(U1-+VIN)|15240|5080|1600|1600\n"
     ".23|+VIN|power_in|Net-(U1-+VIN)|15240|2540|1600|1600\nFB1|L_0805|600R\n"
     ".1||passive|Net-(U1-+VIN)\n.2||passive|+24V\nC1|C|10u\n.1||passive|+24V\n"
     ".2||passive|GND\nC2|C|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n"
     "U2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n.2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n"
     ".1|1|passive|+24V\n.2|2|passive|GND\n",
     "isolation U1;decoupling U1;decoupling U2;"},
    {"supply module with an unknown name and a bead at its input",
     "U1|DIP-24|PWM2411\n.2|-VIN|power_in|GND|0|2540|1600|1600\n"
     ".3|-VIN|power_in|GND|0|5080|1600|1600\n.9|NC|passive||0|20320|1600|1600\n"
     ".11|NC|passive||0|25400|1600|1600\n"
     ".14|+VOUT|power_in|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-VOUT|power_in|GND_ISO|15240|20320|1600|1600\n"
     ".22|+VIN|power_in|Net-(U1-+VIN)|15240|5080|1600|1600\n"
     ".23|+VIN|power_in|Net-(U1-+VIN)|15240|2540|1600|1600\nFB1|L_0805|600R\n"
     ".1||passive|Net-(U1-+VIN)\n.2||passive|+24V\nC1|C|10u\n.1||passive|+24V\n"
     ".2||passive|GND\nC2|C|10u\n.1||passive|+5V_ISO\n.2||passive|GND_ISO\n"
     "U2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n.2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n"
     ".1|1|passive|+24V\n.2|2|passive|GND\n",
     "?isolation U1;decoupling U1;decoupling U2;"},
    {"supply module with an unknown name and no capacitor at its input",
     "U1|DIP-24|PWM2411\n.2|-VIN|power_in|GND|0|2540|1600|1600\n"
     ".3|-VIN|power_in|GND|0|5080|1600|1600\n.9|NC|passive||0|20320|1600|1600\n"
     ".11|NC|passive||0|25400|1600|1600\n"
     ".14|+VOUT|power_in|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-VOUT|power_in|GND_ISO|15240|20320|1600|1600\n"
     ".22|+VIN|power_in|+24V|15240|5080|1600|1600\n"
     ".23|+VIN|power_in|+24V|15240|2540|1600|1600\nC2|C|10u\n.1||passive|+5V_ISO\n"
     ".2||passive|GND_ISO\nU2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n"
     ".2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n.1|1|passive|+24V\n.2|2|passive|GND\n",
     "?isolation U1;decoupling U1;?decoupling U1;decoupling U2;"},
    {"supply module with an unknown name and pins without types",
     "U1|DIP-24|PWM2411\n.2|-VIN|unspecified|GND|0|2540|1600|1600\n"
     ".3|-VIN|unspecified|GND|0|5080|1600|1600\n.9|NC|unspecified||0|20320|1600|1600\n"
     ".11|NC|unspecified||0|25400|1600|1600\n"
     ".14|+VOUT|unspecified|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-VOUT|unspecified|GND_ISO|15240|20320|1600|1600\n"
     ".22|+VIN|unspecified|Net-(D1-K)|15240|5080|1600|1600\n"
     ".23|+VIN|unspecified|Net-(D1-K)|15240|2540|1600|1600\nD1|D_SMA|SS34\n"
     ".1|K|unspecified|Net-(D1-K)\n.2|A|unspecified|+24V\nC1|C|10u\n"
     ".1||unspecified|Net-(D1-K)\n.2||unspecified|GND\nC2|C|10u\n.1||unspecified|+5V_ISO\n"
     ".2||unspecified|GND_ISO\nU2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n"
     ".2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n.1|1|unspecified|+24V\n.2|2|unspecified|GND\n",
     "?isolation U1;decoupling U2;"},
    {"dual transistor with one pin for a drain and a source",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "R1|R|10\n.1||passive|HO\n.2||passive|G1\n"
     "R2|R|10\n.1||passive|LO\n.2||passive|G2\n"
     "Q1|ISOPLUS_i4-PAC|DUAL_NMOS\n.1|D1|passive|HVDC|0|0|1500|2000\n"
     ".2|G1|passive|G1|3000|0|1500|2000\n.3|D2S1|passive|SW|6000|0|1500|2000\n"
     ".4|G2|passive|G2|9000|0|1500|2000\n.5|S2|passive|GND|12000|0|1500|2000\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"supply module with an unknown name and the pins +IN and +OUT",
     "U1|DIP-24|PWM2411\n.14|+OUT|unspecified|+5V_ISO|0|25400|1600|1600\n"
     ".16|-OUT|unspecified|GND_ISO|0|20320|1600|1600\n"
     ".22|+IN|unspecified|Net-(D1-K)|0|5080|1600|1600\n"
     ".23|+IN|unspecified|Net-(D1-K)|0|2540|1600|1600\n"
     ".2|-IN|unspecified|GND|15240|2540|1600|1600\n"
     ".3|-IN|unspecified|GND|15240|5080|1600|1600\n"
     ".9|NC|unspecified||15240|20320|1600|1600\n"
     ".11|NC|unspecified||15240|25400|1600|1600\nD1|D_SMA|SS34\n"
     ".1|K|unspecified|Net-(D1-K)\n.2|A|unspecified|+24V\nC1|C|10u\n.1||unspecified|+24V\n"
     ".2||unspecified|GND\nC2|C|10u\n.1||unspecified|+5V_ISO\n.2||unspecified|GND_ISO\n"
     "U2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n.2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n"
     ".1|1|unspecified|+24V\n.2|2|unspecified|GND\n",
     "?isolation U1;decoupling U2;"},
    {"supply module with an unknown name and a capacitor behind a diode",
     "U1|DIP-24|PWM2411\n.2|-IN|unspecified|GND|0|2540|1600|1600\n"
     ".3|-IN|unspecified|GND|0|5080|1600|1600\n.9|NC|unspecified||0|20320|1600|1600\n"
     ".11|NC|unspecified||0|25400|1600|1600\n"
     ".14|B1|unspecified|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-OUT|unspecified|GND_ISO|15240|20320|1600|1600\n"
     ".22|A1|unspecified|Net-(D1-K)|15240|5080|1600|1600\n"
     ".23|A1|unspecified|Net-(D1-K)|15240|2540|1600|1600\nD1|D_SMA|SS34\n"
     ".1|K|unspecified|Net-(D1-K)\n.2|A|unspecified|+24V\nC1|C|10u\n"
     ".1||unspecified|Net-(D1-K)\n.2||unspecified|GND\nC2|C|10u\n.1||unspecified|+5V_ISO\n"
     ".2||unspecified|GND_ISO\nU2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n"
     ".2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n.1|1|unspecified|+24V\n.2|2|unspecified|GND\n",
     "?isolation U1;decoupling U2;"},
    {"transistor with an open source pin for the driver and a shunt",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|G\n"
     ".6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "Q1|TO-247-4|NMOS\n.1|D|passive|SW\n.2|S|passive|SHN\n"
     ".3|KS|passive|unconnected-(Q1-KS-Pad3)\n.4|G|input|G\n"
     "R1|R_2512|10m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "J7|Conn|LOAD\n.1||passive|SW\n",
     "gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"half bridge of transistors with pads for the paste",
     "U1|SOIC-8|UCC27211\n.1|VDD|power_in|+12V\n.2|HB|passive|HB\n.3|HO|output|HO\n"
     ".4|HS|passive|SWK\n.5|HI|input|H\n.6|LI|input|L\n.7|VSS|power_in|GND\n.8|LO|output|LO\n"
     "R1|R|5\n.1||passive|HO\n.2||passive|G1\n"
     "R2|R|5\n.1||passive|LO\n.2||passive|G2\n"
     "Q1|Transistor_Power:GaN_Systems_GaNPX-4_7x8.4mm|GS66508B\n.1|D|passive|+400V\n"
     ".2|S|passive|SW\n.3|SS|passive|SWK\n.4|G|input|G1\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n"
     ".|||\n.|||\n.|||\n.|||\n.|||\n"
     "Q2|Transistor_Power:GaN_Systems_GaNPX-4_7x8.4mm|GS66508B\n.1|D|passive|SW\n"
     ".2|S|passive|PGND\n.3|SS|passive|GND\n.4|G|input|G2\n.|||\n.|||\n.|||\n.|||\n.|||\n"
     ".|||\n.|||\n.|||\n.|||\n.|||\n.|||\n"
     "C1|C|1u\n.1||passive|+400V\n.2||passive|PGND\n"
     "C2|C|1u\n.1||passive|+48V\n.2||passive|PGND\n"
     "C3|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "R3|R|0\n.1||passive|PGND\n.2||passive|GND\n"
     "C9|C|1n\n.1||passive|SW\n.2||passive|PGND\n"
     "J1|Conn|M\n.1||passive|SW\n"
     "J8|Conn|IN\n.1||passive|H\n.2||passive|L\n"
     "C91|C|100n\n.1||passive|HB\n.2||passive|SWK\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"step-up converter whose driver source has another ground net",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|GL\n"
     ".6|IN+|input|PWM\n.8|OUTH|output|GH\nR1|R|5\n.1||passive|GH\n.2||passive|G\nR2|R|2\n"
     ".1||passive|GL\n.2||passive|G\nQ1|TO-263-7|IMBG65\n.1|G|input|G\n.2|KS|passive|GND\n"
     ".3|S|passive|PGND\n.4|S|passive|PGND\n.8|D|passive|DR\nD1|D_SMC|C3D\n"
     ".1|K|passive|+400V\n.2|A|passive|DR\nL1|L|100u\n.1||passive|+100V\n.2||passive|DR\n"
     "C1|C|1u\n.1||passive|+400V\n.2||passive|PGND\nC3|C|1u\n.1||passive|+12V\n"
     ".2||passive|GND\nC4|C|1u\n.1||passive|+100V\n.2||passive|PGND\nR3|R|0\n"
     ".1||passive|PGND\n.2||passive|GND\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"supply module of a known series with a space in its name",
     "U1|DIP-24|TEN 5-2411\n.2|-VIN|unspecified|GND|0|2540|1600|1600\n"
     ".3|-VIN|unspecified|GND|0|5080|1600|1600\n.9|NC|unspecified||0|20320|1600|1600\n"
     ".11|NC|unspecified||0|25400|1600|1600\n"
     ".14|+VOUT|unspecified|+5V_ISO|15240|25400|1600|1600\n"
     ".16|-VOUT|unspecified|GND_ISO|15240|20320|1600|1600\n"
     ".22|+VIN|unspecified|Net-(D1-K)|15240|5080|1600|1600\n"
     ".23|+VIN|unspecified|Net-(D1-K)|15240|2540|1600|1600\nD1|D_SMA|SS34\n"
     ".1|K|unspecified|Net-(D1-K)\n.2|A|unspecified|+24V\nC1|C|10u\n.1||unspecified|+24V\n"
     ".2||unspecified|GND\nC2|C|10u\n.1||unspecified|+5V_ISO\n.2||unspecified|GND_ISO\n"
     "U2|SOIC-8|MCP2551\n.1|VDD|power_in|+5V_ISO\n.2|VSS|power_in|GND_ISO\nJ1|Conn|IN\n"
     ".1|1|unspecified|+24V\n.2|2|unspecified|GND\n",
     "isolation U1;decoupling U2;"},
    {"transistor at a supply with another pin at ground",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|G\n"
     ".6|IN+|input|PWM\nQ1|TO-252-5|PMOS\n.1|G|input|G\n.2|D|passive|LOAD\n"
     ".3|S|passive|+24V\n.4|SENSE|passive|GND\nC1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+24V\n.2||passive|GND\n",
     "?gate_driver U1;decoupling U1;"},
    {"transistor with a pin that measures its current",
     "U1|SOIC-8|NCP1034\n.1|VCC|power_in|+12V\n.4|GND|power_in|GND\n.5|DRV|output|G\n"
     ".6|CS|input|CSN\n.90|PWM|input|PWM_IN\n"
     "Q1|TO-263-5|SENSEFET\n.1|G|input|G\n.2|SENSE|passive|CSN\n.3|D|passive|LOAD\n"
     ".4|S|passive|SHN\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "R2|R|100\n.1||passive|CSN\n.2||passive|SHN\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "J7|Conn|LOAD\n.1||passive|LOAD\n",
     "gate_driver U1;sense_resistor R1;decoupling U1;"},
    {"transistor module with two source pins for the driver",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|KH\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|KL\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "Q1|MODULE|SIC_HB\n.1|D1|passive|HVDC|0|0\n.2|G1|input|HO|3000|0\n"
     ".3|DS1|passive|KH|6000|0\n.4|S1/D2|passive|SW|9000|0\n.5|G2|input|LO|12000|0\n"
     ".6|DS2|passive|KL|15000|0\n.7|S2|passive|SHN|18000|0\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|KL\n"
     "C3|C|1n\n.1||passive|SW\n.2||passive|GND\n"
     "C4|C|1n\n.1||passive|SHN\n.2||passive|GND\n"
     "R2|R|0\n.1||passive|KL\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|KH\n",
     "converter SW;gate_driver U1;gate_driver U1;?sense_resistor R1;?decoupling U1;"},
    {"digital isolator CA-IS3721 without capacitors",
     "U1|SOIC-8|CA-IS3721HS\n.1|VDDA|power_in|+3V3|0|0\n.2|VI1|input|TX|0|1270\n.3|VO2|output|RX|0|2540\n"
     ".4|GNDA|power_in|GND|0|3810\n.5|GNDB|power_in|GND_ISO|6000|3810\n.6|VI2|input|RXI|6000|2540\n"
     ".7|VO1|output|TXI|6000|1270\n.8|VDDB|power_in|+3V3_ISO|6000|0\n"
     "J1|Conn|A\n.1|1|passive|+3V3\n.2|2|passive|GND\nJ2|Conn|B\n.1|1|passive|+3V3_ISO\n"
     ".2|2|passive|GND_ISO\n",
     "isolation U1;?decoupling U1;?decoupling U1;"},
    {"digital isolator NSI8221 without capacitors",
     "U1|SOIC-8|NSI8221N0\n.1|VDDA|power_in|+3V3|0|0\n.2|VI1|input|TX|0|1270\n.3|VO2|output|RX|0|2540\n"
     ".4|GNDA|power_in|GND|0|3810\n.5|GNDB|power_in|GND_ISO|6000|3810\n.6|VI2|input|RXI|6000|2540\n"
     ".7|VO1|output|TXI|6000|1270\n.8|VDDB|power_in|+3V3_ISO|6000|0\n"
     "J1|Conn|A\n.1|1|passive|+3V3\n.2|2|passive|GND\nJ2|Conn|B\n.1|1|passive|+3V3_ISO\n"
     ".2|2|passive|GND_ISO\n",
     "isolation U1;?decoupling U1;?decoupling U1;"},
    {"transistor with a thermistor pin at ground and a shunt",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|G\n"
     ".6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "C9|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "Q1|MODULE|IGBT\n.1|G|input|G\n.2|C|passive|SWN\n.3|E|passive|SHN\n.4|NTC1|passive|TEMP\n"
     ".5|NTC2|passive|GND\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "J7|Conn|LOAD\n.1||passive|SWN\n",
     "gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"transistor with a diode at ground in its package and a shunt",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|G\n"
     ".6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "C9|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "Q1|SOT-563|FDFMA2N\n.1|A|passive|GND\n.2|NC|no_connect|\n.3|D|passive|SWN\n"
     ".4|S|passive|SHN\n.5|G|input|G\n.6|K|passive|SWN\n"
     "R1|R_2512|50m\n.1||passive|SHN\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n",
     "gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"controller with a P transistor, its diode at ground and a shunt",
     "U1|MSOP-8|LM3489\n.1|ISENSE|input|SNS\n.2|GND|power_in|GND\n.3|EN|input|+12V\n"
     ".4|FB|input|FB\n.5|ADJ|input|ADJ\n.6|PGND|power_in|GND\n.7|PGATE|output|G\n"
     ".8|VIN|power_in|+12V\nR4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR5|R|100\n"
     ".1||passive|SNS\n.2||passive|SHN\nQ1|MLP-6|FDFMA2P853\n.1|A|passive|GND\n"
     ".2|NC|no_connect|\n.3|D|passive|SW\n.4|S|passive|SHN\n.5|G|input|G\n"
     ".6|K|passive|SW\nR1|R_2512|50m\n.1||passive|SHN\n.2||passive|+12V\nL1|L|10u\n"
     ".1||passive|SW\n.2||passive|+3V3\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+3V3\n.2||passive|GND\nR2|R|10k\n.1||passive|+3V3\n"
     ".2||passive|FB\nR3|R|4k7\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;?gate_driver U1;sense_resistor R1;decoupling U1;"},
    {"half-bridge module with a thermistor pin at ground and a shunt",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "Q1|MODULE|IGBT_HB\n.1|C1|passive|HVDC\n.2|G1|input|HO\n.4|E1/C2|passive|SW\n"
     ".5|G2|input|LO\n.7|E2|passive|SHN\n.8|T1|passive|TEMP\n.9|T2|passive|GND\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"step-up converter whose driver source has another ground net and a shunt",
     "U1|SOIC-8W|UCC5350\n.1|VCC1|power_in|+3V3\n.2|IN+|input|PWM\n.3|IN-|input|GND\n"
     ".4|GND1|power_in|GND\n.5|VCC2|power_in|+15V_DRV\n.6|OUTH|output|OH\n"
     ".7|OUTL|output|OL\n.8|VEE2|power_in|GND_DRV\nR1|R|5\n.1||passive|OH\n.2||passive|G\n"
     "R2|R|2\n.1||passive|OL\n.2||passive|G\nQ1|TO-247-4|C3M0065\n.1|D|passive|DR\n"
     ".2|S|passive|SHN\n.3|S_K|passive|GND_DRV\n.4|G|input|G\nR3|R|5m\n.1||passive|SHN\n"
     ".2||passive|PGND\nL1|L|200u\n.1||passive|+48V\n.2||passive|DR\nD1|TO-220|C3D\n"
     ".1|K|passive|+400V\n.2|A|passive|DR\nC1|C|470u\n.1||passive|+400V\n"
     ".2||passive|PGND\nC2|C|1u\n.1||passive|+48V\n.2||passive|PGND\nC3|C|1u\n"
     ".1||passive|+15V_DRV\n.2||passive|GND_DRV\nC4|C|1u\n.1||passive|+3V3\n"
     ".2||passive|GND\n",
     "converter L1;gate_driver U1;?sense_resistor R3;decoupling U1;decoupling U1;"},
    {"three-phase module with a shunt and a thermistor",
     "Q1|Converter_DCDC:X|FS25R12W1T7\n.EU|EU|passive|SHU\n.EV|EV|passive|SHU\n"
     ".EW|EW|passive|SHU\n.G1|G1|passive|HO1\n.G2|G2|passive|LO1\n.G3|G3|passive|HO2\n"
     ".G4|G4|passive|LO2\n.G5|G5|passive|HO3\n.G6|G6|passive|LO3\n.P|P|passive|HVDC\n"
     ".T1|T1|passive|TEMP\n.T2|T2|passive|VTH\n.U|U|passive|PHU\n.V|V|passive|PHV\n"
     ".W|W|passive|PHW\nR1|R_2512|10m\n.1||passive|SHU\n.2||passive|GND\nC11|C|1u\n"
     ".1||passive|VB1\n.2||passive|PHU\nC12|C|1u\n.1||passive|VB2\n.2||passive|PHV\n"
     "C13|C|1u\n.1||passive|VB3\n.2||passive|PHW\nU9|SOIC-28|IR2136\n"
     ".1|VCC|power_in|+15V\n.12|VSS|power_in|GND\n.13|COM|power_in|GND\n"
     ".20|VB1|passive|VB1\n.21|HO1|output|HO1\n.22|VS1|passive|PHU\n.23|LO1|output|LO1\n"
     ".24|HIN1|input|h1\n.25|LIN1|input|l1\n.26|VB2|passive|VB2\n.27|HO2|output|HO2\n"
     ".28|VS2|passive|PHV\n.29|LO2|output|LO2\n.30|HIN2|input|h2\n.31|LIN2|input|l2\n"
     ".32|VB3|passive|VB3\n.33|HO3|output|HO3\n.34|VS3|passive|PHW\n.35|LO3|output|LO3\n"
     ".36|HIN3|input|h3\n.37|LIN3|input|l3\nC1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\nJ1|Conn|M\n.1|1|passive|PHU\n"
     ".2|2|passive|PHV\n.3|3|passive|PHW\nR9|R|10k\n.1||passive|+15V\n.2||passive|TEMP\n",
     "?converter PHU;?converter PHV;?converter PHW;?converter TEMP;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?sense_resistor R1;decoupling U9;"},
    {"three-phase module with a thermistor at ground",
     "Q1|Converter_DCDC:X|FS25R12W1T7\n.EU|EU|passive|SHU\n.EV|EV|passive|SHV\n"
     ".EW|EW|passive|SHW\n.G1|G1|passive|HO1\n.G2|G2|passive|LO1\n.G3|G3|passive|HO2\n"
     ".G4|G4|passive|LO2\n.G5|G5|passive|HO3\n.G6|G6|passive|LO3\n.P|P|passive|HVDC\n"
     ".T1|T1|passive|TEMP\n.T2|T2|passive|GND\n.U|U|passive|PHU\n.V|V|passive|PHV\n"
     ".W|W|passive|PHW\nR1|R_2512|10m\n.1||passive|SHU\n.2||passive|GND\nC11|C|1u\n"
     ".1||passive|VB1\n.2||passive|PHU\nR2|R_2512|10m\n.1||passive|SHV\n.2||passive|GND\n"
     "C12|C|1u\n.1||passive|VB2\n.2||passive|PHV\nR3|R_2512|10m\n.1||passive|SHW\n"
     ".2||passive|GND\nC13|C|1u\n.1||passive|VB3\n.2||passive|PHW\nU9|SOIC-28|IR2136\n"
     ".1|VCC|power_in|+15V\n.12|VSS|power_in|GND\n.13|COM|power_in|GND\n"
     ".20|VB1|passive|VB1\n.21|HO1|output|HO1\n.22|VS1|passive|PHU\n.23|LO1|output|LO1\n"
     ".24|HIN1|input|h1\n.25|LIN1|input|l1\n.26|VB2|passive|VB2\n.27|HO2|output|HO2\n"
     ".28|VS2|passive|PHV\n.29|LO2|output|LO2\n.30|HIN2|input|h2\n.31|LIN2|input|l2\n"
     ".32|VB3|passive|VB3\n.33|HO3|output|HO3\n.34|VS3|passive|PHW\n.35|LO3|output|LO3\n"
     ".36|HIN3|input|h3\n.37|LIN3|input|l3\nC1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\nJ1|Conn|M\n.1|1|passive|PHU\n"
     ".2|2|passive|PHV\n.3|3|passive|PHW\nR9|R|10k\n.1||passive|+15V\n.2||passive|TEMP\n",
     "?converter PHU;?converter PHV;?converter PHW;?converter SHU;?converter SHV;?converter SHW;?converter TEMP;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?gate_driver U9;?sense_resistor R1;?sense_resistor R2;?sense_resistor R3;decoupling U9;"},
    {"high transistor with a pin for the current at ground",
     "U1|SOIC-8|DRIVER\n.1|HO|output|G\n.2|VS|passive|SW\n.3|VB|passive|B\n"
     ".4|GND|power_in|GND\nQ1|MODULE|NMOS\n.1|G|input|G\n.2|D|passive|+48V\n"
     ".3|S|passive|SW\n.4|SENSE|passive|GND\n"
     "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\nJ1|Conn|X\n.1||passive|SW\n",
     "?gate_driver U1;"},
    {"dual transistor whose other source is at ground",
     "U1|SOIC-8|DRIVER\n.1|HO|output|G\n.2|VS|passive|VSX\n.3|VB|passive|B\n"
     ".4|GND|power_in|GND\n.5|HIN|input|PWM\nQ1|SO8|DUAL\n.1|S1|passive|LOADA|0|0\n"
     ".2|G1|input|G|0|1270\n.3|S2|passive|GND|0|2540\n.4|G2|input|GB|0|3810\n"
     ".5|D2|passive|XB|5000|3810\n.7|D1|passive|+48V|5000|1270\nR2|R|1k\n.1||passive|GB\n"
     ".2||passive|PWM\nC3|C|1u\n.1||passive|B\n.2||passive|VSX\nJ1|Conn|X\n"
     ".1||passive|LOADA\n.2||passive|VSX\n",
     "?gate_driver U1;"},
    {"transistor with a shunt and a pin for the current at ground",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|G\n"
     ".6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "Q1|TO-263-5|N\n.1|G|input|G\n.2|SENSE|passive|GND\n.3|D|passive|LOAD\n.4|S|passive|SHN\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "J7|Conn|LOAD\n.1||passive|LOAD\n",
     "gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"transistor with a pin for the current and no return pin",
     "U1|SOIC-8|DRIVER\n.1|HO|output|G\n.2|VS|passive|VSX\n.3|VB|passive|B\n"
     ".4|GND|power_in|GND\n.5|HIN|input|PWM\n.6|CS|input|CSN\nQ1|TO-263-5|SENSEFET\n"
     ".1|G|input|G\n.2|SENSE|passive|CSN\n.3|D|passive|+48V\n.4|S|passive|LOAD\nR2|R|100\n"
     ".1||passive|CSN\n.2||passive|LOAD\nC3|C|1u\n.1||passive|B\n.2||passive|VSX\n"
     "J1|Conn|X\n.1||passive|LOAD\n.2||passive|VSX\n",
     "?gate_driver U1;"},
    {"half bridge whose source pins for the driver are on the switch net",
     "U1|SOIC-16|IR2110\n.1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n"
     ".5|VS|passive|SW\n.6|VB|passive|VB\n.7|HO|output|HO\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\nQ1|TO-263-7|IMBG65\n.1|G|input|HO|0|0\n.2|KS|passive|SW|1270|0\n"
     ".3|S|passive|SW|2540|0\n.5|D|passive|+400V|2540|9000\nQ2|TO-263-7|IMBG65\n"
     ".1|G|input|LO|0|0\n.2|KS|passive|GND|1270|0\n.3|S|passive|GND|2540|0\n"
     ".4|S|passive|GND|3810|0\n.5|D|passive|SW|2540|9000\nC1|C|1u\n.1||passive|+400V\n"
     ".2||passive|GND\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\nC4|C|1n\n"
     ".1||passive|SW\n.2||passive|GND\nC3|C|1u\n.1||passive|VB\n.2||passive|SW\n"
     "J1|Conn|M\n.1|P|passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"half-bridge module with a filter behind its thermistor",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "Q1|MODULE|IGBT_HB\n.1|C1|passive|HVDC\n.2|G1|input|HO\n.4|E1/C2|passive|SW\n"
     ".5|G2|input|LO\n.7|E2|passive|SHN\n.8|TEMP+|passive|TEMP\n.9|TEMP-|passive|GND\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "U2|LQFP|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA0|input|TEMP\n"
     "R10|R|10k\n.1||passive|+3V3\n.2||passive|TEMP\n"
     "L9|L|10u\n.1||passive|TEMP\n.2||passive|TEMPF\n"
     "C9|C|1u\n.1||passive|TEMPF\n.2||passive|GND\n"
     "C8|C|100n\n.1||passive|+3V3\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|SW\n",
     "converter SW;gate_driver U1;gate_driver U1;?sense_resistor R1;decoupling U1;decoupling U2;"},
    {"three-phase module with the numbers of its transistors",
     "U9|SO28|IR2136\n.1|VCC|power_in|+15V\n.12|VSS|power_in|GND\n.13|COM|power_in|GND\n"
     ".14|HO1|output|G1\n.15|VS1|passive|PH1\n.16|VB1|passive|VB1\n.17|LO1|output|G4\n"
     ".18|HO2|output|G2\n.19|VS2|passive|PH2\n.20|VB2|passive|VB2\n.21|LO2|output|G5\n"
     ".22|HO3|output|G3\n.23|VS3|passive|PH3\n.24|VB3|passive|VB3\n.25|LO3|output|G6\n"
     "Q1|MODULE|SIXPACK\n.1|C1|passive|HVDC\n.2|G1|passive|G1\n.3|E1|passive|PH1\n"
     ".4|C4|passive|PH1\n.5|G4|passive|G4\n.6|E4|passive|GND\n.7|C2|passive|HVDC\n"
     ".8|G2|passive|G2\n.9|E2|passive|PH2\n.10|C5|passive|PH2\n.11|G5|passive|G5\n"
     ".12|E5|passive|GND\n.13|C3|passive|HVDC\n.14|G3|passive|G3\n.15|E3|passive|PH3\n"
     ".16|C6|passive|PH3\n.17|G6|passive|G6\n.18|E6|passive|GND\n"
     "C1|C|100u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1||passive|PH1\n.2||passive|PH2\n.3||passive|PH3\n"
     "C91|C|100n\n.1||passive|VB1\n.2||passive|PH1\n"
     "C92|C|100n\n.1||passive|VB2\n.2||passive|PH2\n"
     "C93|C|100n\n.1||passive|VB3\n.2||passive|PH3\n",
     "converter PH1;converter PH2;converter PH3;gate_driver U9;gate_driver U9;gate_driver U9;gate_driver U9;gate_driver U9;gate_driver U9;decoupling U9;"},
    {"step-down converter with a thermistor in its transistor",
     "U1|SO8|DRIVER\n.1|HO|output|G\n.2|VS|passive|SW\n.3|VB|passive|B\n.4|GND|power_in|GND\n"
     ".5|VCC|power_in|+12V\n.6|HIN|input|PWM\n.7|FB|input|FB\n"
     "Q1|MODULE|IGBT\n.1|G|input|G\n.2|C|passive|+48V\n.3|E|passive|SW\n.4|NTC1|passive|TEMP\n"
     ".5|NTC2|passive|GND\n"
     "D1|SMC|SS54\n.1|K|passive|SW\n.2|A|passive|GND\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+5V\n"
     "C1|C|10u\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+5V\n.2||passive|GND\n"
     "R1|R|10k\n.1||passive|+5V\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n"
     "R3|R|10k\n.1||passive|TEMP\n.2||passive|+5V\n"
     "U3|SO8|DRIVER\n.1|HO|output|G9\n.2|VS|passive|GND\n.3|VB|passive|+12V\n"
     ".90|PWM|input|PWM_IN\n.99|VCC|power_in|+12V\n"
     "Q3|SOT-23|N\n.1|G|input|G9\n.2|S|passive|GND\n.3|D|passive|LOAD\n"
     "J3|Conn|L\n.1||passive|LOAD\n"
     "J8|Conn|IN\n.1||passive|PWM\n"
     "C91|C|100n\n.1||passive|B\n.2||passive|SW\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "C99|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter L1;gate_driver U1;gate_driver U3;decoupling U1;?decoupling U3;"},
    {"module with two gates and pins without the names of a transistor",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\nQ1|MODULE|IGBT_HB\n.1|P|passive|HVDC\n.2|G1|input|HO\n"
     ".4|OUT|passive|SW\n.5|G2|input|LO\n.7|N|passive|SHN\n.8|T1|passive|TEMP\n"
     ".9|T2|passive|GND\nR1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\nC1|C|10u\n"
     ".1||passive|HVDC\n.2||passive|GND\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n",
     "?converter SHN;?converter SW;?gate_driver U1;?gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"half-bridge module with another name at its middle",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|SW\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\nR1|R|10\n.1||passive|HO\n.2||passive|G1\nR2|R|10\n"
     ".1||passive|LO\n.2||passive|G2\nQ1|ISOPLUS|DUAL\n.1|C1|passive|HVDC|0|0|1500|2000\n"
     ".2|G1|passive|G1|3000|0|1500|2000\n.3|MID|passive|SW|6000|0|1500|2000\n"
     ".4|G2|passive|G2|9000|0|1500|2000\n.5|E2|passive|GND|12000|0|1500|2000\nC1|C|10u\n"
     ".1||passive|HVDC\n.2||passive|GND\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n",
     "?converter SW;?gate_driver U1;?gate_driver U1;decoupling U1;"},
    {"half-bridge module with a switch pin and no return of a driver",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.6|VB|passive|VB\n.1|LO|output|LO\n"
     ".2|COM|power_in|GND\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n.12|LIN|input|LIN\n"
     "R1|R|10\n.1||passive|HO\n.2||passive|G1\n"
     "R2|R|10\n.1||passive|LO\n.2||passive|G2\n"
     "Q1|ISOPLUS|DUAL\n.1|C1|passive|HVDC|0|0|1500|2000\n.2|G1|passive|G1|3000|0|1500|2000\n"
     ".3|SW|passive|SW|6000|0|1500|2000\n.4|G2|passive|G2|9000|0|1500|2000\n"
     ".5|E2|passive|GND|12000|0|1500|2000\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n",
     "?converter SW;?gate_driver U1;?gate_driver U1;decoupling U1;"},
    {"transistor with a second source pin beside a shunt",
     "U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|OL\n"
     ".8|OUTH|output|G\n.6|IN+|input|PWM\n.90|PWM|input|PWM_IN\n"
     "Q1|Package_TO_SOT_THT:TO-247-4_Vertical|IMZ120R045M1\n.1|D|passive|DR\n"
     ".2|S|passive|SHN\n.3|S|passive|GND\n.4|G|input|G\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n"
     "J7|Conn|LOAD\n.1||passive|DR\n",
     "gate_driver U1;?sense_resistor R1;decoupling U1;"},
    {"half-bridge module with one source pin for the driver of its low transistor",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|VSR\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|KL\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "R5|R|10\n.1||passive|VSR\n.2||passive|SW\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|KL\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "Q1|MODULE|IGBT_HB\n.1|C1|passive|HVDC\n.2|G1|input|HO\n.3|E1/C2|passive|SW\n"
     ".4|G2|input|LO\n.5|E2|passive|SHN\n.6|KE2|passive|KL\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n",
     "converter SW;?gate_driver U1;gate_driver U1;?sense_resistor R1;?decoupling U1;"},
    {"half-bridge module with an open source pin for the driver of its high transistor",
     "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|VSR\n.6|VB|passive|VB\n"
     ".1|LO|output|LO\n.2|COM|power_in|KL\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n"
     ".12|LIN|input|LIN\n"
     "R5|R|10\n.1||passive|VSR\n.2||passive|SW\n"
     "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|HVDC\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|KL\n"
     "J1|Conn|M\n.1|P|passive|SW\n"
     "Q1|MODULE|IGBT_HB\n.1|C1|passive|HVDC\n.2|G1|input|HO\n.3|KE1|passive|\n"
     ".4|E1/C2|passive|SW\n.5|G2|input|LO\n.6|E2|passive|SHN\n.7|KE2|passive|KL\n"
     "J8|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n",
     "converter SW;?gate_driver U1;gate_driver U1;?sense_resistor R1;?decoupling U1;"},
    {"step-down converter with a transistor that detects its switch net",
     "U1|SO8|CTRL\n.1|HO|output|G1\n.2|SW|passive|SW\n.3|BST|passive|B\n.4|GND|power_in|GND\n"
     ".5|VCC|power_in|+12V\n.6|LO|output|G3\n.7|FB|input|FB\n"
     "Q1|PowerPAK|N\n.1|S|passive|SW\n.4|G|input|G1\n.5|D|passive|+12V\n"
     "Q2|SOT-23|2N7002\n.1|G|input|SW\n.2|S|passive|GND\n.3|D|passive|DET\n"
     "Q3|PowerPAK|N\n.1|S|passive|GND\n.4|G|input|G3\n.5|D|passive|SW\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\n"
     "C1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
     "R1|R|10k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n"
     "R3|R|10k\n.1||passive|DET\n.2||passive|+3V3\n"
     "C91|C|100n\n.1||passive|B\n.2||passive|SW\n",
     "converter U1;gate_driver U1;gate_driver U1;decoupling U1;"},
    {"step-down converter whose supply has no capacitor on the board",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+5V\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|PGATE|output|G\nQ1|SOT-23|P\n.1|G|input|G\n.2|S|passive|+24V\n.3|D|passive|SW\n"
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|GND\nL1|L|10u\n.1||passive|SW\n"
     ".2||passive|+3V3\nC1|C|22u\n.1||passive|+3V3\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+5V\n.2||passive|GND\nR1|R|10k\n.1||passive|+3V3\n.2||passive|FB\n"
     "J1|Conn|IN\n.1||passive|+24V\n",
     "?converter L1;?gate_driver U1;decoupling U1;"},
    {"isolated supply module with one known ground",
     "U1|MODULE_DIP|Isolated_DCDC\n.1|+VIN|power_in|VINP|0|0\n.2|-VIN|power_in|VINN|0|5080\n"
     ".3|-VO|power_in|GND|10000|5080\n.4|+VO|power_out|+5V|10000|0\nC1|C_0805|10u\n"
     ".1||passive|VINP\n.2||passive|VINN\nC2|C_0805|10u\n.1||passive|+5V\n"
     ".2||passive|GND\n",
     "isolation U1;"},
    {"step-up converter with one diode of a part with two numbered diodes",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G|input|G\n.2|S|passive|GND\n.3|D|passive|SW\n"
     "D1|SOT-363|DIODES\n.1|A1|passive|SW\n.6|K1|passive|+12V\n.3|A2|passive|VX\n"
     ".4|K2|passive|VY\nL1|L|10u\n.1||passive|+3V3\n.2||passive|SW\nC1|C|10u\n"
     ".1||passive|+3V3\n.2||passive|GND\nC2|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "R9|R|10k\n.1||passive|VX\n.2||passive|VY\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"step-up converter with two names for the source pins of its transistor",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G|input|G\n.2|S1|passive|GND\n.3|D|passive|SW\n"
     ".4|S2|passive|GND\n.5|S1|passive|GND\nD1|D_SMA|SS34\n.2|A|passive|SW\n"
     ".1|K|passive|+12V\nL1|L|10u\n.1||passive|+3V3\n.2||passive|SW\nC1|C|10u\n"
     ".1||passive|+3V3\n.2||passive|GND\nC2|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"a dual diode with a common cathode and numbers in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|CDBA\n.1|A1|passive|SW\n.2|A2|passive|VBUS\n.3|K|passive|VOUT\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode with a common cathode and the other pin order in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|CDBA\n.1|K|passive|VOUT\n.2|A2|passive|VBUS\n.3|A1|passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode BAT54C without pin names in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|BAT54C\n.1||passive|SW\n.2||passive|VBUS\n.3||passive|VOUT\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode BAV99 as a clamp and an output diode of a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|BAV99\n.1||passive|GND\n.2||passive|VOUT\n.3||passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode BAV99 with the wrong names of its symbol",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|BAV99\n.1|K|passive|GND\n.2|A|passive|VOUT\n.3|K|passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode with a common anode at the switch net of a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|CA\n.1|K1|passive|VOUT\n.2|K2|passive|VBUS\n.3|A|passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"a dual diode with a common anode whose cathodes have one net",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|CA\n.1|K|passive|VOUT\n.2|K|passive|VOUT\n.3|A|passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"two separate diodes in one part of a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|SEP\n.1|A1|passive|SW\n.2|K1|passive|VOUT\n.3|A2|passive|VBUS\n"
     ".4|K2|passive|+3V3\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"two separate diodes with other pairs in one part of a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|SEP\n.1|A1|passive|SW\n.2|K1|passive|VBUS\n.3|A2|passive|SW\n"
     ".4|K2|passive|VOUT\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"two ideal diodes with one bus and automatic names are not gate drivers",
     "U1|TSSOP|LM5050-1\n.1|VS|power_in|VSYS\n.2|GND|power_in|GND\n.3|OFF|input|OFF\n"
     ".4|IN|input|Net-(BT1-+)\n.5|GATE|output|G1\n.6|OUT|input|VSYS\n"
     "Q1|SO8|NMOS\n.4|G|input|G1\n.1|S|passive|Net-(BT1-+)\n.5|D|passive|VSYS\n"
     "U2|TSSOP|LM5050-1\n.1|VS|power_in|VSYS\n.2|GND|power_in|GND\n.3|OFF|input|OFF\n"
     ".4|IN|input|Net-(J3-Pin_1)\n.5|GATE|output|G2\n.6|OUT|input|VSYS\n"
     "Q2|SO8|NMOS\n.4|G|input|G2\n.1|S|passive|Net-(J3-Pin_1)\n.5|D|passive|VSYS\n"
     "J3|Conn|IN2\n.1||passive|Net-(J3-Pin_1)\n.2||passive|OFF\n"
     "J2|Conn|SYS\n.1||passive|VSYS\n.2||passive|GND\n"
     "J1|Conn|BAT\n.1||passive|Net-(BT1-+)\n.2||passive|GND\n",
     "?decoupling U1;?decoupling U2;"},
    {"a crystal at an IC whose pins do not have the names of an oscillator",
     "U1|QFP|X100\n.1|GND|power_in|GND\n.5|P1|bidirectional|XA\n.6|P2|bidirectional|XB\n"
     "Y1|Crystal:Crystal_SMD_3225-4Pin|16MHz\n.1|1|passive|XA\n.2|2|passive|GND\n"
     ".3|3|passive|XB\n.4|4|passive|GND\n"
     "C1|C|12p\n.1||passive|XA\n.2||passive|GND\n"
     "C2|C|12p\n.1||passive|XB\n.2||passive|GND\n",
     "crystal Y1;"},
    {"amplifier with a nearer capacitor to another ground",
     "U1|SOT-23-5|MCP6001|s1|0|0|0\n.1|OUT|output|OUT\n.2|V-|power_in|AGND\n.3|+|input|INP\n"
     ".4|-|input|OUT\n.5|V+|power_in|+5V\n"
     "J1|Conn|P\n.1|1|passive|+5V\n.2|2|passive|GND\n.3|3|passive|GND\n.4|4|passive|AGND\n"
     "C1|C|100n|s1|9000|0|0\n.1||passive|+5V\n.2||passive|AGND\n"
     "C2|C|100n|s1|1000|0|0\n.1||passive|+5V\n.2||passive|GND\n",
     "decoupling U1;"},
    {"converter from analog to digital with one supply and two grounds",
     "U1|SOIC-8|ADC0001|s1|0|0|0\n.1|AVDD|power_in|+3V3\n.2|DVDD|power_in|+3V3\n.3|AGND|power_in|AGND\n"
     ".4|DGND|power_in|GND\n.5|SDO|output|SD\n"
     "C1|C|100n|s1|1000|0|0\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|100n|s1|9000|0|0\n.1||passive|+3V3\n.2||passive|AGND\n",
     "decoupling U1;"},
    {"step-down converter with a nearer capacitor to the analog ground",
     "U1|SOT-23|BUCK|s1|0|0|0\n.1|SW|output|SW\n.2|PGND|power_in|PGND\n.3|FB|input|FB\n.4|AGND|power_in|GND\n"
     ".5|VIN|power_in|+12V\n.6|EN|input|+12V\n"
     "L1|L|10u|s1|3000|0|0\n.1||passive|SW\n.2||passive|+3V3\n"
     "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|33k\n.1||passive|+3V3\n.2||passive|FB\n"
     "C4|C|22u|s1|5000|0|0\n.1||passive|+3V3\n.2||passive|PGND\n"
     "C1|C|10u|s1|1000|0|0\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|10u|s1|9000|0|0\n.1||passive|+12V\n.2||passive|PGND\n",
     "converter U1;?decoupling U1;"},
    {"step-up converter with two grounds at its output",
     "U1|SOT-23|BOOST|s1|0|0|0\n.1|SW|output|SW\n.2|PGND|power_in|PGND\n.3|FB|input|FB\n.4|AGND|power_in|GND\n"
     ".5|VIN|power_in|+3V3\n"
     "D1|D_SMA|SS34|s1|3000|0|0\n.1|K|passive|+12V\n.2|A|passive|SW\n"
     "L1|L|10u|s1|5000|0|0\n.1||passive|+3V3\n.2||passive|SW\n"
     "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|100k\n.1||passive|+12V\n.2||passive|FB\n"
     "C1|C|10u|s1|3000|1000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|10u|s1|9000|9000|0\n.1||passive|+12V\n.2||passive|PGND\n"
     "C3|C|10u|s1|1000|9000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"half bridge with a sense resistor between two grounds",
     "U1|SOIC-8|DRV0101\n.1|VCC|power_in|+15V\n.2|HIN|input|H\n.3|LIN|input|L\n"
     ".4|COM|power_in|PGND\n.5|LO|output|LG\n.6|VS|passive|SW\n.7|HO|output|HG\n.8|VB|passive|VB\n"
     "Q1|SO8|N\n.4|G|input|HG\n.5|D|passive|+24V\n.1|S|passive|SW\n"
     "Q2|SO8|N\n.4|G|input|LG\n.5|D|passive|SW\n.1|S|passive|PGND\n"
     "R9|R_2512|5m\n.1||passive|PGND\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+24V\n.2||passive|GND\nC2|C|1u\n.1||passive|+15V\n.2||passive|PGND\n"
     "C3|C|100n\n.1||passive|VB\n.2||passive|SW\nC4|C|10u\n.1||passive|+24V\n.2||passive|AGND\n"
     "J1|CONN|M\n.1||passive|SW\nJ8|Conn|IN\n.1||passive|H\n.2||passive|L\n",
     "converter SW;gate_driver U1;gate_driver U1;?sense_resistor R9;decoupling U1;"},
    {"crystal whose clock another IC also uses",
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "U2|QFP|LOGIC\n.1|GND|power_in|GND\n.7|CLK0|input|XB\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz\n.1|1|passive|XA\n.2|2|passive|XB\n"
     "C1|C|12p\n.1||passive|XA\n.2||passive|GND\nC2|C|12p\n.1||passive|XB\n.2||passive|GND\n",
     "crystal Y1;"},
    {"crystal with its load capacitors on two grounds",
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.2|VSSA|power_in|AGND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz\n.1|1|passive|XA\n.2|2|passive|XB\n"
     "C1|C|12p\n.1||passive|XA\n.2||passive|AGND\nC2|C|12p\n.1||passive|XB\n.2||passive|GND\n",
     "crystal Y1;?isolation U1;"},
    {"oscillator behind a series resistor",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz\n.2|GND|power_in|GND\n.3|OUT|output|OSC_A\n.4|VDD|power_in|+3V3\n"
     "R1|R|22R\n.1||passive|OSC_A\n.2||passive|REFCLK\n"
     "U1|BGA|FPGA\n.1|GND|power_in|GND\n.5|IO_1|bidirectional|REFCLK\n",
     "crystal X1;clock REFCLK;"},
    {"clock between two parts without a common ground",
     "U1|QFP|CODEC\n.1|AGND|power_in|AGND\n.2|DGND|power_in|GND\n.5|BCLK|output|BCLK\n"
     "J1|Conn|CONN\n.1|1|passive|BCLK\n.2|2|passive|EARTH\n",
     "clock BCLK;"},
    {"two outputs for one gate, one without a known supply",
     "U1|SOIC-16|DRV0002\n.1|OUTA|output|GA\n.2|OUTB|output|GB\n.3|GND|power_in|GND\n.4|VDDA|power_in|+12V\n.5|VDDB|passive|\n"
     ".6|INA|input|IA\n.7|INB|input|IA\n"
     "R1|R|2R2\n.1||passive|GA\n.2||passive|G\nR2|R|4R7\n.1||passive|GB\n.2||passive|G\n"
     "Q1|SO8|N\n.1|G|input|G\n.2|S|passive|GND\n.3|D|passive|LOAD\n"
     "J1|Conn|X\n.1||passive|LOAD\n.2||passive|IA\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "gate_driver U1;decoupling U1;"},
    {"pair whose two ends have no common ground",
     "U1|QFP|MCU\n.1|GND|power_in|GND\n.5|USB_DP|bidirectional|USB_D+\n.6|USB_DM|bidirectional|USB_D-\n"
     "R1|R|22R\n.1||passive|USB_D+\n.2||passive|BUS_D+\nR2|R|22R\n.1||passive|USB_D-\n.2||passive|BUS_D-\n"
     "J1|Conn|USB\n.1|D+|bidirectional|BUS_D+\n.2|D-|bidirectional|BUS_D-\n.3|GND|power_in|EARTH\n.4|GND|power_in|EARTH\n",
     "pair BUS_D+;"},
    {"clock between two parts with two common grounds",
     "U1|QFP|CODEC\n.1|AGND|power_in|AGND\n.2|DGND|power_in|GND\n.5|BCLK|output|BCLK\n"
     "U2|QFP|MCU\n.1|VSS|power_in|GND\n.2|VSS|power_in|AGND\n.5|IO|input|BCLK\n",
     "clock BCLK;"},
    {"clock between two parts without a ground beside two grounds",
     "U1|QFP|CODEC\n.5|BCLK|output|BCLK\n"
     "U2|QFP|MCU\n.5|IO|input|BCLK\n"
     "J1|Conn|P\n.1||passive|GND\n.2||passive|GND\n.3||passive|AGND\n.4||passive|AGND\n",
     "clock BCLK;"},
    {"crystal without load capacitors beside an IC with another ground",
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "U2|QFP|LOGIC\n.1|GND|power_in|EARTH\n.2|GND|power_in|EARTH\n.7|CLK0|input|XB\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz\n.1|1|passive|XA\n.2|2|passive|XB\n",
     "crystal Y1;"},
    {"crystal with two load capacitors on one net and two grounds",
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz\n.1|1|passive|XA\n.2|2|passive|XB\n"
     "C1|C|12p\n.1||passive|XA\n.2||passive|GND\nC2|C|12p\n.1||passive|XB\n.2||passive|GND\nC3|C|2p\n.1||passive|XB\n.2||passive|EARTH\n"
     "J1|Conn|P\n.1||passive|EARTH\n",
     "crystal Y1;"},
    {"gate driver with an amplifier output at the same gate",
     "U1|SOIC-16|DRV0003\n.1|LO|output|GA\n.2|OUT|output|GB\n.3|GND|power_in|GND\n.4|VCC|power_in|+12V\n.5|LIN|input|IA\n.6|IN+|input|IP\n.7|IN-|input|IM\n"
     "R1|R|2R2\n.1||passive|GA\n.2||passive|G\nR2|R|4R7\n.1||passive|GB\n.2||passive|G\n"
     "Q1|SO8|N\n.1|G|input|G\n.2|S|passive|GND\n.3|D|passive|LOAD\n"
     "J1|Conn|X\n.1||passive|LOAD\n.2||passive|IA\n.3||passive|IP\n.4||passive|IM\n"
     "C1|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "gate_driver U1;decoupling U1;"},
    {"clock of an oscillator with one ground at an IC with two",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz\n.2|GND|power_in|GND\n.3|OUT|output|CLK25\n.4|VDD|power_in|+3V3\n"
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.2|VSSA|power_in|AGND\n.5|IO|input|CLK25\n"
     "J1|Conn|P\n.1||passive|AGND\n",
     "crystal X1;"},
    {"step-down converter with an FB pin for the compensation",
     "U1|Package_SO:HSOP-8|BD9778F\n.1|VIN|power_in|+12V\n.2|SW|output|SW\n"
     ".3|FB|passive|Net-(U1-FB)\n.4|INV|input|INV\n.5|EN|passive|+12V\n.6|RT|passive|RT\n"
     ".7|GND|power_in|GND\n.8|PVIN|power_in|+12V\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|GND\nL1|L|22u\n.1||passive|SW\n.2||passive|+5V\n"
     "C2|C|47u\n.1||passive|+5V\n.2||passive|GND\nR1|R|40k\n.1||passive|+5V\n.2||passive|INV\n"
     "R2|R|10k\n.1||passive|INV\n.2||passive|GND\nR3|R|10k\n.1||passive|Net-(U1-FB)\n.2||passive|RC\n"
     "C3|C|4n7\n.1||passive|RC\n.2||passive|INV\nR4|R|100k\n.1||passive|RT\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down converter with an FB pin for the compensation, with its other pin first",
     "U1|Package_SO:HSOP-8|BD9778F\n.1|VIN|power_in|+12V\n.2|SW|output|SW\n.4|INV|input|INV\n"
     ".3|FB|passive|Net-(U1-FB)\n.5|EN|passive|+12V\n.6|RT|passive|RT\n.7|GND|power_in|GND\n"
     ".8|PVIN|power_in|+12V\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\nD1|D_SMA|SS34\n"
     ".1|K|passive|SW\n.2|A|passive|GND\nL1|L|22u\n.1||passive|SW\n.2||passive|+5V\nC2|C|47u\n"
     ".1||passive|+5V\n.2||passive|GND\nR1|R|40k\n.1||passive|+5V\n.2||passive|INV\nR2|R|10k\n"
     ".1||passive|INV\n.2||passive|GND\nR3|R|10k\n.1||passive|Net-(U1-FB)\n.2||passive|RC\nC3|C|4n7\n"
     ".1||passive|RC\n.2||passive|INV\nR4|R|100k\n.1||passive|RT\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down converter whose output pin reads the output, not its FB pin",
     "U1|Package_TO_SOT_SMD:SOT-23-6|STEPDOWN\n.1|VIN|power_in|+12V\n.2|SW|output|SW\n"
     ".3|FB|input|MODE\n.4|VOUT|power_out|+5V\n.7|GND|power_in|GND\nC1|C|10u\n.1||passive|+12V\n"
     ".2||passive|GND\nL1|L|22u\n.1||passive|SW\n.2||passive|+5V\nC2|C|47u\n.1||passive|+5V\n"
     ".2||passive|GND\nR1|R|10k\n.1||passive|MODE\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down converter with two feedback pins that fit equally",
     "U1|Package_SO:HSOP-8|BD9778F\n.1|VIN|power_in|+12V\n.2|SW|output|SW\n.3|FB|input|FBA\n"
     ".4|INV|input|INV\n.5|EN|passive|+12V\n.6|RT|passive|RT\n.7|GND|power_in|GND\n"
     ".8|PVIN|power_in|+12V\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\nD1|D_SMA|SS34\n"
     ".1|K|passive|SW\n.2|A|passive|GND\nL1|L|22u\n.1||passive|SW\n.2||passive|+5V\nC2|C|47u\n"
     ".1||passive|+5V\n.2||passive|GND\nR1|R|40k\n.1||passive|+5V\n.2||passive|INV\nR2|R|10k\n"
     ".1||passive|INV\n.2||passive|GND\nR5|R|40k\n.1||passive|+5V\n.2||passive|FBA\nR6|R|10k\n"
     ".1||passive|FBA\n.2||passive|GND\nR4|R|100k\n.1||passive|RT\n.2||passive|GND\n",
     "converter U1;decoupling U1;"},
    {"step-down controller whose limit pin reads the input and whose divider has two upper resistors",
     "U1|MSOP-8|LM25085MM\n.1|ADJ|input|ADJ\n.2|RT|input|RT\n.3|FB|input|FB\n"
     ".4|GND|power_in|GND\n.5|ISEN|input|SNS\n.6|PGATE|output|G\n.7|VCC|power_out|VCC\n"
     ".8|VIN|power_in|+12V\nC5|C|470n\n.1||passive|+12V\n.2||passive|VCC\n"
     "R4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR5|R|100\n.1||passive|SNS\n.2||passive|SHN\n"
     "R6|R|120k\n.1||passive|RT\n.2||passive|SW\n"
     "Q1|MLP-6|FDFMA2P853\n.1|A|passive|GND\n.2|NC|no_connect|\n.3|D|passive|SW\n.4|S|passive|SHN\n"
     ".5|G|input|G\n.6|K|passive|SW\nR1|R_2512|50m\n.1||passive|SHN\n.2||passive|+12V\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
     "R2|R|10k\n.1||passive|MID\n.2||passive|FB\nR7|R|10k\n.1||passive|+3V3\n.2||passive|MID\n"
     "R3|R|4k7\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;?gate_driver U1;sense_resistor R1;?decoupling U1;decoupling U1;"},
    {"step-down controller whose limit pin reads the input and whose divider starts behind a ferrite bead",
     "U1|MSOP-8|LM25085MM\n.1|ADJ|input|ADJ\n.2|RT|input|RT\n.3|FB|input|FB\n"
     ".4|GND|power_in|GND\n.5|ISEN|input|SNS\n.6|PGATE|output|G\n.7|VCC|power_out|VCC\n"
     ".8|VIN|power_in|+12V\nC5|C|470n\n.1||passive|+12V\n.2||passive|VCC\n"
     "R4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR5|R|100\n.1||passive|SNS\n.2||passive|SHN\n"
     "R6|R|120k\n.1||passive|RT\n.2||passive|SW\n"
     "Q1|MLP-6|FDFMA2P853\n.1|A|passive|GND\n.2|NC|no_connect|\n.3|D|passive|SW\n.4|S|passive|SHN\n"
     ".5|G|input|G\n.6|K|passive|SW\nR1|R_2512|50m\n.1||passive|SHN\n.2||passive|+12V\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
     "R2|R|10k\n.1||passive|MID\n.2||passive|FB\nFB1|L_0805|600R@100MHz\n.1||passive|+3V3\n.2||passive|MID\n"
     "R3|R|4k7\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;?gate_driver U1;sense_resistor R1;?decoupling U1;decoupling U1;"},
    {"step-down controller whose limit pin reads the input and whose FB pin reads the output",
     "U1|MSOP-8|LM25085MM\n.1|ADJ|input|ADJ\n.2|RT|input|RT\n.3|FB|input|FB\n"
     ".4|GND|power_in|GND\n.5|ISEN|input|SNS\n.6|PGATE|output|G\n.7|VCC|power_out|VCC\n"
     ".8|VIN|power_in|+12V\nC5|C|470n\n.1||passive|+12V\n.2||passive|VCC\n"
     "R4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR5|R|100\n.1||passive|SNS\n.2||passive|SHN\n"
     "R6|R|120k\n.1||passive|RT\n.2||passive|SW\n"
     "Q1|MLP-6|FDFMA2P853\n.1|A|passive|GND\n.2|NC|no_connect|\n.3|D|passive|SW\n.4|S|passive|SHN\n"
     ".5|G|input|G\n.6|K|passive|SW\nR1|R_2512|50m\n.1||passive|SHN\n.2||passive|+12V\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
     "R2|R|10k\n.1||passive|+3V3\n.2||passive|FB\n"
     "R3|R|4k7\n.1||passive|FB\n.2||passive|GND\n",
     "converter L1;?gate_driver U1;sense_resistor R1;?decoupling U1;decoupling U1;"},
    {"inverting controller with a P transistor whose limit pin reads the input",
     "U1|SOIC-8|LM5085\n.1|ADJ|input|ADJ\n.3|FB|input|FB\n.4|GND|power_in|GND\n.6|PGATE|output|G\n"
     ".8|VIN|power_in|+12V\nQ1|SO8|PMOS\n.1|S|passive|+12V\n.4|G|input|G\n.5|D|passive|SW\n"
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|-5V\nL1|L|10u\n.1||passive|SW\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\nC2|C|10u\n.1||passive|-5V\n"
     ".2||passive|GND\nR4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR3|R|10k\n.1||passive|FB\n"
     ".2||passive|GND\nR2|R|10k\n.1||passive|-5V\n.2||passive|FB\n",
     "converter L1;gate_driver U1;decoupling U1;"},
    {"inverting controller with a P transistor whose limit pin reads the input and whose divider has two upper resistors",
     "U1|SOIC-8|LM5085\n.1|ADJ|input|ADJ\n.3|FB|input|FB\n.4|GND|power_in|GND\n.6|PGATE|output|G\n"
     ".8|VIN|power_in|+12V\nQ1|SO8|PMOS\n.1|S|passive|+12V\n.4|G|input|G\n.5|D|passive|SW\n"
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|-5V\nL1|L|10u\n.1||passive|SW\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\nC2|C|10u\n.1||passive|-5V\n"
     ".2||passive|GND\nR4|R|24k\n.1||passive|ADJ\n.2||passive|+12V\nR3|R|10k\n.1||passive|FB\n"
     ".2||passive|GND\nR2|R|10k\n.1||passive|MID\n.2||passive|FB\nR7|R|10k\n.1||passive|MID\n"
     ".2||passive|-5V\n",
     "converter L1;gate_driver U1;decoupling U1;"}
};
const unsigned recognise_circuit_count = sizeof recognise_circuits / sizeof recognise_circuits[0];

const RecogniseCase recognise_decoys[] = {
    {"a switched supply with a capacitor and an IC with a pin SW is not a half bridge",
     "U1|DFN-8|CHARGER\n.1|VIN|power_in|+5V\n.2|SW|passive|LOADV\n.3|GND|power_in|GND\n"
     "Q1|SOT-23|PMOS\n.1|G|input|GA\n.2|S|passive|+5V\n.3|D|passive|LOADV\n"
     "Q2|SOT-23|NMOS\n.1|G|input|GB\n.2|S|passive|GND\n.3|D|passive|LOADV\nU2|LQFP|MCU\n"
     ".1|VDD|power_in|+5V\n.2|VSS|power_in|GND\n.3|PA1|bidirectional|GA\n"
     ".4|PA2|bidirectional|GB\nC1|C|1u\n.1||passive|LOADV\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+5V\n.2||passive|GND\nJ1|Conn|X\n.1||passive|LOADV\n",
     "decoupling U1;decoupling U2;"},
    {"a dual transistor without channel names does not show the source of a gate",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n" ".3|LO|output|GL1\n.4|COM|power_in|GND\n"
     "Q1|Package_TO_SOT_SMD:TSOT-26|DUAL|s1|6000|0|0\n" ".1|G|input|GL1\n.5|S|passive|GND\n.6|D|passive|LOAD1\n.2|S|passive|VX\n.3|G|input|GP\n.4|D|passive|LOAD2\n",
     "?gate_driver U1;"},
    {"a large pad at the limit of the coordinates is not between the other pads",
     "U1|Package_X:MODULE|CHIP0010|s1|0|0|0\n" ".1|A1|input|N1|2146000|1460\n.2|A2|input|N2|2146000|1480\n"
     ".3|A3|input|N3|2146000|1520\n.4|A4|input|N4|2146000|1540\n.5|TAB|passive|N5|2147400|1500|3000|3000\n",
     ""},
    {"a pin without a name and an inductor is only a possible converter",
     "U1|Package_SO:SOIC-8|CHIP0009|s1|0|0|0\n" ".1||output|SW1\n.4|GND|power_in|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n",
     "?converter L1;"},
    {"a pin with an unknown name and a diode is only a possible converter",
     "U1|Package_SO:SOIC-8|CHIP0009|s1|0|0|0\n" ".1|QX|output|SW1\n.4|GND|power_in|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SW1\n.2|A|passive|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SW1\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n",
     "?converter L1;"},
    {"two amplifiers at one supply do not show which pin is correct",
     "U1|Package_SO:VSSOP-8|INA0002|s1|0|0|0\n" ".2|-|input|OUT1\n.3|+|input|V24\n.5|+|input|V24\n.6|-|input|OUT2\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|V24\n.2||passive|OUT1\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|V24\n.2||passive|OUT2\n",
     "?sense_resistor R1;?sense_resistor R2;"},
    {"a filter at the output of a linear regulator is not a converter",
     "U1|Package_TO_SOT_SMD:SOT-23-5|LDO0001|s1|0|0|0\n" ".1|VIN|power_in|+5V\n.2|GND|power_in|GND\n.5|OUT|power_out|VLDO\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|VLDO\n.2||passive|+3V3\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n",
     "decoupling U1;"},
    {"an oscillator that goes only to a connector is not complete",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz|s1|8000|0|0\n" ".2|GND|power_in|GND\n.3|OUT|output|MOUT\n.4|VDD|power_in|+3V3\n"
     "J1|Connector:Conn|OUT|s1|9000|0|0\n" ".1|1|passive|MOUT\n.2|2|passive|GND\n",
     "?crystal X1;"},
    {"an LC filter in a supply is not a converter",
     "L1|Inductor_SMD:L_1210|10u|s1|0|0|0\n.1||passive|+5V\n.2||passive|+5VA\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|3000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|3000|3000|0\n.1||passive|+5VA\n.2||passive|GND\n", ""},
    {"a linear regulator is not a converter",
     "U1|Package_TO_SOT_SMD:SOT-223|AMS1117|s1|0|0|0\n"
     ".1|GND|power_in|GND\n.2|VO|power_out|+3V3\n.3|VI|power_in|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|3000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|3000|3000|0\n.1||passive|+3V3\n.2||passive|GND\n",
     "decoupling U1;"},
    {"the inductor of an antenna match is not a converter",
     "U1|RF_Module:QFN-16|RADIO|s1|0|0|0\n.1|RF|passive|RF1\n.2|GND|power_in|GND\n"
     "L1|Inductor_SMD:L_0402|3n9|s1|3000|0|0\n.1||passive|RF1\n.2||passive|RF2\n"
     "C1|Capacitor_SMD:C_0402|1p|s1|5000|0|0\n.1||passive|RF2\n.2||passive|GND\n", ""},
    {"a load switch with a discharge transistor on its gate is not a half bridge",
     "Q1|Package_SO:PowerPAK|PMOS|s1|0|0|0\n.1|S|passive|+5V\n.4|G|input|GP\n.5|D|passive|+5V_SW\n"
     "Q2|Package_TO_SOT_SMD:SOT-23|NMOS|s1|0|5000|0\n.1|G|input|ON\n.2|S|passive|GND\n.3|D|passive|GP\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|5000|0|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|7000|0|0\n.1||passive|+5V_SW\n.2||passive|GND\n", ""},
    {"a load switch with its driver in one dual transistor is not a half bridge",
     "Q1|Package_TO_SOT_SMD:SOT-563|DUAL|s1|0|0|0\n.1|S1|passive|GND\n.2|G1|input|ON\n.3|D2|passive|OUT5\n"
     ".4|S2|passive|+5V\n.5|G2|input|GP\n.6|D1|passive|GP\n"
     "R1|Resistor_SMD:R_0402|10k|s1|2000|0|0\n.1||passive|+5V\n.2||passive|GP\n"
     "D1|Diode_SMD:D_SOD-523|RB0521|s1|4000|0|0\n.1|K|passive|VCONN\n.2|A|passive|OUT5\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|5000|0|0\n.1||passive|+5V\n.2||passive|GND\n", ""},
    {"a relay driver is not a gate driver",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.5|PB0|bidirectional|RELAY\n"
     "Q1|Package_TO_SOT_SMD:SOT-23|2N7002|s1|5000|0|0\n.1|G|input|RELAY\n.2|S|passive|GND\n.3|D|passive|COIL\n"
     "K1|Relay_THT:Relay|G5V|s1|9000|0|0\n.1||passive|COIL\n.2||passive|+5V\n", ""},
    {"an ideal diode controller is not a gate driver",
     "U1|Package_TO_SOT_SMD:SOT-23-6|IDEAL|s1|0|0|0\n.1|IN|input|VBAT\n.5|GATE|output|G1\n"
     "Q1|Package_SO:PowerPAK|PMOS|s1|5000|0|0\n.1|S|passive|VCC\n.4|G|input|G1\n.5|D|passive|VBAT\n",
     "?decoupling U1;"},
    {"a jumper of 0 ohm is not a sense resistor",
     "R1|Resistor_SMD:R_0402|0|s1|0|0|0\n.1||passive|A1\n.2||passive|A2\n"
     "R2|Resistor_SMD:R_0402|0R|s1|3000|0|0\n.1||passive|A2\n.2||passive|A3\n", ""},
    {"the package in a value is not a resistance",
     "R1|Resistor_SMD:R_1206|R1206_10K_1%|s1|0|0|0\n.1||passive|A1\n.2||passive|A2\n", ""},
    {"a small resistor without an amplifier is only possible",
     "R1|Resistor_SMD:R_2512|0R05|s1|0|0|0\n.1||passive|A1\n.2||passive|A2\n"
     "J1|Connector:Conn_01x02|X|s1|9000|0|0\n.1|1|passive|A1\n.2|2|passive|A2\n", "?sense_resistor R1;"},
    {"the shield pads of a connector are not a thermal pad",
     "J1|Connector_USB:USB_Micro-B|USB|s1|0|0|0\n"
     ".1|1|passive|A|-1300|0|400|1300\n.2|2|passive|B|-650|0|400|1300\n.3|3|passive|C|0|0|400|1300\n"
     ".6|SH|passive|GND|-2000|3000|3000|3000\n", ""},
    {"a filter without a frequency is not a crystal",
     "FL1|Filter:SAW-4|SAW|s1|0|0|0\n.1|IN|passive|RF1\n.2|GND|passive|GND\n.3|OUT|passive|RF2\n", ""},
    {"a serial flash with four data lines is not a memory lane",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n"
     ".1|IO0|bidirectional|DQ0\n.2|IO1|bidirectional|DQ1\n.3|IO2|bidirectional|DQ2\n.4|IO3|bidirectional|DQ3\n"
     "U2|Package_SO:SOIC-8|FLASH|s1|9000|0|0\n"
     ".5|DQ0|bidirectional|DQ0\n.2|DQ1|bidirectional|DQ1\n.3|DQ2|bidirectional|DQ2\n"
     ".7|HOLD/RESET/DQ3|bidirectional|DQ3\n", ""},
    {"the inputs of an amplifier are not a pair",
     "U1|Package_SO:SOIC-8|OPA|s1|0|0|0\n.1|OUT|output|OUT1\n.2|IN-|input|FB1\n.3|IN+|input|SIG\n"
     "J1|Connector:Conn_01x02|IN|s1|9000|0|0\n.1|1|passive|SIG\n.2|2|passive|FB1\n", ""},
    {"two supplies of opposite sign are not a pair",
     "U1|Package_SO:SOIC-8|OPA|s1|0|0|0\n.8|V+|power_in|+12V\n.4|V-|power_in|-12V\n"
     "J1|Connector:Conn_01x02|PWR|s1|9000|0|0\n.1|1|passive|+12V\n.2|2|passive|-12V\n",
     "?decoupling U1;?decoupling U1;"},
    {"an enable and a request are not clocks",
     "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.1|PA0|output|CLK_EN\n.2|PA1|output|PCIE.CLKREQ\n"
     ".3|SWCLK|input|SWCLK\n.4|PA2|output|WR_CLK.SPI_MOSI\n.5|CLK|output|I2C1.SCL\n"
     "U2|Package_SO:SOIC-8|CHIP|s1|9000|0|0\n.1|A|input|CLK_EN\n.2|B|output|PCIE.CLKREQ\n"
     ".3|C|input|SWCLK\n.4|D|input|WR_CLK.SPI_MOSI\n.5|E|input|I2C1.SCL\n", ""},
    {"an LED and a rectifier are not protection parts",
     "J1|Connector:Conn_01x02|IN|s1|0|0|0\n.1|1|passive|SIG\n.2|2|passive|GND\n"
     "D1|LED_SMD:LED_0603|RED|s1|5000|0|0\n.1|K|passive|GND\n.2|A|passive|SIG\n"
     "D2|Diode_SMD:D_SMA|SS34|s1|7000|0|0\n.1|K|passive|SIG\n.2|A|passive|GND\n",
     "?protection D2;"},
    {"a driver chip with one ground is not an isolation part",
     "U1|Package_SO:SOIC-8W|DRV|s1|0|0|0\n"
     ".1|IN1|input|A1|-4700|-1905\n.2|IN2|input|A2|-4700|-635\n.3|IN3|input|A3|-4700|635\n"
     ".4|GND|power_in|GND|-4700|1905\n.5|GND|power_in|GND|4700|1905\n.6|OUT3|output|B3|4700|635\n"
     ".7|OUT2|output|B2|4700|-635\n.8|OUT1|output|B1|4700|-1905\n", ""},
    {"a converter with two grounds that a resistor joins is not isolated",
     "U1|Package_SO:SOIC-8W|ISO0008|s1|0|0|0\n"
     ".1|INA|input|TX|-4700|-635\n.2|GND1|power_in|GND|-4700|1905\n"
     ".3|GND2|power_in|GNDA|4700|1905\n.4|OUTA|output|TXI|4700|-635\n"
     "R1|Resistor_SMD:R_0402|0|s1|0|5000|0\n.1||passive|GND\n.2||passive|GNDA\n",
     "?isolation U1;"},
    {"a hot-swap controller is not a gate driver",
     "U1|Package_SO:MSOP-10|HOTSWAP|s1|0|0|0\n.1|SENSE|input|Net-(Q1-D)\n.2|VIN|power_in|+48V\n"
     ".5|GND|power_in|GND\n.9|OUT|passive|VOUT1\n.10|GATE|output|Net-(Q1-G)\n"
     "Q1|Package_TO_SOT_SMD:TO-252|NMOS|s1|8000|0|0\n.1|G|input|Net-(Q1-G)\n.2|D|passive|Net-(Q1-D)\n"
     ".3|S|passive|VOUT1\n"
     "R1|Resistor_SMD:R_2512|5m|s1|4000|0|0\n.1||passive|+48V\n.2||passive|Net-(Q1-D)\n"
     "C1|Capacitor_THT:CP|220u|s1|12000|0|0\n.1||passive|VOUT1\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|1u|s1|0|5000|0\n.1||passive|+48V\n.2||passive|GND\n",
     "sense_resistor R1;decoupling U1;"},
    {"a debug line on a pin with a clock function is not a clock",
     "U1|Package_SO:SOIC-14|MCU|s1|0|0|0\n.10|ICSPDAT/SCK/SCL/RC0|bidirectional|ICSPDAT\n.14|VSS|power_in|GND\n"
     "J1|Connector:Conn_01x02|PROG|s1|9000|0|0\n.1|1|passive|ICSPDAT\n.2|2|passive|GND\n",
     ""},
    {"a resistor of 1 k at an amplifier is not a sense resistor",
     "U1|Package_TO_SOT_SMD:SOT-23-5|OPAMP|s1|0|0|0\n.1|OUT|output|AOUT\n.2|V-|power_in|GND\n.3|+|input|AIN\n"
     ".4|-|input|AFB\n"
     "R1|Resistor_SMD:R_0402|1 k|s1|5000|0|0\n.1||passive|AFB\n.2||passive|GND\n"
     "R2|Resistor_SMD:R_0402|10 k|s1|5000|2000|0\n.1||passive|AOUT\n.2||passive|AFB\n",
     ""},
    {"a varistor without a ground is only possible",
     "RV1|Varistor:RV_Disc_D12mm|MOV-14D431K|s1|0|0|0\n.1||passive|LINE\n.2||passive|NEUTRAL\n"
     "J1|Connector:Conn_01x02|MAINS|s1|9000|0|0\n.1|1|passive|LINE\n.2|2|passive|NEUTRAL\n",
     "?protection RV1;"},
    {"an unknown part between two grounds makes an isolator only possible",
     "U1|Package_SO:SOIC-8|DRV0002|s1|0|0|0\n.1|VDD1|power_in|+5V|0|0\n.4|GND1|power_in|GND|0|3810\n"
     ".8|VDD2|power_in|+5V_B|5400|0\n.5|GND2|power_in|GND_B|5400|3810\n"
     "U2|Module:M1|MODULE|s1|9000|0|0\n.1|A|passive|+5V|0|0\n.2|B|passive|GND|2540|0\n.3|C|passive|GND_B|5080|0\n"
     ".4|D|passive|+5V_B|7620|0\n",
     "?isolation U1;?decoupling U1;?decoupling U1;"},
    {"two transistors back to back are a switch, not a gate drive",
     "U1|Package_TO_SOT_SMD:TSOT-23-8|PROT0001|s1|0|0|0\n.1|Vin|power_in|+24V\n"
     ".2|UV|input|Net-(U1-UV)\n.3|OV|input|Net-(U1-OV)\n.4|GND|power_in|GND\n"
     ".7|Vout|input|+24V_PROT\n.8|GATE|output|Net-(Q1-G)\n"
     "Q1|Package_SO:PowerPAK_SO-8_Single|SiR|s1|6000|0|0\n.1|S|passive|Net-(Q1-S)\n"
     ".4|G|input|Net-(Q1-G)\n.5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK_SO-8_Single|SiR|s1|12000|0|0\n.1|S|passive|Net-(Q1-S)\n"
     ".4|G|input|Net-(Q1-G)\n.5|D|passive|+24V_PROT\nC1|Capacitor_SMD:C_1206|10u|s1|0|5000|0\n"
     ".1||passive|+24V\n.2||passive|GND\nC2|Capacitor_SMD:C_1206|10u|s1|12000|5000|0\n"
     ".1||passive|+24V_PROT\n.2||passive|GND\n",
     "decoupling U1;"},
    {"the clock of an SMBus is slow",
     "U1|Package_QFP:LQFP-48|MCU|s1|0|0|0\n.1|PB6|bidirectional|SMB_CLK\n"
     ".2|PB7|bidirectional|SMB_DAT\n.3|VSS|power_in|GND\nU2|Package_SO:VSSOP-8|TMP|s1|9000|0|0\n"
     ".8|SMBCLK|input|SMB_CLK\n.7|SMBDATA|bidirectional|SMB_DAT\n.5|GND|power_in|GND\n"
     "R1|Resistor_SMD:R_0402|4k7|s1|4000|0|0\n.1||passive|+3V3\n.2||passive|SMB_CLK\n"
     "R2|Resistor_SMD:R_0402|4k7|s1|4000|2000|0\n.1||passive|+3V3\n.2||passive|SMB_DAT\n",
     ""},
    {"the pin of an SMBus clock is slow",
     "U1|Package_QFP:LQFP-48|MCU|s1|0|0|0\n.1|PB6|bidirectional|SCL\n"
     ".2|PB7|bidirectional|SMB_DAT\n.3|VSS|power_in|GND\nU2|Package_SO:VSSOP-8|TMP|s1|9000|0|0\n"
     ".8|SMBCLK|input|SCL\n.7|SMBDATA|bidirectional|SMB_DAT\n.5|GND|power_in|GND\n"
     "R1|Resistor_SMD:R_0402|4k7|s1|4000|0|0\n.1||passive|+3V3\n.2||passive|SCL\n"
     "R2|Resistor_SMD:R_0402|4k7|s1|4000|2000|0\n.1||passive|+3V3\n.2||passive|SMB_DAT\n",
     ""},
    {"a relay without a sign of its coil is only possible",
     "K1|Relay_THT:Relay_SPST|RLY0002|s1|0|0|0\n.1||passive|NET_A|0|0\n.2||passive|NET_B|0|5000\n"
     ".3||passive|NET_C|10000|0\n.4||passive|NET_D|10000|5000\n"
     "J1|Connector:Conn_01x04|X|s1|-20000|0|0\n.1|1|passive|NET_A\n.2|2|passive|NET_B\n"
     ".3|3|passive|NET_C\n.4|4|passive|NET_D\n",
     "?isolation K1;"},
    {"an IC without pin names can be an isolator",
     "U1|Package_SO:SOIC-8W|ISO0010|s1|0|0|0\n.1|INA|input|TX|-4700|-635\n"
     ".2|GND1|power_in|GND|-4700|1905\n.3|GND2|power_in|GND_B|4700|1905\n"
     ".4|OUTA|output|TXI|4700|-635\nU2|Package_DIP:DIP-4_W7.62mm|UNKNOWN|s1|0|9000|0\n"
     ".1||passive|TX|0|0\n.2||passive|GND|0|2540\n.3||passive|TXI|7620|2540\n"
     ".4||passive|TXI|7620|0\nJ1|Connector:Conn_01x02|X|s1|20000|0|0\n.1|1|passive|GND_B\n"
     ".2|2|passive|TXI\n",
     "?isolation U1;"},
    {"three strobes with one name are not clear",
     "U1|Package_BGA:BGA-256|SOC|s1|0|0|0\n.1|DQ0|bidirectional|/D0\n.2|DQ1|bidirectional|/D1\n"
     ".3|DQ2|bidirectional|/D2\n.4|DQ3|bidirectional|/D3\n.5|DQ4|bidirectional|/D4\n"
     ".6|DQ5|bidirectional|/D5\n.7|DQ6|bidirectional|/D6\n.8|DQ7|bidirectional|/D7\n"
     ".9|DQS0|bidirectional|/SA\n.10|DQS0|bidirectional|/SB\n.11|DQS0|bidirectional|/SC\n"
     ".12|VSS|power_in|GND\nU2|Package_BGA:FBGA-78|DRAM|s1|20000|0|0\n.1|DQ0|bidirectional|/D0\n"
     ".2|DQ1|bidirectional|/D1\n.3|DQ2|bidirectional|/D2\n.4|DQ3|bidirectional|/D3\n"
     ".5|DQ4|bidirectional|/D4\n.6|DQ5|bidirectional|/D5\n.7|DQ6|bidirectional|/D6\n"
     ".8|DQ7|bidirectional|/D7\n.9|X1|bidirectional|/SA\n.10|X2|bidirectional|/SB\n"
     ".11|X3|bidirectional|/SC\n.12|VSS|power_in|GND\n",
     "?memory_lane U1;"},
    {"a choke that nothing else connects does not show its sides",
     "L1|Inductor_SMD:L_CommonMode_Wuerth_WE-SL2|CHOKE|s1|0|0|0\n.1|1|passive|N1\n"
     ".2|2|passive|N2\n.3|3|passive|N3\n.4|4|passive|N4\nR1|Resistor_SMD:R_0402|10k|s1|0|3000|0\n"
     ".1||passive|N1\n.2||passive|N2\nR2|Resistor_SMD:R_0402|10k|s1|0|3000|0\n.1||passive|N1\n"
     ".2||passive|N3\nR3|Resistor_SMD:R_0402|10k|s1|0|3000|0\n.1||passive|N4\n",
     "?protection L1;"},
    {"a driver with two grounds and an unknown name is only possible",
     "U5|SOIC-8|DRV0053|s1|0|0|0\n.1|VCC1|power_in|+3V3|0|0\n.2|IN|input|P|0|1270\n"
     ".4|GND1|power_in|GND|0|3810\n.5|VCC2|power_in|VB|5400|3810\n"
     ".6|OUT|output|OH|5400|2540\n.8|VEE2|power_in|SW|5400|0\nR1|R_0402|10\n"
     ".1||passive|OH\n.2||passive|G\nQ1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|G\n"
     ".5|D|passive|+400V\nJ2|Conn|X\n.1|P|passive|SW\n.2|P|passive|+400V\nC3|C_0402|1u\n"
     ".1||passive|+3V3\n.2||passive|GND\nC4|C_0402|1u\n.1||passive|VB\n.2||passive|SW\n"
     "U2|SOIC-16W|ISO7721\n.1|VCC1|power_in|+3V3|0|0\n.2|GND1|power_in|GND|0|1270\n"
     ".3|INA|input|TX|0|2540\n.9|GND2|power_in|PGND|9300|2540\n"
     ".14|OUTA|output|TX_I|9300|1270\n.16|VCC2|power_in|+5V|9300|0\nC9|C_0402|1u\n"
     ".1||passive|+5V\n.2||passive|PGND\nU3|QFN|MCU\n.1|VDD|power_in|+3V3\n"
     ".2|VSS|power_in|GND\n.3|PA1|output|TX\n.4|PA2|output|P\nU4|QFN|MCU2\n"
     ".1|VDD|power_in|+5V\n.2|VSS|power_in|PGND\n.3|PA1|input|TX_I\n",
     "?gate_driver U5;isolation U2;?isolation U5;decoupling U2;decoupling U2;decoupling U3;decoupling U4;decoupling U5;"},
    {"a part of 1 mohm with four nets and no monitor is not a sense resistor",
     "R1|R_Shunt|1m\n.1||passive|A\n.2||passive|B\n.3||passive|C\n.4||passive|GND\n"
     "U1|SOIC-8|MCU\n.1|PA0|bidirectional|B\n.2|PA1|bidirectional|C\n.3|VSS|power_in|GND\n"
     "C1|C_0402|1u\n.1||passive|A\n.2||passive|GND\n",
     "?sense_resistor R1;"},
    {"a driver between the two sides makes an isolator only possible",
     "U1|SOIC-16W|ISO7721|s1|0|0|0\n.1|VCC1|power_in|+3V3|0|0\n"
     ".2|GND1|power_in|GND|0|1270\n.3|INA|input|TX|0|2540\n"
     ".9|GND2|power_in|PGND|9300|2540\n.14|OUTA|output|TX_I|9300|1270\n"
     ".16|VCC2|power_in|+5V|9300|0\nU2|SOIC-8|DRV0054|s1|20000|0|0\n.1|IN|input|TX|0|0\n"
     ".4|GND|power_in|GND|0|3810\n.5|OUT|output|TX_I|5400|3810\n"
     ".8|VDD|power_in|+12V|5400|0\nC1|C_0402|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C_0402|1u\n.1||passive|+3V3\n.2||passive|GND\nC3|C_0402|1u\n.1||passive|+5V\n"
     ".2||passive|PGND\n",
     "?isolation U1;decoupling U1;decoupling U1;decoupling U2;"},
    {"a transistor against the wrong polarity before a filter is not a converter",
     "J1|Conn_2|DC_IN\n.1|Pin_1|passive|+24V_IN\n.2|Pin_2|passive|GND\nQ1|SOIC-8|PMOS\n"
     ".1|S|passive|+24V_F\n.4|G|input|Net-(D2-A)\n.5|D|passive|+24V_IN\n"
     "D2|D_SOD-123|ZENER\n.1|K|passive|+24V_F\n.2|A|passive|Net-(D2-A)\nR1|R_0402|100k\n"
     ".1||passive|Net-(D2-A)\n.2||passive|GND\nL1|L_10x10|4.7u\n.1||passive|+24V_F\n"
     ".2||passive|+24V\nC1|C_1210|22u\n.1||passive|+24V\n.2||passive|GND\nC2|C_1210|22u\n"
     ".1||passive|+24V\n.2||passive|GND\nD1|D_SMB|TVS\n.1|K|passive|+24V_IN\n"
     ".2|A|passive|GND\nU1|SOT-223|LDO\n.1|GND|power_in|GND\n.2|VO|power_out|+5V\n"
     ".3|VI|power_in|+24V\nC3|C_0603|10u\n.1||passive|+5V\n.2||passive|GND\n",
     "protection D1;decoupling U1;"},
    {"a valve with a diode across its coil is not a converter",
     "J1|Conn_2|DC\n.1|Pin_1|passive|+12V\n.2|Pin_2|passive|GND\nU1|SOT-23-5|BUF\n"
     ".1|A|input|EN\n.2|Y|output|GATE\n.3|VCC|power_in|+12V\n.4|GND|power_in|GND\n"
     "Q1|SOT-23|NMOS\n.1|G|input|GATE\n.2|S|passive|GND\n.3|D|passive|COIL\n"
     "L1|L_Coil|Solenoid\n.1||passive|+12V\n.2||passive|COIL\nD1|D_SMA|DIODE\n"
     ".1|K|passive|+12V\n.2|A|passive|COIL\nC1|CP_1|100u\n.1||passive|+12V\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"a coil between two pins of a radio is not a converter",
     "U1|TSSOP-28|RF0010\n.1|AVDD|power_in|+3V0\n.2|AGND|power_in|GND\n"
     ".3|RF_IN|input|RFIN\n.4|RF_OUT|output|RFOUT\n.5|AVDD|power_in|+3V0\n"
     ".10|L1|input|Net-(U1-L1)\n.11|L2|input|Net-(U1-L2)\n.21|DVDD|power_in|+3V0\n"
     ".22|DGND|power_in|GND\nL4|L_0603|33n\n.1||passive|Net-(U1-L1)\n"
     ".2||passive|Net-(U1-L2)\nC1|C_0402|1u\n.1||passive|+3V0\n.2||passive|GND\n",
     "decoupling U1;"},
    {"a converter from analog to digital with two grounds is only possible",
     "U1|TSSOP-20|ADC0008\n.1|VREF|passive|VREF|-2900|-2000|1500|400\n"
     ".2|AGND|power_in|AGND|-2900|-1300|1500|400\n"
     ".3|VCC|power_in|+5VA|-2900|-600|1500|400\n.4|VINL|input|INL|-2900|0|1500|400\n"
     ".5|VINR|input|INR|-2900|600|1500|400\n.10|DGND|power_in|DGND|2900|2000|1500|400\n"
     ".11|VDD|power_in|+3V3|2900|1300|1500|400\n.12|BCK|input|BCK|2900|600|1500|400\n"
     ".13|DOUT|output|DOUT|2900|0|1500|400\nC1|C_0402|1u\n.1||passive|VREF\n"
     ".2||passive|AGND\nC2|C_0402|1u\n.1||passive|+5VA\n.2||passive|AGND\nC3|C_0402|1u\n"
     ".1||passive|+3V3\n.2||passive|DGND\nJ1|Conn|main\n.1|P|passive|AGND\n"
     ".2|P|passive|DGND\n.3|P|passive|+5VA\n.4|P|passive|+3V3\n.5|P|passive|BCK\n"
     ".6|P|passive|DOUT\n.7|P|passive|INL\n.8|P|passive|INR\n",
     "?isolation U1;decoupling U1;decoupling U1;"},
    {"a controller that replaces a diode is not a gate driver",
     "J1|Conn_2|DC\n.1|Pin_1|passive|Net-(J1-Pin_1)\n.2|Pin_2|passive|GND\nD1|D_SMB|TVS\n"
     ".1||passive|Net-(J1-Pin_1)\n.2||passive|GND\nU1|SOT-23-6|LM0070\n"
     ".1|VCAP|passive|VCAP\n.2|GND|power_in|GND\n.3|EN|input|Net-(J1-Pin_1)\n"
     ".4|CATHODE|input|+12V\n.5|GATE|output|GATE\n.6|ANODE|power_in|Net-(J1-Pin_1)\n"
     "C1|C_0402|100n\n.1||passive|VCAP\n.2||passive|Net-(J1-Pin_1)\nQ1|PowerPAK|NMOS\n"
     ".1|S|passive|Net-(J1-Pin_1)\n.4|G|input|GATE\n.5|D|passive|+12V\nC2|C_1210|47u\n"
     ".1||passive|+12V\n.2||passive|GND\n",
     "protection D1;"},
    {"an amplifier that controls a transistor is not a gate driver",
     "U1|SOT-23-5|AMP0061\n.1|OUT|output|G1\n.2|VSS|power_in|GND\n.3|IN+|input|REFV\n"
     ".4|IN-|input|FB\n.5|VDD|power_in|+5V\nQ1|SOT-223|NMOS\n.1|G|input|G1\n"
     ".2|D|passive|+5V\n.3|S|passive|LOAD\nR1|R_0402|10k\n.1||passive|LOAD\n"
     ".2||passive|FB\nR2|R_0402|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?decoupling U1;"},
    {"a transistor against the wrong polarity with its gate on ground is not a converter",
     "J1|Conn_2|DC_IN\n.1|Pin_1|passive|+24V_IN\n.2|Pin_2|passive|GND\nQ1|SOIC-8|PMOS\n"
     ".1|S|passive|Net-(D2-K)\n.4|G|input|GND\n.5|D|passive|+24V_IN\nD2|D_SOD-123|ZENER\n"
     ".1|K|passive|Net-(D2-K)\n.2|A|passive|GND\nL1|L_10x10|4.7u\n.1||passive|Net-(D2-K)\n"
     ".2||passive|+24V\nC1|C_1210|22u\n.1||passive|+24V\n.2||passive|GND\nC2|C_1210|22u\n"
     ".1||passive|+24V\n.2||passive|GND\nD1|D_SMB|TVS\n.1|K|passive|+24V_IN\n"
     ".2|A|passive|GND\nU1|SOT-223|LDO\n.1|GND|power_in|GND\n.2|VO|power_out|+5V\n"
     ".3|VI|power_in|+24V\nC3|C_0603|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "C4|C_1210|10u\n.1||passive|+24V_IN\n.2||passive|GND\n",
     "protection D1;decoupling U1;"},
    {"a filter before a switch with a clamp diode is not a converter",
     "L1|L_1210|10u\n.1||passive|+24V\n.2||passive|BUSF\nC1|C_1210|10u\n.1||passive|+24V\n"
     ".2||passive|GND\nC2|C_1210|10u\n.1||passive|BUSF\n.2||passive|GND\nD1|D_SMB|ZENER\n"
     ".1|K|passive|BUSF\n.2|A|passive|GND\nQ1|SO-8|PMOS\n.1|S|passive|BUSF\n"
     ".4|G|input|GX\n.5|D|passive|LAMP\nJ1|Conn|LAMP\n.1||passive|LAMP\n.2||passive|GND\n",
     ""},
    {"a load switch with an output net on a switched supply has no gate driver",
     "U1|SOT-23-5|DRV0045\n.1|VCC|power_in|+5V|0|0|600|600\n"
     ".2|GND|power_in|GND|0|1270|600|600\n.3|EN|input|EN|0|2540|600|600\n"
     ".4|DRV|output|G1|6000|1270|600|600\n.5|IN|passive|NC1|6000|0|600|600\nQ1|SO8|N\n"
     ".1|G|input|G1\n.2|D|passive|+3V3\n.3|S|passive|3V3_SW\nC1|C|1u\n.1||passive|+3V3\n"
     ".2||passive|GND\nC2|C|1u\n.1||passive|3V3_SW\n.2||passive|GND\nJ1|CONN|M\n"
     ".1||passive|3V3_SW\n.2||passive|GND\n",
     "?decoupling U1;"},
    {"a transistor to a net with a capacitor is a load switch",
     "U1|QFN-24|CHIP0218\n.1|VDD|power_in|+5V\n.2|GND|power_in|GND\n.3|PGATE|output|G1\n"
     "Q1|SO8|P\n.1|G|input|G1\n.2|S|passive|+5V\n.3|D|passive|LCD_PWR\nC1|C|1u\n"
     ".1||passive|+5V\n.2||passive|GND\nC2|C|1u\n.1||passive|LCD_PWR\n.2||passive|GND\n"
     "J1|CONN|M\n.1||passive|LCD_PWR\n.2||passive|GND\n",
     "decoupling U1;"},
    {"two transistors with one source net protect a supply",
     "U1|MSOP-16|CHIP4364\n.1|VCC|power_in|VI|0|0|600|600\n"
     ".2|HGATE|output|HG|0|1270|600|600\n.3|SOURCE|passive|SRC|0|2540|600|600\n"
     ".4|DGATE|output|DG|0|3810|600|600\n.5|SENSE|input|VOUTP|0|5080|600|600\n"
     ".6|OUT|passive|VOUTP|0|6350|600|600\n.7|GND|power_in|GND|6000|6350|600|600\n"
     ".8|FB|input|FB|6000|5080|600|600\n.9|TMR|passive|TM|6000|3810|600|600\n"
     ".10|UV|input|UV|6000|2540|600|600\n.11|OV|input|OV|6000|1270|600|600\n"
     ".12|SHDN|input|VI|6000|0|600|600\nQ1|TO-263|N\n.1|G|input|HG\n.2|D|passive|VI\n"
     ".3|S|passive|SRC\nQ2|TO-263|N\n.1|G|input|DG\n.2|D|passive|VOUTP\n.3|S|passive|SRC\n"
     "C1|C|1u\n.1||passive|VI\n.2||passive|GND\nC2|C|22u\n.1||passive|VOUTP\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"an amplifier with a choke and a protection diode is not a converter",
     "U1|SOT-89|AMP0065\n.1|IN|input|IN\n.2|GND|power_in|GND\n.3|OUT|output|OUTN\n"
     "L1|L|100n\n.1||passive|VCC_PA\n.2||passive|OUTN\nC1|C|1n\n.1||passive|VCC_PA\n"
     ".2||passive|GND\nC2|C|100p\n.1||passive|OUTN\n.2||passive|ANT\nD1|SOD-882|ESD9B\n"
     ".1|K|passive|OUTN\n.2|A|passive|GND\nJ1|Conn|ANT\n.1||passive|ANT\n.2||passive|GND\n",
     "?protection D1;"},
    {"a high-side switch with a protection diode and a filter is not a converter",
     "U1|PowerSO-8|CHIP0010\n.1|VCC|power_in|+24V|0|0|600|600\n"
     ".2|INPUT|input|EN|0|1270|600|600\n.3|GND|power_in|GND|0|2540|600|600\n"
     ".4|OUTPUT|output|OUTV|6000|1270|600|600\n.5|STATUS|output|ST|6000|0|600|600\n"
     "D1|SMA|SMAJ33A\n.1|K|passive|OUTV\n.2|A|passive|GND\nL1|L|10u\n.1||passive|OUTV\n"
     ".2||passive|VALVE\nC1|C|100n\n.1||passive|VALVE\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|+24V\n.2||passive|GND\nJ1|CONN|M\n.1||passive|VALVE\n.2||passive|GND\n",
     "?protection D1;decoupling U1;"},
    {"a load switch with a protection diode and a filter is not a converter",
     "J1|CONN|M\n.1||passive|VRAW\n.2||passive|GND\nQ1|SO8|P\n.1|G|input|GQ\n"
     ".2|D|passive|VRAW\n.3|S|passive|Net-(D1-K)\nR1|R|100k\n.1||passive|GQ\n"
     ".2||passive|GND\nR3|R|10k\n.1||passive|GQ\n.2||passive|Net-(Q2-D)\nQ2|SOT-23|N\n"
     ".1|G|input|EN\n.2|D|passive|Net-(Q2-D)\n.3|S|passive|GND\nD1|SMB|SMBJ24A\n"
     ".1|K|passive|Net-(D1-K)\n.2|A|passive|GND\nL1|L|10u\n.1||passive|Net-(D1-K)\n"
     ".2||passive|VIN\nC1|C|10u\n.1||passive|VIN\n.2||passive|GND\nU1|SOT-223|LDO\n"
     ".1|VIN|power_in|VIN\n.2|GND|power_in|GND\n.3|VOUT|power_out|+3V3\nC2|C|10u\n"
     ".1||passive|+3V3\n.2||passive|GND\nC3|C|1u\n.1||passive|VRAW\n.2||passive|GND\n"
     "U2|QFP|MCU\n.1|PA1|output|EN\n.2|VDD|power_in|+3V3\n.3|VSS|power_in|GND\n",
     "?protection D1;decoupling U1;decoupling U2;"},
    {"a regulator without pin names and with a diode is only a possible converter",
     "U1|TO-220|LDO\n.1||passive|+12V\n.2||passive|GND\n.3||passive|RAW5\nD1|SOD|1N4001\n"
     ".1|K|passive|+12V\n.2|A|passive|RAW5\nL1|L|10u\n.1||passive|RAW5\n.2||passive|+5VA\n"
     "C1|C|10u\n.1||passive|+12V\n.2||passive|GND\nC2|C|10u\n.1||passive|+5VA\n"
     ".2||passive|GND\n",
     "?converter L1;"},
    {"two transistors with a common drain protect a battery",
     "Q1|TO-252|N\n.1|G|input|DSG\n.2|D|passive|MID\n.3|S|passive|CELLN\nQ2|TO-252|N\n"
     ".1|G|input|CHG\n.2|D|passive|MID\n.3|S|passive|GND\nC1|C|100n\n.1||passive|CELLN\n"
     ".2||passive|GND\nU1|SOIC-8|CHIP0076\n.1|DSG|output|DSG\n.2|CHG|output|CHG\n"
     ".3|VSS|power_in|CELLN\n.4|SRP|input|CELLN\n",
     ""},
    {"a supply module with three grounds in one line is only a possible isolator",
     "U1|QFN-24|DCDC_Converter Dual\n.1|VIN+|power_in|+12V\n.2|VIN-|power_in|GND\n"
     ".3|VO1+|power_out|VA\n.4|VO1-|power_out|GND_A\n.5|VO2+|power_out|VB\n"
     ".6|VO2-|power_out|GND_B\nC1|C_0805|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C_0805|1u\n.1||passive|VA\n.2||passive|GND_A\nC3|C_0805|1u\n.1||passive|VB\n"
     ".2||passive|GND_B\n",
     "?isolation U1;decoupling U1;"},
    {"a filter with a capacitor before a driven switch is not a converter",
     "L1|L_1210|10u\n.1||passive|+24V\n.2||passive|BUSF\nC1|C_1210|10u\n.1||passive|+24V\n"
     ".2||passive|GND\nC2|C_1210|10u\n.1||passive|BUSF\n.2||passive|GND\nD1|D_SMB|SS34\n"
     ".1|K|passive|BUSF\n.2|A|passive|GND\nQ1|SO-8|PMOS\n.1|S|passive|BUSF\n"
     ".4|G|input|GX\n.5|D|passive|LAMP\nU2|SOT-23-5|LOGIC\n.1|Y|output|GX\n"
     ".2|VSS|power_in|GND\n",
     ""},
    {"a filter before a switch with a fixed gate is not a converter",
     "L1|L_1210|10u\n.1||passive|+24V\n.2||passive|BUSF\nC1|C_1210|10u\n.1||passive|+24V\n"
     ".2||passive|GND\nD1|D_SMB|SS34\n.1|K|passive|BUSF\n.2|A|passive|GND\nQ1|SO-8|PMOS\n"
     ".1|S|passive|BUSF\n.4|G|input|GX\n.5|D|passive|LAMP\nC3|C_1210|10u\n"
     ".1||passive|LAMP\n.2||passive|GND\nR3|R_0402|100k\n.1||passive|GX\n.2||passive|GND\n",
     ""},
    {"a switch for a load with an output diode and a filter is not a certain converter",
     "U1|SOIC-8|SWITCH\n.1|GND|power_in|GND\n.2|IN|input|CTL\n.3|CL|passive|CL\n"
     ".5|OUT|power_out|OUT\n.6|OUT|power_out|OUT\n.7|VS|power_in|+24V\n.8|CS|output|CS\n"
     "D1|D_SMB|B360A\n.1|K|passive|OUT\n.2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n"
     ".2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n"
     ".1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a switch for a load with a Zener diode is not a converter",
     "U1|SOIC-8|SWITCH\n.1|GND|power_in|GND\n.2|IN|input|CTL\n.3|CL|passive|CL\n"
     ".5|OUT|power_out|OUT\n.6|OUT|power_out|OUT\n.7|VS|power_in|+24V\n.8|CS|output|CS\n"
     "D1|D_SMB|MM3Z15\n.1|K|passive|OUT\n.2|A|passive|GND\nL1|L_1210|10u\n"
     ".1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n.2||passive|GND\n"
     "C1|C|10u\n.1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n.1||passive|LOAD\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"an audio amplifier with two clamp diodes is not a certain converter",
     "U1|TO-220-5|SWITCH\n.1|+|input|INP\n.2|-|input|INN\n.3|V-|power_in|GND\n"
     ".4|OUT|output|AOUT\n.5|V+|power_in|VCC\nD1|D_DO-41|1N4001\n.1|K|passive|VCC\n"
     ".2|A|passive|AOUT\nD2|D_DO-41|1N4001\n.1|K|passive|AOUT\n.2|A|passive|GND\n"
     "L1|L|2u2\n.1||passive|AOUT\n.2||passive|SPK\nC2|C|100n\n.1||passive|SPK\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|VCC\n.2||passive|GND\nJ1|Conn|OUT\n"
     ".1||passive|SPK\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a P-channel switch for a load with a diode and a filter is not a certain converter",
     "Q1|SO-8|PART\n.1|S|passive|+24V\n.4|G|input|GP\n.5|D|passive|VSOL\nQ2|SOT-23|NMOS\n"
     ".1|G|input|CTL\n.2|S|passive|GND\n.3|D|passive|GP\nR1|R|100k\n.1||passive|+24V\n"
     ".2||passive|GP\nD1|D_SMA|SS34\n.1|K|passive|VSOL\n.2|A|passive|GND\nL1|L_1210|10u\n"
     ".1||passive|VSOL\n.2||passive|LOAD\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|LOAD\n.2||passive|GND\nU1|QFN|MCU\n.1|PA0|output|CTL\n"
     ".2|VSS|power_in|GND\n",
     "?converter L1;"},
    {"a supply switch with a transistor that empties its capacitor is not a half bridge",
     "Q1|SO-8|PMOS\n.1|S|passive|+5V\n.4|G|input|ON1\n.5|D|passive|SENSOR\n"
     "Q2|SOT-23|NMOS\n.1|G|input|ON2\n.2|S|passive|GND\n.3|D|passive|SENSOR\nC1|C|10u\n"
     ".1||passive|SENSOR\n.2||passive|GND\nC2|C|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "U1|QFN|MCU\n.1|PA0|output|ON1\n.2|PA1|output|ON2\n.3|VSS|power_in|GND\n"
     "J1|Conn|SENSOR\n.1||passive|SENSOR\n.2||passive|GND\n",
     ""},
    {"a linear regulator with an output diode and a filter is not a certain converter",
     "U1|SOT-23-5|REGULATOR\n.1|IN|power_in|+24V\n.2|GND|power_in|GND\n.3|EN|input|+24V\n"
     ".4|ADJ|input|ADJ\n.5|OUT|power_out|OUT\nR1|R|30k\n.1||passive|OUT\n.2||passive|ADJ\n"
     "R2|R|10k\n.1||passive|ADJ\n.2||passive|GND\nD1|D_SMB|SS34\n.1|K|passive|OUT\n"
     ".2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n"
     ".1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a linear regulator with a fixed output and a sense pin at its output is not a certain converter",
     "U1|SOT-23-5|REGULATOR\n.1|IN|power_in|+24V\n.2|GND|power_in|GND\n.3|EN|input|+24V\n"
     ".4|FB|input|OUT\n.5|OUT|power_out|OUT\nD1|D_SMB|SS34\n.1|K|passive|OUT\n"
     ".2|A|passive|GND\nL1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n"
     ".1||passive|LOAD\n.2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|LOAD\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a switch for a load with a delay capacitor is not a certain converter",
     "U1|SOT-23-6|SWITCH\n.1|VIN|power_in|+24V\n.2|GND|power_in|GND\n.3|ON|input|CTL\n"
     ".4|CT|passive|CT\n.5|QOD|passive|QOD\n.6|VOUT|power_out|OUT\nC3|C|1n\n"
     ".1||passive|CT\n.2||passive|GND\nD1|D_SMB|SS34\n.1|K|passive|OUT\n.2|A|passive|GND\n"
     "L1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n"
     ".1||passive|LOAD\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a linear regulator with a fixed voltage and a grounded pin is not a certain converter",
     "U1|SOT-223|REGULATOR\n.1|ADJ/GND|passive|GND\n.2|OUT|power_out|OUT\n"
     ".3|IN|power_in|+24V\nD1|D_SMB|SS34\n.1|K|passive|OUT\n.2|A|passive|GND\n"
     "L1|L_1210|10u\n.1||passive|OUT\n.2||passive|LOAD\nC2|C|10u\n.1||passive|LOAD\n"
     ".2||passive|GND\nC1|C|10u\n.1||passive|+24V\n.2||passive|GND\nJ1|Conn|OUT\n"
     ".1||passive|LOAD\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"an ideal diode with its supply pin at the output bus is not a converter",
     "U1|SOT-23-6|CONTROLLER\n.1|VS|passive|VLOAD|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|OFF|input|GND|0|2540\n.4|IN|input|+48V|9300|2540\n.5|GATE|output|G|9300|1270\n"
     ".6|OUT|input|VLOAD|9300|0\nQ1|TO-263|NMOS\n.1|G|passive|G\n.2|S|passive|+48V\n"
     ".3|D|passive|VLOAD\nD1|D_SMA|SCHOTTKY\n.1|K|passive|VLOAD\n.2|A|passive|GND\n"
     "D2|D_SMB|SMBJ60A\n.1|K|passive|+48V\n.2|A|passive|GND\nC1|C|1u\n.1||passive|+48V\n"
     ".2||passive|GND\nC2|C|22u\n.1||passive|VLOAD\n.2||passive|GND\nL1|L|10u\n"
     ".1||passive|VLOAD\n.2||passive|VFILT\nC3|C|22u\n.1||passive|VFILT\n.2||passive|GND\n"
     "J1|Conn|X\n.1||passive|VFILT\n.2||passive|GND\n",
     "?protection D2;decoupling U1;"},
    {"an ideal diode with a supply pin of the type power input is not a converter",
     "U1|SOT-23-6|CONTROLLER\n.1|VS|power_in|VLOAD|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|OFF|input|GND|0|2540\n.4|IN|input|+48V|9300|2540\n.5|GATE|output|G|9300|1270\n"
     ".6|OUT|input|VLOAD|9300|0\nQ1|TO-263|NMOS\n.1|G|passive|G\n.2|S|passive|+48V\n"
     ".3|D|passive|VLOAD\nD1|D_SMA|SCHOTTKY\n.1|K|passive|VLOAD\n.2|A|passive|GND\n"
     "D2|D_SMB|SMBJ60A\n.1|K|passive|+48V\n.2|A|passive|GND\nC1|C|1u\n.1||passive|+48V\n"
     ".2||passive|GND\nC2|C|22u\n.1||passive|VLOAD\n.2||passive|GND\nL1|L|10u\n"
     ".1||passive|VLOAD\n.2||passive|VFILT\nC3|C|22u\n.1||passive|VFILT\n.2||passive|GND\n"
     "J1|Conn|X\n.1||passive|VFILT\n.2||passive|GND\n",
     "?protection D2;decoupling U1;decoupling U1;"},
    {"an ideal diode with its supply pin before the transistor is not a converter",
     "U1|SOT-23-6|CONTROLLER\n.1|VS|power_in|VBUSA|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|OFF|input|GND|0|2540\n.4|IN|input|VBUSA|9300|2540\n.5|GATE|output|G|9300|1270\n"
     ".6|OUT|input|VOUT|9300|0\nQ1|TO-263|NMOS\n.1|G|passive|G\n.2|S|passive|VBUSA\n"
     ".3|D|passive|VOUT\nD1|D_SMA|B180\n.1|K|passive|VBUSA\n.2|A|passive|GND\nC1|C|1u\n"
     ".1||passive|VBUSA\n.2||passive|GND\nC2|C|22u\n.1||passive|VOUT\n.2||passive|GND\n"
     "L1|L|10u\n.1||passive|VBUSA\n.2||passive|VRAW\nC3|C|22u\n.1||passive|VRAW\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"an ideal diode and a transistor that empties its bus are not a half bridge",
     "U1|SOT-23-6|CONTROLLER\n.1|VS|passive|VLOAD|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|OFF|input|GND|0|2540\n.4|IN|input|+48V|9300|2540\n.5|GATE|output|G1|9300|1270\n"
     ".6|OUT|input|VLOAD|9300|0\nQ1|TO-263|NMOS\n.1|G|passive|G1\n.2|S|passive|+48V\n"
     ".3|D|passive|VLOAD\nQ2|SOT-23|NMOS\n.1|G|passive|DIS\n.2|D|passive|VLOAD\n"
     ".3|S|passive|GND\nR9|R|100\n.1||passive|DIS\n.2||passive|DIS_IO\nU2|SOIC|MCU\n"
     ".1|PA1|input|DIS_IO|0|0\n.2|VDD|power_in|+3V3|0|1270\n.3|VSS|power_in|GND|9300|0\n"
     "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\nC2|C|22u\n.1||passive|VLOAD\n"
     ".2||passive|GND\nC3|C|1u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|X\n"
     ".1||passive|VLOAD\n.2||passive|GND\n",
     "decoupling U1;decoupling U2;"},
    {"the supply pin of an ideal diode shows that its bus is a supply",
     "U1|SOT-23-6|CONTROLLER\n.1|VS|passive|LOAD_BUS_12V|0|0\n.2|GND|power_in|GND|0|1270\n"
     ".3|OFF|input|GND|0|2540\n.4|IN|input|+48V|9300|2540\n.5|GATE|output|G1|9300|1270\n"
     ".6|OUT|input|SNS|9300|0\nQ1|TO-263|NMOS\n.1|G|passive|G1\n"
     ".2|S|passive|+48V\n.3|D|passive|LOAD_BUS_12V\nQ2|SOT-23|NMOS\n.1|G|passive|DIS\n"
     ".2|D|passive|LOAD_BUS_12V\n.3|S|passive|GND\nR9|R|100\n.1||passive|DIS\n"
     ".2||passive|DIS_IO\nU2|SOIC|MCU\n.1|PA1|input|DIS_IO|0|0\n"
     ".2|VDD|power_in|+3V3|0|1270\n.3|VSS|power_in|GND|9300|0\nC1|C|1u\n.1||passive|+48V\n"
     ".2||passive|GND\nC2|C|22u\n.1||passive|LOAD_BUS_12V\n.2||passive|GND\nC3|C|1u\n"
     ".1||passive|+3V3\n.2||passive|GND\nJ1|Conn|X\n.1||passive|LOAD_BUS_12V\n"
     ".2||passive|GND\n",
     "decoupling U1;decoupling U1;decoupling U2;"},
    {"a hot-swap controller that measures before the filter is not a converter",
     "U1|SOIC-8|CONTROLLER\n.1|ON|input|ON\n.2|FB|input|FB\n.3|~{PWRGD}|output|PG\n"
     ".4|GND|power_in|GND\n.5|TIMER|passive|TM\n.6|GATE|output|G\n.7|Sense|input|SN\n"
     ".8|Vcc|power_in|+12V\nR1|R_2512|5m\n.1||passive|+12V\n.2||passive|SN\nQ1|SO8|NMOS\n"
     ".4|G|input|GQ\n.5|D|passive|SN\n.1|S|passive|VSW\nR2|R|10\n.1||passive|G\n"
     ".2||passive|GQ\nD1|D_SMB|SS34\n.1|K|passive|VSW\n.2|A|passive|GND\nL1|L_1210|1u\n"
     ".1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n.1||passive|VLOAD\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\nR4|R|100k\n.1||passive|VSW\n"
     ".2||passive|FB\nR5|R|10k\n.1||passive|FB\n.2||passive|GND\nJ1|Conn|L\n"
     ".1||passive|VLOAD\n.2||passive|GND\n",
     "?converter L1;sense_resistor R1;decoupling U1;"},
    {"a hot-swap controller with a P transistor is not a converter",
     "U1|SOIC-8|CONTROLLER\n.1|ON|input|ON\n.2|FB|input|FB\n.3|~{PWRGD}|output|PG\n"
     ".4|GND|power_in|GND\n.5|TIMER|passive|TM\n.6|GATE|output|G\n.7|Sense|input|SN\n"
     ".8|Vcc|power_in|+12V\nR1|R_2512|5m\n.1||passive|+12V\n.2||passive|SN\nQ1|SO8|NMOS\n"
     ".4|G|input|GQ\n.5|D|passive|VSW\n.1|S|passive|SN\nR2|R|10\n.1||passive|G\n"
     ".2||passive|GQ\nD1|D_SMB|SS34\n.1|K|passive|VSW\n.2|A|passive|GND\nL1|L_1210|1u\n"
     ".1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n.1||passive|VLOAD\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\nR4|R|100k\n.1||passive|VSW\n"
     ".2||passive|FB\nR5|R|10k\n.1||passive|FB\n.2||passive|GND\nJ1|Conn|L\n"
     ".1||passive|VLOAD\n.2||passive|GND\n",
     "?converter L1;sense_resistor R1;decoupling U1;"},
    {"a hot-swap controller that measures behind the filter is not a converter",
     "U1|SOIC-8|CONTROLLER\n.1|ON|input|ON\n.2|FB|input|FB\n.3|~{PWRGD}|output|PG\n"
     ".4|GND|power_in|GND\n.5|TIMER|passive|TM\n.6|GATE|output|G\n.7|Sense|input|SN\n"
     ".8|Vcc|power_in|+12V\nR1|R_2512|5m\n.1||passive|+12V\n.2||passive|SN\nQ1|SO8|NMOS\n"
     ".4|G|input|GQ\n.5|D|passive|SN\n.1|S|passive|VSW\nR2|R|10\n.1||passive|G\n"
     ".2||passive|GQ\nD1|D_SMB|SS34\n.1|K|passive|VSW\n.2|A|passive|GND\nL1|L_1210|1u\n"
     ".1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n.1||passive|VLOAD\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\nR4|R|100k\n.1||passive|VLOAD\n"
     ".2||passive|FB\nR5|R|10k\n.1||passive|FB\n.2||passive|GND\nJ1|Conn|L\n"
     ".1||passive|VLOAD\n.2||passive|GND\n",
     "?converter L1;sense_resistor R1;decoupling U1;"},
    {"an ideal diode with a compensation pin is not a converter",
     "U1|MSOP|CONTROLLER\n.1|VIN1|passive|+12V\n.2|GATE1|output|G\n.3|OUT1|passive|VSW\n"
     ".4|COMP|passive|CP\n.5|GND|power_in|GND\n.6|VCC|power_in|+12V\nQ1|SO8|NMOS\n"
     ".4|G|input|G\n.5|D|passive|VSW\n.1|S|passive|+12V\nD1|D_SMB|SS34\n.1|K|passive|VSW\n"
     ".2|A|passive|GND\nL1|L_1|1u\n.1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n"
     ".1||passive|VLOAD\n.2||passive|GND\nC2|C|1u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"a hot-swap controller with a pin at its output is not a converter",
     "U1|SOIC-8|CONTROLLER\n.1|ON|input|ON\n.2|FB|input|FB\n.3|OUT|input|VSW\n"
     ".4|GND|power_in|GND\n.5|TIMER|passive|TM\n.6|GATE|output|G\n.7|Sense|input|SN\n"
     ".8|Vcc|power_in|+12V\nR1|R_2512|5m\n.1||passive|+12V\n.2||passive|SN\nQ1|SO8|NMOS\n"
     ".4|G|input|GQ\n.5|D|passive|SN\n.1|S|passive|VSW\nR2|R|10\n.1||passive|G\n"
     ".2||passive|GQ\nD1|D_SMB|SS34\n.1|K|passive|VSW\n.2|A|passive|GND\nL1|L_1210|1u\n"
     ".1||passive|VSW\n.2||passive|VLOAD\nC1|C|100u\n.1||passive|VLOAD\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\nR4|R|100k\n.1||passive|VLOAD\n"
     ".2||passive|FB\nR5|R|10k\n.1||passive|FB\n.2||passive|GND\nJ1|Conn|L\n"
     ".1||passive|VLOAD\n.2||passive|GND\n",
     "?converter L1;sense_resistor R1;decoupling U1;"},
    {"a rectifier with four transistors and a controller is not a converter",
     "J1|Conn|AC\n.1||passive|AC_A\n.2||passive|AC_B\nU1|DFN-8|CONTROLLER\n"
     ".1|IN2|power_in|AC_B\n.2|TG2|output|TG2\n.3|BG2|output|BG2\n.4|BG1|output|BG1\n"
     ".5|OUTN|power_in|GND\n.6|OUTP|power_in|+24V\n.7|TG1|output|TG1\n"
     ".8|IN1|power_in|AC_A\n.9|OUTN|passive|GND\nQ1|SO8|NMOS\n.4|G|input|TG1\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_A\nQ2|SO8|NMOS\n.4|G|input|BG1\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ3|SO8|NMOS\n.4|G|input|TG2\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_B\nQ4|SO8|NMOS\n.4|G|input|BG2\n"
     ".5|D|passive|AC_B\n.1|S|passive|GND\nC1|C_0603|1000u\n.1||passive|+24V\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"a rectifier with a controller behind a filter is not a converter",
     "J1|Conn|AC\n.1||passive|A0\n.2||passive|B0\nL1|L_1210|10u\n.1||passive|A0\n"
     ".2||passive|AC_A\nL2|L_1210|10u\n.1||passive|B0\n.2||passive|AC_B\n"
     "U1|DFN-8|CONTROLLER\n.1|IN2|power_in|AC_B\n.2|TG2|output|TG2\n.3|BG2|output|BG2\n"
     ".4|BG1|output|BG1\n.5|OUTN|power_in|GND\n.6|OUTP|power_in|+24V\n.7|TG1|output|TG1\n"
     ".8|IN1|power_in|AC_A\n.9|OUTN|passive|GND\nQ1|SO8|NMOS\n.4|G|input|TG1\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_A\nQ2|SO8|NMOS\n.4|G|input|BG1\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ3|SO8|NMOS\n.4|G|input|TG2\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_B\nQ4|SO8|NMOS\n.4|G|input|BG2\n"
     ".5|D|passive|AC_B\n.1|S|passive|GND\nC1|C_0603|1000u\n.1||passive|+24V\n"
     ".2||passive|GND\nC3|C_0603|1n\n.1||passive|A0\n.2||passive|GND\nC4|C_0603|1n\n"
     ".1||passive|B0\n.2||passive|GND\n",
     "decoupling U1;"},
    {"a rectifier with a controller and gate resistors is not a converter",
     "J1|Conn|AC\n.1||passive|AC_A\n.2||passive|AC_B\nU1|DFN-8|CONTROLLER\n"
     ".1|IN2|power_in|AC_B\n.2|TG2|output|TG2\n.3|BG2|output|BG2\n.4|BG1|output|BG1\n"
     ".5|OUTN|power_in|GND\n.6|OUTP|power_in|+24V\n.7|TG1|output|TG1\n"
     ".8|IN1|power_in|AC_A\n.9|OUTN|passive|GND\nQ1|SO8|NMOS\n.4|G|input|T1\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_A\nQ2|SO8|NMOS\n.4|G|input|B1\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ3|SO8|NMOS\n.4|G|input|TG2\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_B\nQ4|SO8|NMOS\n.4|G|input|BG2\n"
     ".5|D|passive|AC_B\n.1|S|passive|GND\nC1|C_0603|1000u\n.1||passive|+24V\n"
     ".2||passive|GND\nR1|R|10\n.1||passive|TG1\n.2||passive|T1\nR2|R|10\n"
     ".1||passive|BG1\n.2||passive|B1\n",
     "decoupling U1;"},
    {"a rectifier with a controller with the pins L and R is not a converter",
     "J1|Conn|AC\n.1||passive|AC_A\n.2||passive|AC_B\nU1|DFN-8|CONTROLLER\n"
     ".1|R|power_in|AC_B\n.2|GATEHR|output|TG2\n.3|GATELR|output|BG2\n"
     ".4|GATELL|output|BG1\n.5|OUTN|power_in|GND\n.6|OUTP|power_in|+24V\n"
     ".7|GATEHL|output|TG1\n.8|L|power_in|AC_A\n.9|OUTN|passive|GND\nQ1|SO8|NMOS\n"
     ".4|G|input|TG1\n.5|D|passive|+24V\n.1|S|passive|AC_A\nQ2|SO8|NMOS\n.4|G|input|BG1\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ3|SO8|NMOS\n.4|G|input|TG2\n"
     ".5|D|passive|+24V\n.1|S|passive|AC_B\nQ4|SO8|NMOS\n.4|G|input|BG2\n"
     ".5|D|passive|AC_B\n.1|S|passive|GND\nC1|C_0603|1000u\n.1||passive|+24V\n"
     ".2||passive|GND\n",
     "decoupling U1;"},
    {"a rectifier with transistors that follow the other line is not a converter",
     "J1|Conn|AC\n.1||passive|AC_A\n.2||passive|AC_B\nQ1|SO8|PMOS\n.4|G|input|GA\n"
     ".5|D|passive|AC_A\n.1|S|passive|+24V\nQ2|SO8|PMOS\n.4|G|input|GB\n"
     ".5|D|passive|AC_B\n.1|S|passive|+24V\nQ3|SO8|NMOS\n.4|G|input|GC\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ4|SO8|NMOS\n.4|G|input|GD\n.5|D|passive|AC_B\n"
     ".1|S|passive|GND\nR1|R_0603|10k\n.1||passive|GA\n.2||passive|AC_B\nR2|R_0603|10k\n"
     ".1||passive|GB\n.2||passive|AC_A\nR3|R_0603|10k\n.1||passive|GC\n.2||passive|AC_B\n"
     "R4|R_0603|10k\n.1||passive|GD\n.2||passive|AC_A\nC1|C_0603|470u\n.1||passive|+24V\n"
     ".2||passive|GND\n",
     ""},
    {"a rectifier with gates directly at the other line is not a converter",
     "J1|Conn|AC\n.1||passive|AC_A\n.2||passive|AC_B\nQ1|SO8|PMOS\n.4|G|input|AC_B\n"
     ".5|D|passive|AC_A\n.1|S|passive|+24V\nQ2|SO8|PMOS\n.4|G|input|AC_A\n"
     ".5|D|passive|AC_B\n.1|S|passive|+24V\nQ3|SO8|NMOS\n.4|G|input|AC_B\n"
     ".5|D|passive|AC_A\n.1|S|passive|GND\nQ4|SO8|NMOS\n.4|G|input|AC_A\n"
     ".5|D|passive|AC_B\n.1|S|passive|GND\nC1|C_0603|470u\n.1||passive|+24V\n"
     ".2||passive|GND\n",
     ""},
    {"two transistors with resistors at their gates are not a half bridge",
     "Q1|SO8|AO3400\n.4|G|input|GA\n.5|D|passive|+24V\n.1|S|passive|X\nQ2|SO8|AO3400\n"
     ".4|G|input|GB\n.5|D|passive|X\n.1|S|passive|GND\nR1|R_0603|10k\n.1||passive|GA\n"
     ".2||passive|GND\nR2|R_0603|10k\n.1||passive|GB\n.2||passive|GND\nC1|C_0603|1u\n"
     ".1||passive|+24V\n.2||passive|GND\nJ1|Conn|X\n.1||passive|X\n.2||passive|GND\n",
     ""},
    {"a bridge rectifier with the pins L and N does not isolate",
     "J1|TerminalBlock|MAINS\n.1||passive|LIVE\n.2||passive|NEUT\nBR1|Bridge_GBU|GBU8K\n"
     ".1|DC+|passive|HV|0|0\n.2|L|passive|LIVE|5000|0\n.3|N|passive|NEUT|10000|0\n"
     ".4|DC-|passive|HGND|15000|0\nC1|C_0603|100u\n.1||passive|HV\n.2||passive|HGND\n"
     "U1|SOIC-8|NCP1200\n.1|ADJ|input|AD\n.2|FB|input|FB\n.3|CS|input|CS\n"
     ".4|GND|power_in|HGND\n.5|DRV|output|G\n.6|VCC|power_in|VC\n.7|NC|no_connect|\n"
     ".8|HV|power_in|HV\n",
     "decoupling U1;"},
    {"a rectifier with a controller with mains pins is not a converter",
     "J1|Conn|AC\n.1||passive|A0\n.2||passive|B0\nU1|SOIC-16|CONTROLLER\n"
     ".1|ACL|passive|A0\n.2|ACN|passive|B0\n.3|GND|power_in|GND\n.4|VCC|power_in|VCC\n"
     ".5|GH1|output|G1\n.6|GL1|output|G2\n.7|GH2|output|G3\n.8|GL2|output|G4\n"
     "Q1|SO8|NMOS\n.4|G|input|G1\n.5|D|passive|HV\n.1|S|passive|A0\nQ2|SO8|NMOS\n"
     ".4|G|input|G2\n.5|D|passive|A0\n.1|S|passive|GND\nQ3|SO8|NMOS\n.4|G|input|G3\n"
     ".5|D|passive|HV\n.1|S|passive|B0\nQ4|SO8|NMOS\n.4|G|input|G4\n.5|D|passive|B0\n"
     ".1|S|passive|GND\nC1|C|100u\n.1||passive|HV\n.2||passive|GND\nC2|C|1u\n"
     ".1||passive|VCC\n.2||passive|GND\n",
     "decoupling U1;"},
    {"a transformer for gates is not a protection part",
     "Q1|SO8|N\n.1|G|input|G1\n.2|D|passive|+48V\n.3|S|passive|OA\nQ2|SO8|N\n"
     ".1|G|input|G2\n.2|D|passive|OA\n.3|S|passive|GND\nT1|GDT|GDT\n.1||passive|PA\n"
     ".2||passive|PB\n.3||passive|G1x\n.4||passive|OA\n.5||passive|G2x\n.6||passive|GND\n"
     "R1|R|10\n.1||passive|G1x\n.2||passive|G1\nR2|R|10\n.1||passive|G2x\n.2||passive|G2\n"
     "C1|C|10u\n.1||passive|+48V\n.2||passive|GND\nJ1|Conn|M\n.1||passive|OA\n"
     ".2||passive|GND\n",
     "?converter OA;"},
    {"a converter with five pins in one line and two grounds does not isolate",
     "U1|TO-220-5|REG0596\n.1|VIN|power_in|+12V|0|0\n.2|SW|output|SW|2540|0\n"
     ".3|GND|power_in|GND|5080|0\n.4|FB|input|+5V|7620|0\n.5|PGND|power_in|PGND|10160|0\n"
     "L1|L_1210|33u\n.1||passive|SW\n.2||passive|+5V\nD1|D_SMB|SS34\n.1|K|passive|SW\n"
     ".2|A|passive|PGND\nC1|C|10u\n.1||passive|+12V\n.2||passive|PGND\nC2|C|10u\n"
     ".1||passive|+5V\n.2||passive|PGND\n",
     "converter U1;decoupling U1;"},
    {"a load switch in a dual transistor without channel names is only a possible half bridge",
     "Q1|SOT-563|Q_Dual_NMOS_PMOS\n.1|G|input|ON\n.5|S|passive|GND\n.6|D|passive|GP\n"
     ".3|G|input|GP\n.2|S|passive|+5V\n.4|D|passive|OUT5\nU1|LQFP|MCU\n"
     ".1|VDD|power_in|+5V\n.2|VSS|power_in|GND\n.3|PA0|output|ON\nR1|R|10k\n"
     ".1||passive|+5V\n.2||passive|GP\nC1|C|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|OUT5\n.2||passive|GND\n",
     "?converter GP;?converter OUT5;decoupling U1;"},
    {"a load switch in a dual transistor with the letters N and P is not a half bridge",
     "Q1|SOT-363|BSD235C\n.1|SN|passive|GND\n.2|GN|input|ON\n.6|DN|passive|GP\n"
     ".3|DP|passive|OUT5\n.4|SP|passive|+5V\n.5|GP|input|GP\nU1|LQFP|MCU\n"
     ".1|VDD|power_in|+5V\n.2|VSS|power_in|GND\n.3|PA0|output|ON\nR1|R|10k\n"
     ".1||passive|+5V\n.2||passive|GP\nC1|C|10u\n.1||passive|+5V\n.2||passive|GND\n"
     "J1|Conn|OUT\n.1||passive|OUT5\n.2||passive|GND\n",
     "decoupling U1;"},
    {"two diodes in one part without numbers do not show the output of a converter",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\n.90|PWM|input|PWM_IN\n.99|VCC|power_in|+12V\n"
     "Q1|SOT-23|N\n.1|G|input|G\n.2|S|passive|GND\n.3|D|passive|SW\n"
     "D1|SOT-363|DIODES\n.1|A|passive|GND\n.6|K|passive|SW\n.3|A|passive|VX\n"
     ".4|K|passive|+12V\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "R9|R|10k\n.1||passive|VX\n.2||passive|+12V\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n",
     "?converter L1;gate_driver U1;decoupling U1;decoupling U1;"},
    {"two diodes in one part with numbers do not show the output of a converter",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\n.90|PWM|input|PWM_IN\n.99|VCC|power_in|+12V\n"
     "Q1|SOT-23|N\n.1|G|input|G\n.2|S|passive|GND\n.3|D|passive|SW\n"
     "D1|SOT-363|DIODES\n.1|A1|passive|GND\n.6|K1|passive|SW\n.3|A2|passive|VX\n"
     ".4|K2|passive|+12V\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "R9|R|10k\n.1||passive|VX\n.2||passive|+12V\n"
     "J8|Conn|IN\n.1||passive|PWM_IN\n",
     "?converter L1;gate_driver U1;decoupling U1;decoupling U1;"},
    {"a transistor without a known gate is only a possible switch of a converter",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|IN|input|G\n.2|S|passive|GND\n.3|D|passive|SW\n"
     "D1|D_SMA|SS34\n.2|A|passive|SW\n.1|K|passive|+12V\nL1|L|10u\n.1||passive|+3V3\n"
     ".2||passive|SW\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\nC2|C|10u\n"
     ".1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;decoupling U1;"},
    {"two source names with one pin each do not show the power source",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G|input|G\n.2|S1|passive|GND\n.3|D|passive|SW\n"
     ".4|S2|passive|GND\nD1|D_SMA|SS34\n.2|A|passive|SW\n.1|K|passive|+12V\nL1|L|10u\n"
     ".1||passive|+3V3\n.2||passive|SW\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;?gate_driver U1;decoupling U1;"},
    {"a part with one gate name on two nets does not show its transistors",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G1|input|G\n.2|S1|passive|GND\n.3|D1|passive|SW\n"
     ".4|G1|input|ON\nD1|D_SMA|SS34\n.2|A|passive|SW\n.1|K|passive|+12V\nL1|L|10u\n"
     ".1||passive|+3V3\n.2||passive|SW\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;?gate_driver U1;decoupling U1;"},
    {"a part with more than eight transistors is only a possible switch",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G1|input|G\n.2|S1|passive|GND\n.3|D1|passive|SW\n"
     ".4|G2|input|G2\n.5|S2|passive|S2\n.6|D2|passive|D2\n.7|G3|input|G3\n"
     ".8|S3|passive|S3\n.9|D3|passive|D3\n.10|G4|input|G4\n.11|S4|passive|S4\n"
     ".12|D4|passive|D4\n.13|G5|input|G5\n.14|S5|passive|S5\n.15|D5|passive|D5\n"
     ".16|G6|input|G6\n.17|S6|passive|S6\n.18|D6|passive|D6\n.19|G7|input|G7\n"
     ".20|S7|passive|S7\n.21|D7|passive|D7\n.22|G8|input|G8\n.23|S8|passive|S8\n"
     ".24|D8|passive|D8\n.25|G9|input|G9\n.26|S9|passive|S9\n.27|D9|passive|D9\n"
     "D1|D_SMA|SS34\n.2|A|passive|SW\n.1|K|passive|+12V\nL1|L|10u\n.1||passive|+3V3\n"
     ".2||passive|SW\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\nC2|C|10u\n"
     ".1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;?gate_driver U1;decoupling U1;"},
    {"a transistor with five source names does not show its power source",
     "U1|SOT-23-6|CTRL\n.1|VIN|power_in|+3V3\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|GATE|output|G\nQ1|SOT-23|N\n.1|G|input|G\n.3|D|passive|SW\n.2|S1|passive|GND\n"
     ".4|S1|passive|GND\n.5|S2|passive|GND\n.6|S3|passive|GND\n.7|S4|passive|GND\n"
     ".8|S5|passive|GND\nD1|D_SMA|SS34\n.2|A|passive|SW\n.1|K|passive|+12V\nL1|L|10u\n"
     ".1||passive|+3V3\n.2||passive|SW\nC1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter L1;?gate_driver U1;decoupling U1;"},
    {"a dual diode with a common cathode without numbers in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|DUAL\n.1|A|passive|SW\n.2|A|passive|VBUS\n.3|K|passive|VOUT\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a dual diode with a common cathode and the name first in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|DUAL\n.1|K|passive|VOUT\n.2|A|passive|VBUS\n.3|A|passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a dual diode of an unknown series without pin names in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|DUAL\n.1||passive|SW\n.2||passive|VBUS\n.3||passive|VOUT\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a dual diode BAT54C with wrong pins in a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|BAT54C\n.1||passive|VOUT\n.2||passive|VBUS\n.3||passive|SW\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a dual diode with a common anode at the supply of a step-up converter",
     "U1|SOT-23-5|TPS61040\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n"
     ".4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n"
     "L1|L|10u\n.1||passive|+3V3\n.2||passive|SW\n"
     "D1|SOT-23|CA\n.1|K1|passive|SW\n.2|K2|passive|VOUT\n.3|A|passive|VBUS\n"
     "C1|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C2|C|10u\n.1||passive|VBUS\n.2||passive|GND\n"
     "C3|C|10u\n.1||passive|VOUT\n.2||passive|GND\n"
     "R1|R|100k\n.1||passive|VOUT\n.2||passive|FB\n"
     "R2|R|10k\n.1||passive|FB\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"an ideal diode LTC4412 at a net with an automatic name is not a gate driver",
     "U1|TSOT-23-6|LTC4412xS6\n.1|VIN|power_in|Net-(BT1-+)\n.2|GND|power_in|GND\n"
     ".3|CTL|input|GND\n.4|STAT|open_collector|STAT\n.5|GATE|output|G\n.6|SENSE|input|VSYS\n"
     "Q1|SOT-23|PMOS\n.1|G|input|G\n.2|S|passive|VSYS\n.3|D|passive|Net-(BT1-+)\n"
     "J2|Conn|SYS\n.1||passive|VSYS\n.2||passive|GND\n"
     "J1|Conn|BAT\n.1||passive|Net-(BT1-+)\n.2||passive|GND\n",
     "?gate_driver U1;"},
    {"an ideal diode TPS2412 at a net with an automatic name is not a gate driver",
     "U1|SOIC-8|TPS2412D\n.1|VDD|power_in|Net-(U1-VDD)\n.2|RSET|passive|RS\n"
     ".3|FLTR|passive|FL\n.4|GND|power_in|GND\n.5|GATE|output|G\n.6|RSVD|passive|GND\n"
     ".7|C|input|VSYS\n.8|A|input|Net-(BT1-+)\n"
     "Q1|SO8|NMOS\n.4|G|input|G\n.1|S|passive|Net-(BT1-+)\n.5|D|passive|VSYS\n"
     "J2|Conn|SYS\n.1||passive|VSYS\n.2||passive|GND\n"
     "J1|Conn|BAT\n.1||passive|Net-(BT1-+)\n.2||passive|GND\n",
     "?gate_driver U1;"},
    {"an ideal diode LTC4357 without capacitors is not a gate driver",
     "U1|MSOP-8|LTC4357\n.1|IN|input|Net-(BT1-+)\n.2|GATE|output|G\n.3|GND|power_in|GND\n"
     ".4|VDD|power_in|Net-(U1-VDD)\n.5|OUT|input|VSYS\n"
     "Q1|SO8|NMOS\n.4|G|input|G\n.1|S|passive|Net-(BT1-+)\n.5|D|passive|VSYS\n"
     "J2|Conn|SYS\n.1||passive|VSYS\n.2||passive|GND\n"
     "J1|Conn|BAT\n.1||passive|Net-(BT1-+)\n.2||passive|GND\n",
     ""},
    {"a driver of a load switch with an automatic name at its output is not certain",
     "U1|SO8|MIC5014\n.1|V+|power_in|Net-(BT1-+)\n.2|INPUT|input|ON\n"
     ".3|SOURCE|passive|Net-(J2-Pin_1)\n.4|GND|power_in|GND\n.5|GATE|output|G\n"
     "Q1|SO8|NMOS\n.4|G|input|G\n.1|S|passive|Net-(J2-Pin_1)\n.5|D|passive|Net-(BT1-+)\n"
     "J2|Conn|L\n.1||passive|Net-(J2-Pin_1)\n.2||passive|GND\n.3||passive|ON\n"
     "J1|Conn|BAT\n.1||passive|Net-(BT1-+)\n.2||passive|GND\n",
     ""},
    {"a low hot-swap controller of a negative supply is not a gate driver",
     "U1|SO8|LT4250\n.1|PWRGD|output|PG\n.2|OV|input|OV\n.3|UV|input|UV\n"
     ".4|VEE|power_in|-48V\n.5|SENSE|input|SN\n.6|GATE|output|G\n.7|DRAIN|input|Net-(C1--)\n"
     ".8|VDD|power_in|GND\n"
     "Q1|D2PAK|NMOS\n.1|G|input|G\n.2|D|passive|Net-(C1--)\n.3|S|passive|SN\n"
     "R1|R|20m\n.1||passive|SN\n.2||passive|-48V\n"
     "C1|C|100u\n.1|+|passive|GND\n.2|-|passive|Net-(C1--)\n",
     "?sense_resistor R1;?decoupling U1;"},
    {"a protection against the wrong polarity at the ground of a battery is not a gate driver",
     "U1|SOT-23-5|LM74700\n.1|VCAP|passive|VC\n.2|GND|power_in|Net-(BT1--)\n.3|EN|input|+12V\n"
     ".4|CATHODE|input|GND\n.5|GATE|output|G\n.6|ANODE|input|Net-(BT1--)\n"
     "Q1|SO8|NMOS\n.4|G|input|G\n.1|S|passive|GND\n.5|D|passive|Net-(BT1--)\n"
     "J1|Conn|BAT\n.1||passive|+12V\n.2||passive|Net-(BT1--)\n",
     "?gate_driver U1;"},
    {"an inverting converter whose diode has no pin names is not certain",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n.1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n"
     ".3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n.1||passive|SWN\n.2||passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n.1||passive|-15V\n.2||passive|FBN\n",
     "?converter U1;decoupling U1;"},
    {"an inverting converter with an unknown pin at its switch net is not certain",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n.1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n"
     ".3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n.1|K|passive|SWN\n.2|A|passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n.1||passive|-15V\n.2||passive|FBN\n"
     "U2|SOIC-8|X100\n.1|QX|passive|SWN\n.2|QY|passive|QY\n.3|GND|power_in|GND\n",
     "?converter U1;decoupling U1;"},
    {"a switch pin with a coil and a diode to ground is not a certain inverting converter",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n.1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n"
     ".3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n.1|K|passive|SWN\n.2|A|passive|GND\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n.1||passive|-15V\n.2||passive|FBN\n",
     "?converter U1;decoupling U1;"},
    {"an inductor to a net that only a pin calls ground is not a certain inverting converter",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n.1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n"
     ".3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SWN\n.2||passive|Net-(L1-2)\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n.1|K|passive|SWN\n.2|A|passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n.1||passive|-15V\n.2||passive|FBN\n"
     "U2|SOIC-8|X100\n.1|GND|power_in|Net-(L1-2)\n.2|IO|bidirectional|QY\n",
     "?converter U1;decoupling U1;"},
    {"an inverting converter with a transistor that a processor drives is not certain",
     "U1|QFP|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA0|bidirectional|GX\n"
     ".4|SW|passive|SWN\n.5|FB|input|FBN\n"
     "Q1|SOT-23|PMOS\n.1|G|input|GX\n.2|S|passive|+5V\n.3|D|passive|SWN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n.1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n.1|K|passive|SWN\n.2|A|passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n.1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n.1||passive|-15V\n.2||passive|FBN\n",
     "?converter U1;?decoupling U1;"},
    {"a half bridge with an unknown pin of another IC at its middle is not certain",
     "U1|SOIC-8|DRV0104\n.1|VCC|power_in|+12V|0|0|600|600\n.2|IN|input|IN|0|1270|600|600\n"
     ".3|SD|input|EN|0|2540|600|600\n.4|COM|passive|GND|0|3810|600|600\n"
     ".5|LO|output|LO|6000|3810|600|600\n.6|VS|passive|OUTA|6000|2540|600|600\n"
     ".7|HO|output|HO|6000|1270|600|600\n.8|VB|passive|VB|6000|0|600|600\n"
     "C2|C|1u\n.1||passive|+12V\n.2||passive|GND\n"
     "C3|C|100u\n.1||passive|+24V_SW\n.2||passive|GND\n"
     "Q1|TO-252|N\n.1|G|input|HO\n.2|D|passive|+24V_SW\n.3|S|passive|OUTA\n"
     "Q2|TO-252|N\n.1|G|input|LO\n.2|D|passive|OUTA\n.3|S|passive|GND\n"
     "J1|CONN|M\n.1||passive|OUTA\n.2||passive|GND\n.3||passive|+24V_SW\n"
     "J8|Conn|IN\n.1||passive|IN\n"
     "C91|C|100n\n.1||passive|VB\n.2||passive|OUTA\n"
     "U2|SOIC-8|X100\n.1|QX|passive|OUTA\n.2|QY|passive|QY\n.3|GND|power_in|GND\n",
     "?converter OUTA;?gate_driver U1;gate_driver U1;decoupling U1;"},
    {"a driver with a negative supply pin at the source and no capacitor there is not certain",
     "U1|SOIC-8|UCC5320SC\n.1|VCC1|power_in|+3V3\n.2|IN+|input|P\n.3|IN-|input|GND\n"
     ".4|GND1|power_in|GND\n.5|VCC2|power_in|+15V\n.6|OUTH|output|G\n.8|VEE2|power_in|SRC\n"
     "Q1|SO8|N\n.1|S|passive|SRC\n.4|G|input|G\n.5|D|passive|LD\n"
     "R1|R|5m\n.1||passive|SRC\n.2||passive|GND\n"
     "C1|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "C2|C|1u\n.1||passive|+3V3\n.2||passive|GND\n"
     "J1|Conn|X\n.1||passive|LD\n.2||passive|P\n",
     "?gate_driver U1;?sense_resistor R1;decoupling U1;decoupling U1;"},
    {"the supplies of an amplifier without a ground pin are only possible",
     "U1|SOIC-8|TL072\n.1||output|OUT\n.2|-|input|INV\n.3|+|input|INP\n.4|V-|power_in|-12V\n"
     ".8|V+|power_in|+12V\n"
     "C1|C|100n\n.1||passive|+12V\n.2||passive|GND\n"
     "C2|C|100n\n.1||passive|-12V\n.2||passive|GND\n",
     "?decoupling U1;?decoupling U1;"},
    {"a large pad at the side of a footprint with an unknown word is only a possible thermal pad",
     "U1|Module:STEPPER_8|DRV\n.1|A1|input|A1|-1400|-600|600|300\n"
     ".2|A2|input|A2|-1400|600|600|300\n.3|B1|output|B1|-1400|1800|600|300\n"
     ".4|B2|output|B2|-1400|3000|600|300\n.9|GND|passive|GND|4000|8000|1800|1800\n",
     "?thermal_pad U1;"},
    {"a crystal between two ICs without the names of oscillator pins is only possible",
     "U1|QFP|X100\n.1|GND|power_in|GND\n.5|P1|bidirectional|XA\n.6|P2|bidirectional|XB\n"
     "U2|QFP|X100\n.1|GND|power_in|GND\n.5|P1|bidirectional|XA\n.6|P2|bidirectional|PX\n"
     "Y1|Crystal:Crystal_SMD_3225-4Pin|16MHz\n.1|1|passive|XA\n.2|2|passive|GND\n"
     ".3|3|passive|XB\n.4|4|passive|GND\n"
     "C1|C|12p\n.1||passive|XA\n.2||passive|GND\n"
     "C2|C|12p\n.1||passive|XB\n.2||passive|GND\n",
     "?crystal Y1;"},
    {"a memory whose data lines go to different parts gives only a possible lane",
     "U2|BGA|DDR\n.1|DQ0|bidirectional|/D0\n.2|DQ1|bidirectional|/D1\n"
     ".3|DQ2|bidirectional|/D2\n.4|DQ3|bidirectional|/D3\n.5|DQ4|bidirectional|/D4\n"
     ".6|DQ5|bidirectional|/D5\n.7|DQ6|bidirectional|/D6\n.8|DQ7|bidirectional|/D7\n"
     ".21|DQS|bidirectional|/DQS_P\n.22|DQS#|bidirectional|/DQS_N\n"
     "J1|Conn|X\n.1||passive|/D0\n"
     "J2|Conn|X\n.1||passive|/D1\n"
     "J3|Conn|X\n.1||passive|/D2\n"
     "J4|Conn|X\n.1||passive|/D3\n"
     "J5|Conn|X\n.1||passive|/D4\n"
     "J6|Conn|X\n.1||passive|/D5\n"
     "J7|Conn|X\n.1||passive|/D6\n"
     "J8|Conn|X\n.1||passive|/D7\n",
     "?memory_lane U2;"},
    {"an IC whose input pin and output pin are not at the inductor is only a possible converter",
     "U1|QFN|TPS54\n.1|VIN|power_in|+12V\n.2|SW|output|SA\n.3|PGND|power_in|GND\n"
     ".4|FB|input|F1\n.5|VOUT|input|+1V8\n"
     "C1|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
     "L1|L|10u\n.1||passive|SA\n.2||passive|+3V3\n"
     "C5|C|10u\n.1||passive|+3V3\n.2||passive|GND\n"
     "C6|C|10u\n.1||passive|+1V8\n.2||passive|GND\n"
     "R3|R|10k\n.1||passive|+1V8\n.2||passive|F1\n"
     "R4|R|10k\n.1||passive|F1\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"an amplifier whose only capacitor goes to the ground of its input is only possible",
     "U1|SOT-23-5|MCP6001\n.1|OUT|output|OUT\n.2|V-|power_in|AGND\n.3|+|input|GND\n"
     ".4|-|input|OUT\n.5|V+|power_in|+5V\n"
     "C2|C|100n\n.1||passive|+5V\n.2||passive|GND\n",
     "?decoupling U1;"},
    {"a supply with capacitors to two grounds of its IC is only possible",
     "U1|SOIC-8|CHIP\n.1|VDD|power_in|+3V3\n.2|GND|power_in|GND\n.3|VSS|power_in|GNDD\n"
     "C1|C|100n\n.1||passive|+3V3\n.2||passive|GND\nC2|C|100n\n.1||passive|+3V3\n.2||passive|GNDD\n",
     "?decoupling U1;"},
    {"a step-down converter with its input capacitor at another ground is only possible",
     "U1|SOT-23|BUCK|s1|0|0|0\n.1|SW|output|SW\n.2|PGND|power_in|PGND\n.3|FB|input|FB\n.4|AGND|power_in|GND\n"
     ".5|VIN|power_in|+12V\n.6|EN|input|+12V\n"
     "L1|L|10u|s1|3000|0|0\n.1||passive|SW\n.2||passive|+3V3\n"
     "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|33k\n.1||passive|+3V3\n.2||passive|FB\n"
     "C4|C|22u|s1|5000|0|0\n.1||passive|+3V3\n.2||passive|PGND\n"
     "C1|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a step-down converter with two equal ground pins on two nets is only possible",
     "U1|SOT-23|BUCK\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|VSS|power_in|GNDD\n.5|VIN|power_in|+12V\n"
     "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\n"
     "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|33k\n.1||passive|+3V3\n.2||passive|FB\n"
     "C4|C|22u\n.1||passive|+3V3\n.2||passive|GND\nC1|C|10u\n.1||passive|+12V\n.2||passive|GND\n",
     "?converter U1;decoupling U1;"},
    {"a charger whose output has no known pin is only possible",
     "U1|WQFN-24|CHG0001\n.1|VBUS|power_in|VBUS\n.15|SYS|passive|VSYS\n.17|PGND|power_in|GND\n.19|SW|power_out|SW\n"
     ".23|PMID|power_out|PM\n"
     "L1|L|2u2\n.1||passive|SW\n.2||passive|VSYS\n"
     "C1|C|1u\n.1||passive|VBUS\n.2||passive|GND\nC2|C|10u\n.1||passive|PM\n.2||passive|GND\nC3|C|22u\n.1||passive|VSYS\n.2||passive|GND\n",
     "?converter U1;decoupling U1;decoupling U1;"},
    {"a step-up converter with an unknown pin beside its output is only possible",
     "U1|SOT-89|STEPUP\n.1|GND|power_in|GND\n.2|VOUT|power_out|+3V3\n.3|LX|passive|SW\n.4|XYZ|passive|VX\n"
     "L1|L|47u\n.1||passive|SW\n.2||passive|VBAT\n"
     "C1|C|10u\n.1||passive|VBAT\n.2||passive|GND\nC2|C|22u\n.1||passive|+3V3\n.2||passive|GND\nR1|R|10k\n.1||passive|VX\n.2||passive|VCTL\n",
     "?converter U1;"},
    {"an oscillator whose output goes to two ICs is only possible",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz\n.2|GND|power_in|GND\n.3|OUT|output|OSC\n.4|VDD|power_in|+3V3\n"
     "U1|BGA|FPGA\n.1|GND|power_in|GND\n.5|IO_1|bidirectional|OSC\n"
     "U2|QFN|PHY\n.1|GND|power_in|GND\n.9|IO_7|bidirectional|OSC\n",
     "?crystal X1;"},
    {"a crystal at the oscillator pins of two ICs is only possible",
     "U1|QFP|MCU\n.1|VSS|power_in|GND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "U2|QFP|MCU\n.1|VSS|power_in|GND\n.5|XIN|input|XA\n.6|XOUT|output|XB\n"
     "Y1|Crystal:Crystal_SMD_3225|16MHz\n.1|1|passive|XA\n.2|2|passive|XB\n",
     "?crystal Y1;"},
    {"a supply with an analog pin and no analog ground is only possible",
     "U1|SOIC-8|CHIP\n.1|VDD|power_in|+3V3\n.2|AVDD|power_in|+3V3\n.3|GND|power_in|GND\n.4|DGND|power_in|GNDD\n"
     "C1|C|100n\n.1||passive|+3V3\n.2||passive|GND\nC2|C|100n\n.1||passive|+3V3\n.2||passive|GNDD\n",
     "?decoupling U1;"},
    {"a supply with capacitors to nine grounds of its IC is only possible",
     "U1|SOIC-16|CHIP\n.20|VDD|power_in|+3V3\n"
     ".1|VSS1|power_in|GND1\n"
     ".2|VSS2|power_in|GND2\n"
     ".3|VSS3|power_in|GND3\n"
     ".4|VSS4|power_in|GND4\n"
     ".5|VSS5|power_in|GND5\n"
     ".6|VSS6|power_in|GND6\n"
     ".7|VSS7|power_in|GND7\n"
     ".8|VSS8|power_in|GND8\n"
     ".9|VSS9|power_in|GND9\n"
     "C1|C|1u\n.1||passive|+3V3\n.2||passive|GND1\n"
     "C2|C|1u\n.1||passive|+3V3\n.2||passive|GND2\n"
     "C3|C|1u\n.1||passive|+3V3\n.2||passive|GND3\n"
     "C4|C|1u\n.1||passive|+3V3\n.2||passive|GND4\n"
     "C5|C|1u\n.1||passive|+3V3\n.2||passive|GND5\n"
     "C6|C|1u\n.1||passive|+3V3\n.2||passive|GND6\n"
     "C7|C|1u\n.1||passive|+3V3\n.2||passive|GND7\n"
     "C8|C|1u\n.1||passive|+3V3\n.2||passive|GND8\n"
     "C9|C|1u\n.1||passive|+3V3\n.2||passive|GND9\n",
     "?decoupling U1;"},
    {"an oscillator at two ICs with one oscillator pin is only possible",
     "X1|Oscillator:Oscillator_SMD_4Pin|25MHz\n.2|GND|power_in|GND\n.3|OUT|output|OSC\n.4|VDD|power_in|+3V3\n"
     "U1|QFP|MCU\n.1|GND|power_in|GND\n.5|XIN|input|OSC\n"
     "U2|QFN|PHY\n.1|GND|power_in|GND\n.9|IO_7|bidirectional|OSC\n",
     "?crystal X1;"}
};
const unsigned recognise_decoy_count = sizeof recognise_decoys / sizeof recognise_decoys[0];

/* A person or agent wrote these lists from the circuits, not from a result. */
const RecogniseObjects recognise_objects[] = {
    {"buck converter", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.5 S:U1.2 S:C1.2 V:SW1"},
    {"buck converter", CP_OBL_SWITCHING_NODE_AREA,
     "S:SW1"},
    {"buck converter", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB A:SW1 A:L1"},
    {"buck converter", CP_OBL_CURRENT_COPPER_WIDTH,
     "S:VIN"},
    {"buck converter", CP_OBL_CURRENT_COPPER_WIDTH,
     "S:+3V3"},
    {"buck converter", CP_OBL_DECOUPLING_PIN_DISTANCE,
     "S:C1.1 V:U1.5 R:GND"},
    {"buck converter", CP_OBL_DECOUPLING_OWN_GROUND_VIA,
     "S:C1.2 R:GND"},
    {"buck converter", CP_OBL_DECOUPLING_THIN_CONNECTION,
     "S:C1.1 S:C1.2"},
    {"boost converter with a diode", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:D1.1 S:D1.2 S:U1.1 S:U1.2 S:C2.2 V:Net-(D1-A)"},
    {"buck-boost converter with two switch nodes", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.3 S:U1.5 S:C1.2 V:/LX1"},
    {"half bridge with a gate driver and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:R3.1 S:R3.2 S:C1.2 V:PHASE"},
    {"half bridge with a gate driver and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.6 S:R1.1 S:R1.2 S:Q1.4 S:Q1.1 S:U1.5"},
    {"half bridge with a gate driver and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.4 S:R2.1 S:R2.2 S:Q2.4 S:Q2.1 S:R3.1 S:R3.2 S:U1.3"},
    {"half bridge with a gate driver and a shunt", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R3.1 S:R3.2 V:U2.3 V:U2.4"},
    {"half bridge for a motor", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"half bridge in one dual transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"crystal with load capacitors", CP_OBL_OSCILLATOR_CHIP_DISTANCE,
     "S:Y1.1 V:U1.5 S:Y1.3 V:U1.6"},
    {"crystal with load capacitors", CP_OBL_OSCILLATOR_GROUND_GAPS,
     "S:Y1 S:C1 S:C2 S:XI S:XO R:GND"},
    {"crystal with load capacitors", CP_OBL_OSCILLATOR_OTHER_SIDE,
     "S:Y1 S:C1 S:C2 S:XI S:XO V:U1"},
    {"crystal with load capacitors", CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
     "S:Y1 S:C1 S:C2 S:XI S:XO"},
    {"crystal with a drive resistor", CP_OBL_OSCILLATOR_CHIP_DISTANCE,
     "S:Y1.1 V:U1.5 S:Y1.2 V:U1.6"},
    {"oscillator module", CP_OBL_OSCILLATOR_CHIP_DISTANCE,
     "S:X1.3 V:U1.5"},
    {"USB pair with series resistors and protection", CP_OBL_PAIR_GAP,
     "S2:MCU_DP S1:MCU_DM S2:USB_DP S1:USB_DN"},
    {"USB pair with series resistors and protection", CP_OBL_MATCHING_PAIR_SKEW,
     "S2:MCU_DP S1:MCU_DM S2:USB_DP S1:USB_DN"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_PATH_ORDER,
     "S:U2.1 V:J1.A6"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_PATH_ORDER,
     "S:U2.3 V:J1.A7"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
     "S:U2.2 R:GND"},
    {"CAN pair with a choke", CP_OBL_PAIR_GAP,
     "S1:CANH S2:CANL S1:CAN_H_IC S2:CAN_L_IC"},
    {"CAN pair with a choke", CP_OBL_PROTECTION_FILTER_COUPLING,
     "S:L1.1 V:L1.2 S:L1.3 V:L1.4"},
    {"thermal pad", CP_OBL_HEAT_PAD_VIAS,
     "S:U1.9"},
    {"clock and reset", CP_OBL_CRITICAL_LAYERS,
     "S:SCK"},
    {"clock and reset", CP_OBL_CRITICAL_RESET_EDGE_DISTANCE,
     "S:NRST"},
    {"optocoupler", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 R:24V_IN R:GND"},
    {"digital isolator with two grounds", CP_OBL_ISOLATION_CREEPAGE,
     "S:U1 R:GND R:GNDISO"},
    {"converter with three channels", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C4.1 S:U1.10 S:U1.12 S:C4.2 V:LX_A"},
    {"converter with three channels", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C4.1 S:U1.7 S:U1.5 S:C4.2 V:LX_B"},
    {"converter with three channels", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C4.1 S:U1.19 S:U1.1 S:C4.2 V:LX_C"},
    {"converter with three channels", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB_A A:LX_A A:L1"},
    {"converter with three channels", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB_B A:LX_B A:L2"},
    {"converter with three channels", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB_C A:LX_C A:L3"},
    {"converter with quiet and power pins", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.11 S:U1.15 S:C1.2 V:SW1"},
    {"two current monitors on one supply", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R1.1 S:R1.2 V:U1.1 V:U1.2"},
    {"two current monitors on one supply", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U2.1 V:U2.2"},
    {"low-side shunt and another IC with a grounded select pin", CP_OBL_SENSE_UNPAIRED_LENGTH,
     "S:R1.1 S:R1.2 V:U2.1"},
    {"isolator with an isolated supply module", CP_OBL_ISOLATION_CLEARANCE,
     "S:PS1 S:U1 R:GND R:GND_ISO"},
    {"dual transistor with a gate driver", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:Q1.4 S:Q1.3 S:U1.6"},
    {"dual transistor with a gate driver", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.3 S:Q1.2 S:Q1.1 S:U1.5"},
    {"memory with a mask pin that has a second name", CP_OBL_MATCHING_GROUP_SPREAD,
     "S:/D0 S:/D1 S:/D2 S:/D3 S:/D4 S:/D5 S:/D6 S:/D7 S:/DM S:/DQS_P S:/DQS_N"},
    {"memory with a mask pin that has a second name", CP_OBL_IMPEDANCE_SINGLE,
     "S:/D0 S:/D1 S:/D2 S:/D3 S:/D4 S:/D5 S:/D6 S:/D7 S:/DM"},
    {"regulator with a tab", CP_OBL_HEAT_COPPER_AREA,
     "S:U1.2"},
    {"oscillator module", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
     "S:MCLK"},
    {"buck-boost converter with two switch nodes", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.4 S:U1.5 S:C2.2 V:/LX2"},
    {"two transistors in one part with a pin that has two names", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:Q1.4 S:Q1.3 S:U1.6"},
    {"two transistors in one part with a pin that has two names", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.3 S:Q1.2 S:Q1.1 S:U1.4"},
    {"two transistors in one part with the joined pin first", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:Q1.2 S:Q1.1 S:U1.6"},
    {"two transistors in one part with the joined pin first", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.3 S:Q1.4 S:Q1.5 S:U1.4"},
    {"one monitor for three shunts at one supply", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R1.1 S:R1.2 V:U1.11 V:U1.1"},
    {"one monitor for three shunts at one supply", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U1.13 V:U1.2"},
    {"one monitor for three shunts at one supply", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R3.1 S:R3.2 V:U1.8 V:U1.7"},
    {"one monitor for two shunts at ground", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R1.1 S:R1.2 V:U1.4 V:U1.3"},
    {"one monitor for two shunts at ground", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U1.2 V:U1.1"},
    {"converter with a fixed output", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     NULL},
    {"converter with a fixed output", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.3 S:U1.4 S:C1.2 V:SW1"},
    {"converter with an output pin and a diode", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.1 S:U1.2 S:D1.1 S:D1.2 S:C1.2 V:SWOUT"},
    {"converter with an output pin and a diode", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SWOUT A:L1"},
    {"converter in a controller with other supply pins", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.52 S:U1.50 S:C1.2 V:LXN"},
    {"converter in a controller with other supply pins", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     NULL},
    {"converter with the name of a voltage regulator", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.50 S:U1.49 S:C1.2 V:LXN"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.3 S:U1.5 S:C1.2 V:/LX1"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.4 S:U1.5 S:C2.2 V:/LX2"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_SWITCHING_NODE_AREA,
     "S:/LX1"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_SWITCHING_NODE_AREA,
     "S:/LX2"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:/LX1 A:/LX2 A:L1"},
    {"buck-boost converter with the inductor in the other direction", CP_OBL_CURRENT_COPPER_WIDTH,
     "S:+3V3"},
    {"buck-boost converter with four transistors", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:C1.2 V:/SWA"},
    {"buck-boost converter with four transistors", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:Q3.5 S:Q3.1 S:Q4.5 S:Q4.1 S:C2.2 V:/SWB"},
    {"two channels and one input without a capacitor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.3 S:U1.5 S:C1.2 V:LXB"},
    {"oscillator module with a series resistor", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
     "S:MOUT"},
    {"oscillator module with a series resistor", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
     "S:CLKR"},
    {"input of the third channel and a logic supply", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.12 S:U1.40 S:C1.2 V:LXC"},
    {"oscillator behind a series resistor", CP_OBL_CRITICAL_LAYERS,
     "S:OSC_A"},
    {"clock through a series resistor", CP_OBL_CRITICAL_LAYERS,
     "S:CKA"},
    {"clock through a series resistor", CP_OBL_CRITICAL_LAYERS,
     "S:CKB"},
    {"supply module with a hyphen in its value", CP_OBL_ISOLATION_CLEARANCE,
     "S:PS1 R:GND R:GND_ISO"},
    {"converter with a feedback pin and an output sense pin", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SW1 A:L1"},
    {"converter with the output sense pin first", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SW1 A:L1"},
    {"two amplifiers with the same pin names and two shunts at ground", CP_OBL_SENSE_OFF_PAD_STARTS,
     NULL},
    {"two amplifiers with the same pin names directly at two shunts", CP_OBL_SENSE_OFF_PAD_STARTS,
     NULL},
    {"monitor with the channel number after the sign", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R1.1 S:R1.2 V:U1.12 V:U1.11"},
    {"monitor with the channel number after the sign", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U1.15 V:U1.14"},
    {"monitor with the channel number after the sign", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R3.1 S:R3.2 V:U1.2 V:U1.1"},
    {"monitor with the channel number after the sign", CP_OBL_DECOUPLING_PIN_DISTANCE,
     NULL},
    {"boost converter with a battery pin", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.1 S:U1.5 S:C2.2 V:SW1"},
    {"boost converter with a battery pin", CP_OBL_CURRENT_COPPER_WIDTH,
     "S:+5V"},
    {"boost converter with a battery pin", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SW1 A:L1"},
    {"boost converter with three pins", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.1 S:U1.3 S:C2.2 V:SW1"},
    {"boost converter with the switch pin L", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.4 S:U1.3 S:C2.2 V:SW1"},
    {"step-down converter with an emitter pin", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.1 S:U1.2 S:D1.1 S:D1.2 S:C1.2 V:SW1"},
    {"step-down converter with an emitter pin", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SW1 A:L1"},
    {"step-up converter with a collector pin", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:D1.1 S:D1.2 S:U1.1 S:U1.2 S:C2.2 V:SW1"},
    {"step-down converter with a source pin", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"inverting converter in one IC", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"inverting converter in one IC", CP_OBL_SWITCHING_NODE_AREA,
     "S:SWN"},
    {"inverting converter in one IC", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FBN A:SWN A:L1"},
    {"full-bridge driver with letters before the output names", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.11 S:Q1.4 S:Q1.1 S:U1.12"},
    {"full-bridge driver with letters before the output names", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.13 S:Q2.4 S:Q2.1 S:U1.14"},
    {"clock between two parts with an analog and a digital ground", CP_OBL_CRITICAL_SPACING,
     "S:BCLK R:GND"},
    {"clock between two parts with an analog and a digital ground", CP_OBL_RETURN_GROUND_VIA_DISTANCE,
     "S:BCLK R:GND"},
    {"clock between two parts with an analog and a digital ground", CP_OBL_RETURN_PLANE_CROSSINGS,
     "S:BCLK"},
    {"USB pair with series resistors and protection", CP_OBL_PAIR_SPACING,
     "S2:MCU_DP S1:MCU_DM S2:USB_DP S1:USB_DN R:GND"},
    {"USB pair with series resistors and protection", CP_OBL_RETURN_MISSING_GROUND_VIA,
     "S:MCU_DP S:MCU_DM S:USB_DP S:USB_DN R:GND"},
    {"crystal with load capacitors", CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
     "S:Y1 S:C1 S:C2 S:XI S:XO R:GND"},
    {"memory with a mask pin that has a second name", CP_OBL_RETURN_GROUND_VIA_DISTANCE,
     "S:/D0 S:/D1 S:/D2 S:/D3 S:/D4 S:/D5 S:/D6 S:/D7 S:/DM S:/DQS_P S:/DQS_N R:GND"},
    {"crystal on a board with a connector that has another reference", CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE,
     "S:Y1 S:XI S:XO A:X1"},
    {"crystal on a board with a connector that has another reference", CP_OBL_OSCILLATOR_GROUND_GAPS,
     "S:Y1 S:XI S:XO R:GND"},
    {"two optocouplers and a capacitor across one barrier", CP_OBL_ISOLATION_CLEARANCE,
     "S:C1 S:U1 S:U2 R:EARTH R:GND"},
    {"two optocouplers and a capacitor across one barrier", CP_OBL_ISOLATION_CREEPAGE,
     "S:C1 S:U1 S:U2 R:EARTH R:GND"},
    {"two optocouplers and a capacitor across one barrier", CP_OBL_ISOLATION_BRIDGES,
     "S:C1 S:U1 S:U2 R:EARTH R:GND"},
    {"two optocouplers with their inputs on one connector", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 S:U2 R:GND R:IN1"},
    {"buck controller with a shunt at the low transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:R9.1 S:R9.2 S:C1.2 V:SW"},
    {"buck controller with a shunt at the low transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.15 S:Q2.4 S:Q2.1 S:R9.1 S:R9.2 S:U1.14"},
    {"buck-boost controller with four transistors and one shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:Q4.5 S:Q4.1 S:Q3.5 S:Q3.1 S:R9.1 S:R9.2 S:C2.2 V:SW2"},
    {"dual motor driver with a shunt for each bridge", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R3.1 S:R3.2 V:U1.3"},
    {"dual motor driver with a shunt for each bridge", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R4.1 S:R4.2 V:U1.6"},
    {"step-up controller without a pin on the switch net", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB A:SW A:L1"},
    {"step-up controller with an output pin OUTPUT", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:FB A:SW A:L1"},
    {"step-up controller with an output pin OUTPUT", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.6 S:R5.1 S:R5.2 S:Q1.4 S:Q1.1 S:R3.1 S:R3.2 S:U1.5"},
    {"two converters beside a supply for the logic", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"converter with a known supply only for the logic", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"converter in a radio with its own supply pin", CP_OBL_GENERAL_PERSON_CHECK,
     "S:U1.27 A:VLX A:L1"},
    {"isolated supply with four pins in one line", CP_OBL_ISOLATION_CLEARANCE,
     "S:PS1 S:U1 R:GND R:GNDISO"},
    {"isolated supply with its input at one end of the two rows", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 S:U9 R:GND R:GNDISO"},
    {"memory lane with another text before the pin names", CP_OBL_IMPEDANCE_SINGLE,
     "S:DDR3_DQ0 S:DDR3_DQ1 S:DDR3_DQ2 S:DDR3_DQ3 S:DDR3_DQ4 S:DDR3_DQ5 S:DDR3_DQ6 "
     "S:DDR3_DQ7 S:DDR3_DM0"},
    {"tab of the low transistor on a switch net with a voltage in its name", CP_OBL_HEAT_PLANE_CONTACT,
     NULL},
    {"tab of the low transistor on a switch net with a voltage in its name", CP_OBL_HEAT_PAD_VIAS,
     NULL},
    {"gate driver with a logic ground and a power return", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.1 S:R2.1 S:R2.2 S:Q2.1 S:Q2.3 S:U1.2"},
    {"gate driver with a power return and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.1 S:R2.1 S:R2.2 S:Q2.1 S:Q2.3 S:R9.1 S:R9.2 S:U1.13"},
    {"gate driver with an unused input and an unused return at ground", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.5 S:Q1.1 S:Q1.3 S:U1.4"},
    {"high-side output that drives a transistor at ground", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:Q1.1 S:Q1.3 S:U1.6"},
    {"gate driver with one ground pin for each output", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.10 S:Q2.1 S:Q2.3 S:U1.9"},
    {"gate driver whose return pin has an unknown name", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"current sensor with an isolated current path", CP_OBL_ISOLATION_CLEARANCE,
     "S:U2 R:GND R:IA"},
    {"half bridge with a shunt between two ground nets", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:R9.1 S:R9.2 S:C1.2 V:SW"},
    {"half bridge with a shunt between two ground nets", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.5 S:Q2.4 S:Q2.1 S:R9.1 S:R9.2 S:U1.4"},
    {"half bridge on a switched supply", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C3.1 S:Q1.2 S:Q1.3 S:Q2.2 S:Q2.3 S:C3.2 V:OUTA"},
    {"converter with a clamp diode before its own diode", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:U1.2 S:U1.8 S:D2.1 S:D2.2 S:C1.2 V:PH"},
    {"optocoupler with two outputs on two grounds", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 R:GND R:GND_A"},
    {"optocoupler with two outputs on two grounds", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 R:GND R:GND_B"},
    {"isolated gate driver with two isolated grounds", CP_OBL_ISOLATION_BRIDGES,
     "S:U1 R:GND R:GND_B"},
    {"converter with a module name and two grounds", CP_OBL_ISOLATION_CLEARANCE,
     NULL},
    {"half bridge of transistors with a source pin for the driver", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:Q1.4 S:Q1.3 S:U1.5"},
    {"half bridge of transistors with a source pin for the driver", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.1 S:Q2.1 S:Q2.2 S:U1.2"},
    {"half bridge of transistors with a source pin for the driver", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.1 S:Q1.2 S:Q2.5 S:Q2.3 S:C1.2 V:SW"},
    {"dual transistor with one pin for an emitter and a collector", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.7 S:R1.1 S:R1.2 S:Q1.2 S:Q1.3 S:U1.5"},
    {"step-up converter whose driver source has another ground net", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:D1.1 S:D1.2 S:Q1.8 S:Q1.3 S:C1.2 V:DR"},
    {"transistor with a thermistor pin at ground and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.5 S:Q1.1 S:Q1.3 S:R1.1 S:R1.2 S:U1.4"},
    {"transistor with a diode at ground in its package and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.5 S:Q1.5 S:Q1.4 S:R1.1 S:R1.2 S:U1.4"},
    {"half-bridge module with a thermistor pin at ground and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.1 S:Q1.7 S:R1.1 S:R1.2 S:C1.2 V:SW"},
    {"half-bridge module with a thermistor pin at ground and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.1 S:Q1.5 S:Q1.7 S:R1.1 S:R1.2 S:U1.2"},
    {"step-up converter whose driver source has another ground net and a shunt", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:D1.1 S:D1.2 S:Q1.1 S:Q1.2 S:R3.1 S:R3.2 S:C1.2 V:DR"},
    {"three-phase module with a shunt and a thermistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     NULL},
    {"three-phase module with the numbers of its transistors", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.7 S:Q1.12 S:C1.2 V:PH2"},
    {"supply module of a known series with a bead at its input", CP_OBL_ISOLATION_CLEARANCE,
     "S:U1 R:GND R:GND_ISO"},
    {"half-bridge module with one source pin for the driver of its low transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.1 S:Q1.4 S:Q1.6 S:U1.2"},
    {"half-bridge module with one source pin for the driver of its low transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.1 S:Q1.5 S:R1.1 S:R1.2 S:C1.2 V:SW"},
    {"step-down converter with a transistor that detects its switch net", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q3.5 S:Q3.1 S:C1.2 V:SW"},
    {"a dual diode BAT54C without pin names in a step-up converter", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C3.1 S:D1.3 S:D1.1 S:U1.1 S:U1.2 S:C3.2 V:SW"},
    {"a dual diode BAV99 with the wrong names of its symbol", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C3.1 S:D1.2 S:D1.3 S:U1.1 S:U1.2 S:C3.2 V:SW"},
    {"a dual diode with a common anode at the switch net of a step-up converter", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:D1.2 S:D1.3 S:U1.1 S:U1.2 S:C2.2 V:SW"},
    {"two separate diodes with other pairs in one part of a step-up converter", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C3.1 S:D1.4 S:D1.3 S:U1.1 S:U1.2 S:C3.2 V:SW"},
    {"isolated gate driver with a floating side", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:U1.6 S:R1.1 S:R1.2 S:Q1.4 S:Q1.1 S:U1.8"},
    {"amplifier with a nearer capacitor to another ground", CP_OBL_DECOUPLING_PIN_DISTANCE,
     "S:C1.1 V:U1.5 R:AGND"},
    {"amplifier with a nearer capacitor to another ground", CP_OBL_DECOUPLING_OWN_GROUND_VIA,
     "S:C1.2 R:AGND"},
    {"amplifier with a nearer capacitor to another ground", CP_OBL_DECOUPLING_THIN_CONNECTION,
     "S:C1.1 S:C1.2"},
    {"converter from analog to digital with one supply and two grounds", CP_OBL_DECOUPLING_PIN_DISTANCE,
     "S:C2.1 V:U1.1 R:AGND"},
    {"converter from analog to digital with one supply and two grounds", CP_OBL_DECOUPLING_PIN_DISTANCE,
     "S:C1.1 V:U1.2 R:GND"},
    {"step-down converter with a nearer capacitor to the analog ground", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:U1.5 S:U1.2 S:C2.2 V:SW"},
    {"step-up converter with two grounds at its output", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C2.1 S:D1.1 S:D1.2 S:U1.1 S:U1.2 S:C2.2 V:SW"},
    {"half bridge with a sense resistor between two grounds", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:R9.1 S:R9.2 S:C1.2 V:SW"},
    {"clock between two parts without a common ground", CP_OBL_RETURN_PLANE_CROSSINGS,
     "S:BCLK"},
    {"step-down converter with an FB pin for the compensation", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:INV A:SW A:L1"},
    {"step-down converter with an FB pin for the compensation, with its other pin first", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     "S:INV A:SW A:L1"},
    {"step-down converter whose output pin reads the output, not its FB pin", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     NULL},
    {"step-down converter with two feedback pins that fit equally", CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
     NULL},
    {"step-down controller whose limit pin reads the input and whose divider has two upper resistors",
     CP_OBL_SWITCHING_FEEDBACK_DISTANCE, NULL},
    {"step-down controller whose limit pin reads the input and whose divider starts behind a ferrite bead",
     CP_OBL_SWITCHING_FEEDBACK_DISTANCE, NULL},
    {"step-down controller whose limit pin reads the input and whose FB pin reads the output",
     CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:FB A:SW A:L1"},
    {"inverting controller with a P transistor whose limit pin reads the input",
     CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:FB A:SW A:L1"},
    {"inverting controller with a P transistor whose limit pin reads the input and whose divider has two upper resistors",
     CP_OBL_SWITCHING_FEEDBACK_DISTANCE, NULL}
};

const unsigned recognise_objects_count =
    (unsigned)(sizeof recognise_objects / sizeof recognise_objects[0]);

/* Read from the circuits by hand: the net behind the inductor of a step-down converter, or the
 * net that receives the current of another converter. */
const RecogniseOutput recognise_outputs[] = {
    {"buck converter", "SW1=+3V3"},
    {"converter with three channels", "LX_A=+3V3;LX_B=+1V8;LX_C=+1V2"},
    {"converter with quiet and power pins", "SW1=+3V3"},
    {"converter with a fixed output", "SW1=+3V3"},
    {"converter with an output pin and a diode", "SWOUT=+5V"},
    {"converter in a controller with other supply pins", "LXN=VCORE"},
    {"converter with the name of a voltage regulator", "LXN=+1V1"},
    {"buck-boost converter with the inductor in the other direction", "/LX1=+3V3"},
    {"two channels and one input without a capacitor", "LXB=+5V"},
    {"input of the third channel and a logic supply", "LXC=+1V2"},
    {"converter with a feedback pin and an output sense pin", "SW1=+3V3"},
    {"converter with the output sense pin first", "SW1=+3V3"},
    {"boost converter with a battery pin", "SW1=+5V"},
    {"boost converter with the switch pin L", "SW1=+3V3"},
    {"step-down converter with an emitter pin", "SW1=+3V3"},
    {"step-up converter with a collector pin", "SW1=+28V"},
    {"inverting converter in one IC", "SWN=-15V"},
    {"charger with the input of its switches on PMID", "Net-(U1-SW-Pad19)=VSYS"},
    {"step-down converter with a current limit resistor at its transistor", "Net-(D1-K)=+5V"},
    {"buck-boost converter with a quiet supply pin before its input", "LL1=+3V3"},
    {"converter with two channels and one input", "SW1=+1V8;SW2=+2V5"},
    {"step-up converter with two outputs", "SW=+15V VAUX"},
    {"converter with four transistors in parallel", "SW=+12V"},
    {"converter with a quiet supply pin before its input", "SW=+3V3"},
    {"buck controller with a shunt at the low transistor", "SW=+5V"},
    {"buck-boost controller with four transistors and one shunt", "SW1=+12V"},
    {"step-up controller without a pin on the switch net", "SW=+12V"},
    {"step-up controller with an output pin OUTPUT", "SW=+48V"},
    {"converter in a radio with its own supply pin", "VLX=+1V4"},
    {"buck controller with a shunt and a diode at the low transistor", "SW=+5V"},
    {"step-up controller for the voltage only", "SW=+48V"},
    {"tab of the low transistor on a switch net with a voltage in its name", "SW_3V3=+3V3"},
    {"controller with a capacitor at the switch net", "SW=+3V3"},
    {"converter with a clamp diode before its own diode", "PH=+3V3"},
    {"converter with a module name and two grounds", "SW=+3V3"},
    {"a step-up converter with a Zener diode at its switch", "SW=+12V"},
    {"a step-up converter with a clamp diode of an unknown series at its switch", "SW=+12V"},
    {"a step-down controller with a P transistor and a diode", "VSOL=LOAD"},
    {"a step-down converter whose output pin has a divider behind the inductor", "OUT=LOAD"},
    {"a step-down converter whose output pin has a sense line behind a shunt", "OUT=LX2 LOAD"},
    {"a step-down converter with a fixed voltage whose sense pin is behind the inductor", "OUT=LOAD"},
    {"a step-up controller with an output pin and an oscillator at RC", "SW=+24V"},
    {"two converters with a capacitor at one switch net", "SW1=SP1 VO1;SW2=SP2 VO2"},
    {"step-down converter that also measures at its switch net", "VSW=VLOAD"},
    {"boost converter with the outputs GDRV1 and GDRV2", "SWN=VOUT"},
    {"controller with a P transistor, its diode at ground and a shunt", "SW=+3V3"},
    {"step-down converter with a thermistor in its transistor", "SW=+5V"},
    {"step-down converter with a transistor that detects its switch net", "SW=+3V3"},
    {"a dual diode with a common cathode and numbers in a step-up converter", "SW=VOUT"},
    {"a dual diode with a common cathode and the other pin order in a step-up converter", "SW=VOUT"},
    {"a dual diode BAT54C without pin names in a step-up converter", "SW=VOUT"},
    {"a dual diode BAV99 as a clamp and an output diode of a step-up converter", "SW=VOUT"},
    {"a dual diode BAV99 with the wrong names of its symbol", "SW=VOUT"},
    {"a dual diode with a common anode at the switch net of a step-up converter", "SW=VOUT VBUS"},
    {"a dual diode with a common anode whose cathodes have one net", "SW=VOUT"},
    {"two separate diodes in one part of a step-up converter", "SW=VOUT"},
    {"two separate diodes with other pairs in one part of a step-up converter", "SW=VOUT VBUS"},
    {"step-down converter with a nearer capacitor to the analog ground", "SW=+3V3"},
    {"step-up converter with two grounds at its output", "SW=+12V"},
    {"step-down converter with an FB pin for the compensation", "SW=+5V"},
    {"step-down converter with an FB pin for the compensation, with its other pin first", "SW=+5V"},
    {"a converter with five pins in one line and two grounds does not isolate", "SW=+5V"},
    {"step-down controller whose limit pin reads the input and whose FB pin reads the output", "SW=+3V3"},
    {"common-circuits", "/power/SW=/power/VOUT"},
    {"inverting controller with a P transistor whose limit pin reads the input", "SW=-5V"}
};
const unsigned recognise_outputs_count = sizeof recognise_outputs / sizeof recognise_outputs[0];
