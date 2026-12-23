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
     "U1|Package_SO:SOIC-8|IR0004|s1|0|0|0\n"
     ".1|VCC|power_in|+12V\n.2|IN|input|PWM\n.3|COM|passive|GND\n.4|LO|output|LO\n"
     ".5|VS|passive|PHASE\n.6|HO|output|HO\n.7|VB|passive|BOOT\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|5000|0|0\n.1|S|passive|PHASE\n.4|G|input|GH1\n.5|D|passive|+48V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|5000|5000|0\n.1|S|passive|SHUNT\n.4|G|input|GL1\n.5|D|passive|PHASE\n"
     "R1|Resistor_SMD:R_0603|10R|s1|3000|0|0\n.1||passive|HO\n.2||passive|GH1\n"
     "R2|Resistor_SMD:R_0603|10R|s1|3000|5000|0\n.1||passive|LO\n.2||passive|GL1\n"
     "R3|Resistor_SMD:R_2512|5m|s1|5000|9000|0\n.1||passive|SHUNT\n.2||passive|GND\n"
     "L1|Inductor_SMD:L_1210|22u|s1|9000|0|0\n.1||passive|PHASE\n.2||passive|+24V\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|6000|2000|0\n.1||passive|+48V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_1210|10u|s1|9000|9000|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0402|1u|s1|0|2000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "U2|Package_TO_SOT_SMD:SOT-23-5|INA0005|s1|8000|9000|0\n"
     ".1|OUT|output|IMEAS\n.2|GND|power_in|GND\n.3|IN+|input|SHUNT\n.4|IN-|input|GND\n.5|V+|power_in|+12V\n",
     "converter L1;gate_driver U1;gate_driver U1;sense_resistor R3;decoupling U1;decoupling U2;"},
    {"half bridge for a motor",
     "Q1|Package_SO:PowerPAK|NMOS|s1|0|0|0\n.1|S|passive|PHASE\n.4|G|input|GH1\n.5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|0|5000|0\n.1|S|passive|GND\n.4|G|input|GL1\n.5|D|passive|PHASE\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|5000|0|0\n.1||passive|+24V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n",
     "converter PHASE;"},
    {"half bridge in one dual transistor",
     "Q1|Package_SO:SO-8|DUAL|s1|0|0|0\n.1|S1|passive|GND\n.2|G1|input|GL1\n.3|S2/D1|passive|PHASE\n"
     ".4|G2|input|GH1\n.5|D2|passive|+24V\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|5000|0|0\n.1||passive|+24V\n.2||passive|GND\n",
     "converter PHASE;"},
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
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n.1|VDD|power_in|+12V\n.2|HI|input|PWMH\n.3|LO|output|GL1\n"
     ".4|GND|power_in|GND\n.5|PGND|power_in|GND\n.6|HS|passive|PHASE\n.7|HO|output|GH1\n"
     "Q1|Package_SO:SO-8|DUAL|s1|6000|0|0\n.1|S1|passive|GND\n.2|G1|input|GL1\n.3|S2|passive|PHASE\n"
     ".4|G2|input|GH1\n.5|D2|passive|+24V\n.7|D1|passive|PHASE\n"
     "C1|Capacitor_SMD:C_1210|10u|s1|9000|0|0\n.1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|1u|s1|0|5000|0\n.1||passive|+12V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n.1|1|passive|PHASE\n.2|2|passive|GND\n",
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
     "memory_lane U1;pair /DQS_P;"},
    {"regulator with a tab",
     "U1|Package_TO_SOT_SMD:SOT-223-3_TabPin2|LDO|s1|0|0|0\n.1|GND|power_in|GND|0|0|2000|1500\n"
     ".2|VO|power_out|+3V3|0|2300|2000|1500\n.3|VI|power_in|+5V|0|4600|2000|1500\n"
     ".2|VO|power_out|+3V3|6300|2300|2000|3800\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n.1||passive|+5V\n.2||passive|GND\n",
     "thermal_pad U1;decoupling U1;"},
    {"two transistors in one part with a pin that has two names",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n" ".1|VDD|power_in|+12V\n.2|HI|input|PWMH\n.3|LO|output|GL1\n.4|COM|power_in|GND\n.6|VS|passive|PHASE\n.7|HO|output|GH1\n"
     "Q1|Package_TO_SOT_THT:TO-220-5|DUAL|s1|6000|0|0\n" ".1|S2|passive|GND\n.2|G2|input|GL1\n.3|S1/D2|passive|PHASE\n.4|G1|input|GH1\n.5|D1|passive|+48V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+48V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n" ".1|1|passive|PHASE\n.2|2|passive|GND\n",
     "converter PHASE;gate_driver U1;gate_driver U1;?decoupling U1;"},
    {"two transistors in one part with the joined pin first",
     "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n" ".1|VDD|power_in|+12V\n.2|HI|input|PWMH\n.3|LO|output|GL1\n.4|COM|power_in|GND\n.6|VS|passive|PHASE\n.7|HO|output|GH1\n"
     "Q1|Package_DFN_QFN:DFN-8|DUAL|s1|6000|0|0\n" ".1|S1/D2|passive|PHASE\n.2|G1|input|GH1\n.3|D1|passive|+48V\n.4|G2|input|GL1\n.5|S2|passive|GND\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+48V\n.2||passive|GND\n"
     "J1|Connector:Conn_01x02|MOTOR|s1|20000|0|0\n" ".1|1|passive|PHASE\n.2|2|passive|GND\n",
     "converter PHASE;gate_driver U1;gate_driver U1;?decoupling U1;"},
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
     "U1|Package_DFN_QFN:QFN-28|CTRL0001|s1|0|0|0\n" ".1|SW1|passive|/SWA\n.2|SW2|passive|/SWB\n.3|GND|power_in|GND\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|/SWA\n.4|G|input|G1\n.5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|GND\n.4|G|input|G2\n.5|D|passive|/SWA\n"
     "Q3|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|/SWB\n.4|G|input|G3\n.5|D|passive|+12V\n"
     "Q4|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|GND\n.4|G|input|G4\n.5|D|passive|/SWB\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|/SWB\n.2||passive|/SWA\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+24V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+12V\n.2||passive|GND\n",
     "converter U1;"},
    {"two channels and one input without a capacitor",
     "U1|Package_DFN_QFN:QFN-16|DUAL0001|s1|0|0|0\n" ".1|VIN1|power_in|VINA\n.2|LX1|output|LXA\n.3|VIN2|power_in|VINB\n.4|LX2|output|LXB\n.5|GND|power_in|GND\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|LXA\n.2||passive|+3V3\n"
     "L2|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|LXB\n.2||passive|+5V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|VINB\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+3V3\n.2||passive|GND\n"
     "C3|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n",
     "converter U1;converter U1;decoupling U1;"},
    {"input of the third channel and a logic supply",
     "U1|Package_DFN_QFN:QFN-56|PMIC0001|s1|0|0|0\n.1|VIN_A|power_in|+12V\n.8|PHASE_C|passive|LXC\n"
     ".12|VIN_C|power_in|+12V\n.20|VDDIO|power_in|+3V3\n.40|PGND|power_in|GND\n"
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
     "crystal X1;pair REFCLK_P;"},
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
     "sense_resistor R1;sense_resistor R2;"},
    {"two amplifiers with the same pin names directly at two shunts",
     "U1|Package_SO:VSSOP-8|INA0002|s1|0|0|0\n" ".2|-|input|GND\n.3|+|input|FOOT1\n.5|+|input|FOOT2\n.6|-|input|GND\n"
     "R1|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT1\n.2||passive|GND\n"
     "R2|Resistor_SMD:R_0402|10m|s1|2000|5000|0\n" ".1||passive|FOOT2\n.2||passive|GND\n",
     "sense_resistor R1;sense_resistor R2;"},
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
     "converter U1;"},
    {"inverting converter in one IC",
     "U1|Package_DFN_QFN:QFN-20|INV0001|s1|0|0|0\n" ".1|PVIN2|power_in|+5V\n.2|SW2|output|SWN\n.3|PGND|power_in|GND\n.4|FB2|input|FBN\n"
     "L1|Inductor_SMD:L_1210|4u7|s1|5000|0|0\n" ".1||passive|SWN\n.2||passive|GND\n"
     "D1|Diode_SMD:D_SMA|SS34|s1|4000|4000|0\n" ".1|K|passive|SWN\n.2|A|passive|-15V\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+5V\n.2||passive|GND\n"
     "C2|Capacitor_SMD:C_0805|10u|s1|9000|9000|0\n" ".1||passive|-15V\n.2||passive|GND\n"
     "R1|Resistor_SMD:R_0402|100k|s1|2000|5000|0\n" ".1||passive|-15V\n.2||passive|FBN\n",
     "converter U1;decoupling U1;"},
    {"full-bridge driver with letters before the output names",
     "U1|Package_SO:SOIC-20|DRV0081|s1|0|0|0\n" ".4|VSS|power_in|GND\n.11|AHO|output|GA\n.12|AHS|passive|PHA\n.13|ALO|output|GB\n.14|ALS|passive|GND|6000|2540\n"
     "Q1|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|PHA\n.4|G|input|GA\n.5|D|passive|+24V\n"
     "Q2|Package_SO:PowerPAK|NMOS|s1|6000|0|0\n" ".1|S|passive|GND\n.4|G|input|GB\n.5|D|passive|PHA\n"
     "C1|Capacitor_SMD:C_0805|10u|s1|0|9000|0\n" ".1||passive|+24V\n.2||passive|GND\n",
     "converter PHA;gate_driver U1;gate_driver U1;"},
    {"clock between two parts with an analog and a digital ground",
     "U1|Package_QFP:LQFP-32|CODEC|s1|0|0|0\n" ".1|AGND|power_in|AGND\n.2|DGND|power_in|GND\n.3|DGND|power_in|GND\n.5|BCLK|output|BCLK\n"
     "J1|Connector:Conn_01x04|CONN|s1|9000|0|0\n" ".1|1|passive|BCLK\n.2|2|passive|EARTH\n.3|3|passive|EARTH\n.4|4|passive|EARTH\n",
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
     "isolation U2;isolation U1;?decoupling U3;?decoupling U4;"},
    {"two optocouplers with their inputs on one connector",
     "U1|Package_DIP:DIP-4|PC817|s1|0|0|0\n" ".1|A|passive|IN1\n.4|C|passive|OUT1\n.2|K|passive|RET\n.3|E|passive|GND\n"
     "U2|Package_DIP:DIP-4|PC817|s1|0|9000|0\n" ".1|A|passive|IN2\n.4|C|passive|OUT2\n.2|K|passive|RET2\n.3|E|passive|GND\n"
     "U3|Package_QFP:LQFP-32|MCU|s1|20000|0|0\n" ".1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA1|input|OUT1\n.4|PA2|input|OUT2\n"
     "J1|Connector:Conn_01x04|CONN|s1|-20000|0|0\n" ".1|1|passive|IN1\n.2|2|passive|RET\n.3|3|passive|IN2\n.4|4|passive|RET2\n",
     "isolation U1;isolation U2;?decoupling U3;"}
};
const unsigned recognise_circuit_count = sizeof recognise_circuits / sizeof recognise_circuits[0];

