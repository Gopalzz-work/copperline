#include "recognise_cases.h"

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
     "isolation U1;decoupling U1;decoupling U1;"}
};
const unsigned recognise_circuit_count = sizeof recognise_circuits / sizeof recognise_circuits[0];

const RecogniseCase recognise_decoys[] = {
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
     "?isolation U1;"}
};
const unsigned recognise_decoy_count = sizeof recognise_decoys / sizeof recognise_decoys[0];
