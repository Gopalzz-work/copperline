// Trusted, fixed connectivity fixture. No user-supplied TSX.
import { RootCircuit } from 'tscircuit';

function Divider({ name }: { name: string }) {
  return (
    <subcircuit name={name}>
      <resistor name="R1" resistance="10k" footprint="0603" manufacturerPartNumber="RC0603FR-0710KL" />
      <resistor name="R2" resistance="10k" footprint="0603" manufacturerPartNumber="RC0603FR-0710KL" />
    </subcircuit>
  );
}

const circuit = new RootCircuit();
circuit.add(
  <board width="60mm" height="40mm" routingDisabled>
    <schematicsheet name="Buffers" sheetSize="A4" />
    <Divider name="LEFT" />
    <Divider name="RIGHT" />
    <chip name="U1" manufacturerPartNumber="LM2904P" footprint="dip8"
      pinAttributes={{ VCC: {requiresPower:true}, VEE: {requiresGround:true},
        INA_P: {mustBeConnected:true}, INA_N: {mustBeConnected:true},
        INB_P: {mustBeConnected:true}, INB_N: {mustBeConnected:true} }}
      pinLabels={{ pin1: 'OUTA', pin2: 'INA_N', pin3: 'INA_P', pin4: 'VEE',
                   pin5: 'INB_P', pin6: 'INB_N', pin7: 'OUTB', pin8: 'VCC' }} />
    <trace from=".LEFT .R1 .pin1" to="net.V5" />
    <trace from=".LEFT .R1 .pin2" to="net.BIAS_A" />
    <trace from=".LEFT .R2 .pin1" to="net.BIAS_A" />
    <trace from=".LEFT .R2 .pin2" to="net.GND" />
    <trace from=".RIGHT .R1 .pin1" to="net.V5" />
    <trace from=".RIGHT .R1 .pin2" to="net.BIAS_B" />
    <trace from=".RIGHT .R2 .pin1" to="net.BIAS_B" />
    <trace from=".RIGHT .R2 .pin2" to="net.GND" />
    <trace from=".U1 .pin1" to="net.OUT_A" />
    <trace from=".U1 .pin2" to="net.OUT_A" />
    <trace from=".U1 .pin3" to="net.BIAS_A" />
    <trace from=".U1 .pin4" to="net.GND" />
    <trace from=".U1 .pin5" to="net.BIAS_B" />
    <trace from=".U1 .pin6" to="net.OUT_B" />
    <trace from=".U1 .pin7" to="net.OUT_B" />
    <trace from=".U1 .pin8" to="net.V5" />
  </board>
);
await circuit.renderUntilSettled();
export const records = circuit.getCircuitJson();