const RecogniseCase recognise_decoys[] = {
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
     "?isolation U1;?decoupling U1;?decoupling U1;"}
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
     "S:U1.4 S:R2.1 S:R2.2 S:Q2.4 S:Q2.1"},
    {"half bridge with a gate driver and a shunt", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R3.1 S:R3.2 V:U2.3 V:U2.4"},
    {"half bridge for a motor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:Q2.5 S:Q2.1 S:C1.2 V:PHASE"},
    {"half bridge in one dual transistor", CP_OBL_SWITCHING_LOOP_LENGTH,
     "S:C1.1 S:Q1.5 S:Q1.1 S:C1.2 V:PHASE"},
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
     "S:MCU_DP S:MCU_DM S:USB_DP S:USB_DN"},
    {"USB pair with series resistors and protection", CP_OBL_MATCHING_PAIR_SKEW,
     "S:MCU_DP S:MCU_DM S:USB_DP S:USB_DN"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_PATH_ORDER,
     "S:U2.1 V:J1.A6"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_PATH_ORDER,
     "S:U2.3 V:J1.A7"},
    {"USB pair with series resistors and protection", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
     "S:U2.2 R:GND"},
    {"CAN pair with a choke", CP_OBL_PAIR_GAP,
     "S:CANH S:CANL S:CAN_H_IC S:CAN_L_IC"},
    {"CAN pair with a choke", CP_OBL_PROTECTION_FILTER_COUPLING,
     "S:L1"},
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
    {"oscillator that can also use a pair", CP_OBL_CRITICAL_LAYERS,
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
     "S:R1.1 S:R1.2 V:U1.3"},
    {"two amplifiers with the same pin names and two shunts at ground", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U1.5"},
    {"two amplifiers with the same pin names directly at two shunts", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R1.1 S:R1.2 V:U1.3"},
    {"two amplifiers with the same pin names directly at two shunts", CP_OBL_SENSE_OFF_PAD_STARTS,
     "S:R2.1 S:R2.2 V:U1.5"},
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
     "S:C1.1 S:U1.4 S:U1.5 S:D1.1 S:D1.2 S:C1.2 V:SW1"},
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
     "S:MCU_DP S:MCU_DM S:USB_DP S:USB_DN R:GND"},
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
     "S:U1 S:U2 R:GND R:IN1"}
};

const unsigned recognise_objects_count =
    (unsigned)(sizeof recognise_objects / sizeof recognise_objects[0]);
