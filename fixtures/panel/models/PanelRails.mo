model PanelRails "Start of the 5 V rail and the 3.3 V rail of the example panel"
  // Synthetic and redistributable. No Modelica library, no annotation.
  parameter Real iLoad(unit="A") = 0.1 "Steady load of the 3.3 V rail";
  parameter Real vIn(unit="V") = 5 "Input voltage after the start";
  parameter Real tRise(unit="s") = 1e-3 "Rise time of the input";
  parameter Real rPass(unit="Ohm") = 0.1 "Resistance of Q1";
  parameter Real vStart(unit="V") = 3.6 "Input voltage at which U1 starts";
  parameter Real tSoft(unit="s") = 1.5e-3 "Soft start time of U1";
  parameter Real vSet(unit="V") = 3.311 "Output of U1 without a load";
  parameter Real rOut(unit="Ohm") = 0.1 "Output resistance of U1";
  Real vOpen(unit="V") "Voltage of the input";
  Real v5(unit="V") "Voltage of the net V5";
  Real v33(unit="V") "Voltage of the net V3V3";
  Real ramp "Part of the soft start, from 0 to 1";
  Boolean on(start=false, fixed=true) "U1 has sufficient input voltage";
  discrete Real tOn(unit="s", start=1, fixed=true) "Time at which U1 starts";
equation
  vOpen = if time < tRise then vIn * time / tRise else vIn;
  on = vOpen > vStart;
  when on then
    tOn = time;
  end when;
  ramp = if not on or time < tOn then 0 else if time < tOn + tSoft then (time - tOn) / tSoft else 1;
  v5 = vOpen - rPass * iLoad * ramp;
  v33 = ramp * (vSet - rOut * iLoad);
end PanelRails;
